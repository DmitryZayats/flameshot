// SPDX-License-Identifier: GPL-3.0-or-later

#include "tagstore.h"

#include "utils/abstractlogger.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>

#include <algorithm>

namespace {
constexpr auto CONNECTION_NAME = "flameshot-tagstore";
constexpr auto DB_FILENAME = "flameshot.db";

QStringList normalizeTags(const QStringList& tags)
{
    QStringList normalized;
    for (const QString& raw : tags) {
        const QString tag = raw.trimmed();
        if (tag.isEmpty()) {
            continue;
        }
        if (!normalized.contains(tag, Qt::CaseInsensitive)) {
            normalized.append(tag);
        }
    }
    return normalized;
}
} // namespace

TagStore& TagStore::instance()
{
    static TagStore store;
    return store;
}

TagStore::TagStore()
{
    m_db = QSqlDatabase::addDatabase("QSQLITE", QString(CONNECTION_NAME));
    const QString dir = QStandardPaths::writableLocation(
      QStandardPaths::AppDataLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir)) {
        AbstractLogger::error(AbstractLogger::Stderr)
          << QObject::tr("Could not create directory for the tag database: ") +
               dir;
        return;
    }
    m_db.setDatabaseName(dir + "/" + DB_FILENAME);
    // The daemon and short-lived CLI capture processes share this database,
    // so wait for locks instead of failing on concurrent writes.
    m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
    if (!m_db.open()) {
        AbstractLogger::error(AbstractLogger::Stderr)
          << QObject::tr("Could not open the tag database: ") +
               m_db.lastError().text();
        return;
    }

    QSqlQuery query(m_db);
    query.exec("PRAGMA foreign_keys = ON");
    query.exec("CREATE TABLE IF NOT EXISTS screenshots ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "path TEXT NOT NULL UNIQUE,"
               "created_at TEXT NOT NULL DEFAULT (datetime('now')))");
    query.exec("CREATE TABLE IF NOT EXISTS tags ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT,"
               "name TEXT NOT NULL UNIQUE COLLATE NOCASE)");
    query.exec("CREATE TABLE IF NOT EXISTS screenshot_tags ("
               "screenshot_id INTEGER NOT NULL REFERENCES screenshots(id) "
               "ON DELETE CASCADE,"
               "tag_id INTEGER NOT NULL REFERENCES tags(id) "
               "ON DELETE CASCADE,"
               "PRIMARY KEY (screenshot_id, tag_id))");
    query.exec("CREATE INDEX IF NOT EXISTS idx_screenshot_tags_tag "
               "ON screenshot_tags(tag_id)");
}

QSqlDatabase TagStore::database() const
{
    return m_db.isOpen() ? m_db : QSqlDatabase();
}

void TagStore::addScreenshot(const QString& path, const QStringList& tags)
{
    const QStringList normalized = normalizeTags(tags);
    if (path.isEmpty()) {
        return;
    }
    QSqlDatabase db = database();
    if (!db.isOpen()) {
        return;
    }

    db.transaction();
    bool ok = true;
    int screenshotId = -1;

    // Every saved screenshot is indexed, even without tags, so an empty
    // search lists the full set. Only the tag links below are tag-dependent.
    QSqlQuery query(db);
    query.prepare("INSERT OR IGNORE INTO screenshots(path) VALUES(:path)");
    query.bindValue(":path", path);
    ok = query.exec();

    if (ok) {
        query.prepare("SELECT id FROM screenshots WHERE path = :path");
        query.bindValue(":path", path);
        ok = query.exec() && query.next();
        if (ok) {
            screenshotId = query.value(0).toInt();
            if (!normalized.isEmpty()) {
                // Re-tagging a file replaces its previous tags.
                query.prepare(
                  "DELETE FROM screenshot_tags WHERE screenshot_id = :id");
                query.bindValue(":id", screenshotId);
                ok = query.exec();
            }
        }
    }

    for (const QString& tag : normalized) {
        if (!ok) {
            break;
        }
        query.prepare("INSERT OR IGNORE INTO tags(name) VALUES(:name)");
        query.bindValue(":name", tag);
        ok = query.exec();

        if (ok) {
            query.prepare("SELECT id FROM tags WHERE name = :name");
            query.bindValue(":name", tag);
            ok = query.exec() && query.next();
        }

        if (ok) {
            const int tagId = query.value(0).toInt();
            query.prepare("INSERT OR IGNORE INTO screenshot_tags"
                          "(screenshot_id, tag_id) VALUES(:sid, :tid)");
            query.bindValue(":sid", screenshotId);
            query.bindValue(":tid", tagId);
            ok = query.exec();
        }
    }

    if (ok) {
        db.commit();
    } else {
        db.rollback();
        AbstractLogger::error(AbstractLogger::Stderr)
          << QObject::tr("Failed to store tags for ") + path;
    }
}

