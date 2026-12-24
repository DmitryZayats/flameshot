// SPDX-License-Identifier: GPL-3.0-or-later

#include "tagsearchwindow.h"

#include "core/capturerequest.h"
#include "core/flameshot.h"
#include "utils/tagstore.h"

#include <QFileInfo>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSize>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int kThumbnailWidth = 160;
constexpr int kThumbnailHeight = 120;
constexpr int kGridColumns = 4;
} // namespace

TagSearchWindow::TagSearchWindow(QWidget* parent)
  : QWidget(parent)
  , m_tagInput(new QLineEdit(this))
  , m_searchButton(new QPushButton(tr("Search"), this))
  , m_tagList(new QListWidget(this))
  , m_scrollArea(new QScrollArea(this))
  , m_resultsContainer(new QWidget())
  , m_resultsGrid(new QGridLayout(m_resultsContainer))
  , m_statusLabel(new QLabel(this))
{
    setWindowTitle(tr("Search screenshots"));
    resize(1000, 560);

    m_tagInput->setPlaceholderText(tr("Tag…"));
    m_tagInput->setClearButtonEnabled(true);

    auto* searchRow = new QHBoxLayout();
    searchRow->addWidget(m_tagInput);
    searchRow->addWidget(m_searchButton);

    // Sidebar with every known tag and how many screenshots carry it.
    // Clicking an entry searches for that tag; the input can also be typed
    // into manually.
    m_tagList->setFixedWidth(190);
    m_tagList->setToolTip(tr("Existing tags with the number of screenshots "
                             "tagged with each. Click a tag to search for it."));
    auto* tagsCaption = new QLabel(tr("Tags"), this);
    auto* sidebar = new QVBoxLayout();
    sidebar->addWidget(tagsCaption);
    sidebar->addWidget(m_tagList);

    m_resultsContainer->setLayout(m_resultsGrid);
    m_scrollArea->setWidget(m_resultsContainer);
    m_scrollArea->setWidgetResizable(true);

    auto* contentRow = new QHBoxLayout();
    contentRow->addLayout(sidebar);
    contentRow->addWidget(m_scrollArea, 1);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(searchRow);
    layout->addLayout(contentRow);
    layout->addWidget(m_statusLabel);

    connect(m_searchButton,
            &QPushButton::clicked,
            this,
            &TagSearchWindow::search);
    connect(
      m_tagInput, &QLineEdit::returnPressed, this, &TagSearchWindow::search);

    auto selectTag = [this](QListWidgetItem* item) {
        m_tagInput->setText(item->data(Qt::UserRole).toString());
        search();
    };
    connect(m_tagList, &QListWidget::itemClicked, this, selectTag);
    connect(m_tagList, &QListWidget::itemActivated, this, selectTag);

    populateTagList();
}

void TagSearchWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    // Refresh the counts in case screenshots were tagged, re-tagged or
    // deleted since this window was last shown.
    populateTagList();
}

void TagSearchWindow::populateTagList()
{
    m_tagList->clear();
    const auto tags = TagStore::instance().tagsWithCounts();
    for (const auto& tag : tags) {
        auto* item =
          new QListWidgetItem(tr("%1 (%2)").arg(tag.first).arg(tag.second),
                              m_tagList);
        // The raw tag name (without the count) travels in the item data so
        // clicking it searches for exactly that tag.
        item->setData(Qt::UserRole, tag.first);
        item->setToolTip(tr("%1 screenshot(s) tagged \"%2\". Click to search.")
                           .arg(tag.second)
                           .arg(tag.first));
    }
}

void TagSearchWindow::search()
{
    clearResults();

    const QString tag = m_tagInput->text().trimmed();
    const QStringList paths = TagStore::instance().searchByTag(tag);

    for (int i = 0; i < paths.size(); ++i) {
        addThumbnail(paths.at(i), i / kGridColumns, i % kGridColumns);
    }

    if (paths.isEmpty()) {
        m_statusLabel->setText(tag.isEmpty()
                                 ? tr("No tagged screenshots found.")
                                 : tr("No screenshots tagged with \"%1\".")
                                       .arg(tag));
    } else {
        m_statusLabel->setText(tr("%1 screenshot(s) found").arg(paths.size()));
    }
}

void TagSearchWindow::openForEditing(const QString& path)
{
    CaptureRequest request(CaptureRequest::GRAPHICAL_MODE);
    request.setSourceImage(path);
    Flameshot::instance()->gui(request);
}

void TagSearchWindow::clearResults()
{
    while (QLayoutItem* item = m_resultsGrid->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            widget->deleteLater();
        }
        delete item;
    }
}

void TagSearchWindow::addThumbnail(const QString& path, int row, int column)
{
    QPixmap pixmap(path);
    if (pixmap.isNull()) {
        return;
    }
    pixmap.setDevicePixelRatio(1.0);

    auto* thumbnail = new QToolButton(m_resultsContainer);
    thumbnail->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    // Make the thumbnail reachable with the keyboard (Tab) so it can be
    // activated with Space/Return, not just the mouse.
    thumbnail->setFocusPolicy(Qt::StrongFocus);
    thumbnail->setIcon(QIcon(pixmap.scaled(kThumbnailWidth,
                                           kThumbnailHeight,
                                           Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation)));
    thumbnail->setIconSize(QSize(kThumbnailWidth, kThumbnailHeight));
    thumbnail->setAutoRaise(true);

    // Elide long file names so the grid stays compact.
    const QFileInfo info(path);
    QString caption = info.fileName();
    const QFontMetrics metrics(thumbnail->font());
    const int maxWidth = kThumbnailWidth + 12;
    if (metrics.horizontalAdvance(caption) > maxWidth) {
        while (caption.length() > 4 &&
               metrics.horizontalAdvance(caption + QStringLiteral("…")) >
                 maxWidth) {
            caption.chop(1);
        }
        caption += QStringLiteral("…");
    }
    thumbnail->setText(caption);
    thumbnail->setToolTip(
      path + "\n" +
      tr("Tags: %1").arg(TagStore::instance().tagsFor(path).join(", ")));
    thumbnail->setFixedWidth(kThumbnailWidth + 20);
    thumbnail->setMinimumHeight(kThumbnailHeight + 60);

    connect(thumbnail,
            &QToolButton::clicked,
            this,
            [this, path]() { openForEditing(path); });

    m_resultsGrid->addWidget(
      thumbnail, row, column, Qt::AlignTop | Qt::AlignHCenter);
}