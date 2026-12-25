// SPDX-License-Identifier: GPL-3.0-or-later

#include "tagsearchwindow.h"

#include "core/capturerequest.h"
#include "core/flameshot.h"
#include "utils/tagstore.h"

#include <QComboBox>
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
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
// Base thumbnail size; the toolbar slider scales it from here.
constexpr int kThumbnailWidth = 160;
constexpr int kThumbnailHeight = 120;
} // namespace

TagSearchWindow::TagSearchWindow(QWidget* parent)
  : QWidget(parent)
  , m_tagInput(new QLineEdit(this))
  , m_searchButton(new QPushButton(tr("Search"), this))
  , m_tagList(new QListWidget(this))
  , m_sortCombo(new QComboBox(this))
  , m_sizeSlider(new QSlider(Qt::Horizontal, this))
  , m_scrollArea(new QScrollArea(this))
  , m_resultsContainer(new QWidget())
  , m_resultsGrid(new QGridLayout(m_resultsContainer))
  , m_statusLabel(new QLabel(this))
  , m_rescaleTimer(new QTimer(this))
  , m_thumbSize(kThumbnailWidth, kThumbnailHeight)
{
    setWindowTitle(tr("Search screenshots"));
    resize(1000, 560);

    m_tagInput->setPlaceholderText(tr("Tag…"));
    m_tagInput->setClearButtonEnabled(true);

    m_sortCombo->addItem(tr("Date: newest first"));
    m_sortCombo->addItem(tr("Date: oldest first"));
    m_sortCombo->setToolTip(tr("Order of the search results"));

    m_sizeSlider->setRange(50, 250);
    m_sizeSlider->setValue(100);
    m_sizeSlider->setFixedWidth(140);
    m_sizeSlider->setToolTip(tr("Thumbnail size"));

    auto* searchRow = new QHBoxLayout();
    searchRow->addWidget(m_tagInput);
    searchRow->addWidget(m_searchButton);
    searchRow->addWidget(m_sortCombo);
    searchRow->addWidget(m_sizeSlider);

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
    connect(m_sortCombo,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](int) { search(); });
    // Dragging the size slider fires valueChanged continuously; rebuild only
    // once the user pauses (or uses the keyboard steps).
    m_rescaleTimer->setSingleShot(true);
    m_rescaleTimer->setInterval(200);
    connect(m_rescaleTimer, &QTimer::timeout, this, &TagSearchWindow::search);
    connect(m_sizeSlider,
            &QSlider::valueChanged,
            this,
            [this](int) { m_rescaleTimer->start(); });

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
    // Until the user searches for something, show *all* indexed screenshots
    // instead of an empty result area. Deferred by one event-loop turn so the
    // scroll viewport already has its final geometry (the column count is
    // derived from its width). Only done once: re-showing the window must not
    // clobber a filter the user picked earlier.
    if (!m_initialSearchDone) {
        m_initialSearchDone = true;
        QTimer::singleShot(0, this, &TagSearchWindow::search);
    }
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
    const bool ascending = m_sortCombo->currentIndex() == 1;
    const QStringList paths = TagStore::instance().searchByTag(tag, ascending);

    const int scale = m_sizeSlider->value();
    m_thumbSize = QSize(kThumbnailWidth * scale / 100,
                        kThumbnailHeight * scale / 100);
    // Use as many columns as fit the viewport at the current thumbnail size.
    const int columns =
      qMax(1, m_scrollArea->viewport()->width() / (m_thumbSize.width() + 20));

    for (int i = 0; i < paths.size(); ++i) {
        addThumbnail(paths.at(i), i / columns, i % columns);
    }

    if (paths.isEmpty()) {
        m_statusLabel->setText(tag.isEmpty()
                                 ? tr("No screenshots found.")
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
    thumbnail->setIcon(QIcon(pixmap.scaled(m_thumbSize.width(),
                                           m_thumbSize.height(),
                                           Qt::KeepAspectRatio,
                                           Qt::SmoothTransformation)));
    thumbnail->setIconSize(m_thumbSize);
    thumbnail->setAutoRaise(true);

    // Elide long file names so the grid stays compact.
    const QFileInfo info(path);
    QString caption = info.fileName();
    const QFontMetrics metrics(thumbnail->font());
    const int maxWidth = m_thumbSize.width() + 12;
    if (metrics.horizontalAdvance(caption) > maxWidth) {
        while (caption.length() > 4 &&
               metrics.horizontalAdvance(caption + QStringLiteral("…")) >
                 maxWidth) {
            caption.chop(1);
        }
        caption += QStringLiteral("…");
    }
    thumbnail->setText(caption);
    const QStringList tags = TagStore::instance().tagsFor(path);
    thumbnail->setToolTip(path + (tags.isEmpty()
                                    ? QString()
                                    : "\n" +
                                        tr("Tags: %1").arg(tags.join(", "))));
    thumbnail->setFixedWidth(m_thumbSize.width() + 20);
    thumbnail->setMinimumHeight(m_thumbSize.height() + 60);

    connect(thumbnail,
            &QToolButton::clicked,
            this,
            [this, path]() { openForEditing(path); });

    m_resultsGrid->addWidget(
      thumbnail, row, column, Qt::AlignTop | Qt::AlignHCenter);
}