QStringList TagStore::tagsFor(const QString& path) const
{
    QStringList result;
    const QSqlDatabase db = database();
    if (!db.isOpen() || path.isEmpty()) {
        return result;
    }
    QSqlQuery query(db);
    query.prepare("SELECT t.name FROM tags t"
                  " JOIN screenshot_tags st ON st.tag_id = t.id"
                  " JOIN screenshots s ON s.id = st.screenshot_id"
                  " WHERE s.path = :path ORDER BY t.name");
    query.bindValue(":path", path);
    if (query.exec()) {
        while (query.next()) {
            result.append(query.value(0).toString());
        }
    }
    return result;
}

QStringList TagStore::allTags() const
{
    QStringList result;
    const QSqlDatabase db = database();
    if (!db.isOpen()) {
        return result;
    }
    QSqlQuery query(db);
    if (query.exec("SELECT name FROM tags ORDER BY name")) {
        while (query.next()) {
            result.append(query.value(0).toString());
        }
    }
    return result;
}

QVector<QPair<QString, int>> TagStore::tagsWithCounts() const
{
    QVector<QPair<QString, int>> result;
    const QSqlDatabase db = database();
    if (!db.isOpen()) {
        return result;
    }

    // Tally per tag, but only count screenshots whose file still exists on
    // disk, so the counts always match what searchByTag() would return.
    QHash<QString, int> counts;
    QSqlQuery query(db);
    if (query.exec("SELECT t.name, s.path FROM tags t"
                   " JOIN screenshot_tags st ON st.tag_id = t.id"
                   " JOIN screenshots s ON s.id = st.screenshot_id")) {
        while (query.next()) {
            const QString path = query.value(1).toString();
            if (QFileInfo::exists(path)) {
                ++counts[query.value(0).toString()];
            }
        }
    }

    result.reserve(counts.size());
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        result.append(qMakePair(it.key(), it.value()));
    }
    // Most-used tags first; ties broken alphabetically (case-insensitive).
    std::sort(result.begin(),
              result.end(),
              [](const QPair<QString, int>& a, const QPair<QString, int>& b) {
                  if (a.second != b.second) {
                      return a.second > b.second;
                  }
                  return QString::compare(a.first,
                                          b.first,
                                          Qt::CaseInsensitive) < 0;
              });
    return result;
}

QStringList TagStore::searchByTag(const QString& tag, bool ascending) const
{
    QStringList result;
    const QSqlDatabase db = database();
    if (!db.isOpen()) {
        return result;
    }
    QSqlQuery query(db);
    const QString dir = ascending ? " ASC" : " DESC";
    if (tag.trimmed().isEmpty()) {
        query.prepare("SELECT path FROM screenshots ORDER BY created_at" + dir +
                      ", id" + dir);
    } else {
        query.prepare("SELECT s.path FROM screenshots s"
                      " JOIN screenshot_tags st ON st.screenshot_id = s.id"
                      " JOIN tags t ON t.id = st.tag_id"
                      " WHERE t.name = :tag"
                      " ORDER BY s.created_at" + dir +
                      ", s.id" + dir);
        query.bindValue(":tag", tag.trimmed());
    }
    if (query.exec()) {
        while (query.next()) {
            const QString path = query.value(0).toString();
            if (QFileInfo::exists(path)) {
                result.append(path);
            }
        }
    }
    return result;
}