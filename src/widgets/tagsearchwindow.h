// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QSize>
#include <QWidget>

class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QSlider;
class QTimer;

// Local modification: search tagged screenshots. A sidebar lists every known
// tag with the number of screenshots carrying it; clicking a tag searches for
// it. A tag can also be typed into the input (or left empty to list every
// tagged screenshot) and Search pressed. Matching files are shown as
// thumbnails; clicking a thumbnail opens the image in the capture editor for
// further annotation. The toolbar offers a sort order (newest/oldest first)
// and a slider that resizes the thumbnails.
class TagSearchWindow : public QWidget
{
    Q_OBJECT
public:
    explicit TagSearchWindow(QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;

private slots:
    void search();
    void openForEditing(const QString& path);

private:
    void clearResults();
    void addThumbnail(const QString& path, int row, int column);
    void populateTagList();

    QLineEdit* m_tagInput;
    QPushButton* m_searchButton;
    QListWidget* m_tagList;
    QComboBox* m_sortCombo;
    QSlider* m_sizeSlider;
    QScrollArea* m_scrollArea;
    QWidget* m_resultsContainer;
    QGridLayout* m_resultsGrid;
    QLabel* m_statusLabel;
    QTimer* m_rescaleTimer;
    QSize m_thumbSize;
    bool m_initialSearchDone = false;
};