// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDialog>
#include <QStringList>

class QLineEdit;
class QListWidget;
class QPushButton;

// Modal dialog used to assign tags to a screenshot. Tags are typed into the
// line edit and added to the list below (Enter or the Add button; comma
// separated input is split into individual tags). Known tags from the tag
// database are offered as completion suggestions. Pressing Enter while the
// input is empty accepts the dialog.
class TagDialog : public QDialog
{
    Q_OBJECT
public:
    explicit TagDialog(const QStringList& initialTags = {},
                       QWidget* parent = nullptr);

    QStringList tags() const;

protected:
    // Consumes Return/Enter on the input line so the dialog's default button
    // does not also react to the same key press (which would close the
    // dialog right after a tag was added).
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void addTagFromInput();
    void removeSelectedTag();

private:
    QLineEdit* m_input;
    QListWidget* m_list;
    QPushButton* m_addButton;
    QPushButton* m_removeButton;
};