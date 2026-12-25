// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPair>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVector>

// SQLite-backed store that maps screenshot files to tags. A screenshot can
// carry any number of tags. The database lives in the application data
// location (~/.local/share/flameshot/flameshot/flameshot.db on Linux, where
// Qt6 nests the organization under the application name). All methods are safe to
// call even when the database could not be opened; they then act as no-ops.
class TagStore
{
public:
    static TagStore& instance();

    // Records `path` together with `tags`, replacing any tags previously
    // assigned to that path. Tag names are trimmed and matched
    // case-insensitively. A screenshot without tags is still recorded (so an
    // empty search lists it) and keeps any tags it already had.
    void addScreenshot(const QString& path, const QStringList& tags);

    // Tags currently assigned to `path`, sorted alphabetically.
    QStringList tagsFor(const QString& path) const;

    // Every known tag, sorted alphabetically (used for completion).
    QStringList allTags() const;

    // Every known tag together with the number of screenshots carrying it,
    // sorted by count (descending) and then alphabetically (case-insensitive).
    // Screenshots whose files no longer exist on disk are not counted, so the
    // counts always match what searchByTag() would return. Used by the tag
    // list in the search window.
    QVector<QPair<QString, int>> tagsWithCounts() const;

    // Paths of screenshots carrying `tag` (case-insensitive). An empty `tag`
    // returns every tagged screenshot. Files that no longer exist on disk are
    // skipped. Results are ordered by creation date, newest first, unless
    // `ascending` is true (oldest first); insertion order breaks ties.
    QStringList searchByTag(const QString& tag, bool ascending = false) const;

private:
    TagStore();

    // The open database connection, or an invalid one when unavailable.
    QSqlDatabase database() const;

    QSqlDatabase m_db;
};