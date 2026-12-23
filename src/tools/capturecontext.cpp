// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "capturecontext.h"

// TODO rename
QPixmap CaptureContext::selectedScreenshotArea() const
{
    if (selection.isNull()) {
        return screenshot;
    } else {
        return screenshot.copy(selection);
    }
}

QPixmap CaptureContext::uneditedSelectedScreenshotArea() const
{
    if (selection.isNull()) {
        return origScreenshot;
    } else {
        return origScreenshot.copy(selection);
    }
}
