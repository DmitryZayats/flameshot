// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QWidget>

class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

// Local modification: search tagged screenshots. Type a tag (or leave the
// input empty to list every tagged screenshot) and press Search. Matching
// files are shown as thumbnails; clicking a thumbnail opens the image in the
// capture editor for further annotation.
class TagSearchWindow : public QWidget
{
    Q_OBJECT
public:
    explicit TagSearchWindow(QWidget* parent = nullptr);

private slots:
    void search();
    void openForEditing(const QString& path);

private:
    void clearResults();
    void addThumbnail(const QString& path, int row, int column);

    QLineEdit* m_tagInput;
    QPushButton* m_searchButton;
    QScrollArea* m_scrollArea;
    QWidget* m_resultsContainer;
    QGridLayout* m_resultsGrid;
    QLabel* m_statusLabel;
};