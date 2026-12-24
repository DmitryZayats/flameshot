// SPDX-License-Identifier: GPL-3.0-or-later

#include "tagtool.h"

#include "widgets/tagdialog.h"

#include <QApplication>
#include <QWidget>

TagTool::TagTool(QObject* parent)
  : AbstractActionTool(parent)
{}

bool TagTool::closeOnButtonPressed() const
{
    return false;
}

QIcon TagTool::icon(const QColor& background, bool inEditor) const
{
    Q_UNUSED(inEditor)
    return QIcon(iconPath(background) + "tag.svg");
}

QString TagTool::name() const
{
    return tr("Tag");
}

CaptureTool::Type TagTool::type() const
{
    return CaptureTool::TYPE_TAG;
}

QString TagTool::description() const
{
    return tr("Assign tags to this screenshot");
}

CaptureTool* TagTool::copy(QObject* parent)
{
    return new TagTool(parent);
}

void TagTool::pressed(CaptureContext& context)
{
    // Local modification: let the user tag the screenshot before it is saved
    // or copied. The tags travel with the CaptureRequest and are stored in
    // the tag database together with the resulting file.
    // Parent the dialog to the active capture window so it is raised above the
    // fullscreen editor and centered over it (a parentless top-level dialog
    // would otherwise end up behind the stays-on-top editor).
    TagDialog dialog(context.request.tags(), QApplication::activeWindow());
    if (dialog.exec() == QDialog::Accepted) {
        context.request.setTags(dialog.tags());
    }
}