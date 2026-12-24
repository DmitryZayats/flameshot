// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QWidget>

class QGridLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QShowEvent;

// Local modification: search tagged screenshots. A sidebar lists every known
// tag with the number of screenshots carrying it; clicking a tag searches for
// it. A tag can also be typed into the input (or left empty to list every
// tagged screenshot) and Search pressed. Matching files are shown as
// thumbnails; clicking a thumbnail opens the image in the capture editor for
// further annotation.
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
    QScrollArea* m_scrollArea;
    QWidget* m_resultsContainer;
    QGridLayout* m_resultsGrid;
    QLabel* m_statusLabel;
};