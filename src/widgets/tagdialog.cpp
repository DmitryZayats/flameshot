// SPDX-License-Identifier: GPL-3.0-or-later

#include "tagdialog.h"

#include "utils/tagstore.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidgetItem>
#include <QPushButton>
#include <QVBoxLayout>

TagDialog::TagDialog(const QStringList& initialTags, QWidget* parent)
  : QDialog(parent)
  , m_input(new QLineEdit(this))
  , m_list(new QListWidget(this))
  , m_addButton(new QPushButton(tr("Add"), this))
  , m_removeButton(new QPushButton(tr("Remove"), this))
{
    setWindowTitle(tr("Tag screenshot"));

    auto* hint = new QLabel(
      tr("Type a tag and press Enter to add it. A screenshot can carry "
         "several tags."),
      this);
    hint->setWordWrap(true);

    m_input->setPlaceholderText(tr("Add tag…"));
    auto* completer = new QCompleter(TagStore::instance().allTags(), this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    m_input->setCompleter(completer);

    auto* inputRow = new QHBoxLayout();
    inputRow->addWidget(m_input);
    inputRow->addWidget(m_addButton);

    auto* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(hint);
    layout->addLayout(inputRow);
    layout->addWidget(m_list);
    layout->addWidget(m_removeButton, 0, Qt::AlignLeft);
    layout->addWidget(buttons);

    for (const QString& tag : initialTags) {
        m_list->addItem(tag);
    }

    // The dialog is opened to type a tag: give the input focus right away.
    m_input->setFocus();
    m_input->installEventFilter(this);

    connect(
      m_addButton, &QPushButton::clicked, this, &TagDialog::addTagFromInput);
    connect(m_removeButton,
            &QPushButton::clicked,
            this,
            &TagDialog::removeSelectedTag);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QStringList TagDialog::tags() const
{
    QStringList result;
    for (int i = 0; i < m_list->count(); ++i) {
        result.append(m_list->item(i)->text());
    }
    return result;
}

bool TagDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->key() == Qt::Key_Return ||
            keyEvent->key() == Qt::Key_Enter) {
            // Handle the key ourselves and consume it: otherwise the popup
            // would turn Return into a completion, and the dialog's default
            // button would close the dialog on the same press.
            QAbstractItemView* popup = m_input->completer()
                                         ? m_input->completer()->popup()
                                         : nullptr;
            if (popup != nullptr && popup->isVisible()) {
                popup->hide();
            }
            addTagFromInput();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void TagDialog::addTagFromInput()
{
    const QString text = m_input->text();
    if (text.trimmed().isEmpty()) {
        // Nothing to add: treat Enter as OK.
        accept();
        return;
    }
    const QStringList parts = text.split(',', Qt::SkipEmptyParts);
    for (const QString& raw : parts) {
        const QString tag = raw.trimmed();
        if (tag.isEmpty()) {
            continue;
        }
        bool duplicate = false;
        for (int i = 0; i < m_list->count(); ++i) {
            if (m_list->item(i)
                  ->text()
                  .compare(tag, Qt::CaseInsensitive) == 0) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            m_list->addItem(tag);
        }
    }
    m_input->clear();
}

void TagDialog::removeSelectedTag()
{
    if (m_list->currentRow() >= 0) {
        delete m_list->takeItem(m_list->currentRow());
    }
}