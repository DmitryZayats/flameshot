// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#pragma once

#include <QPixmap>
#include <QString>
#include <QWidget>

bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix = "");
// Writes a PNG copy of the given capture into ~/flameshot/ (directory is
// created if missing). When `unedited` is non-null, the pre-annotation
// original is also written next to it as "<base>_unedited.png". Invoked by
// the saveToClipboard() paths so every clipboard copy is also kept on disk.
void saveCopyToFilesystem(const QPixmap& capture,
                          const QPixmap& unedited = QPixmap());
QString ShowSaveFileDialog(const QString& title, const QString& directory);
void saveToClipboardMime(const QPixmap& capture, const QString& imageType);
void saveToClipboard(const QPixmap& capture,
                     const QPixmap& unedited = QPixmap());
// GNOME Wayland: keeps the widget alive until clipboard data is fetched
bool saveToClipboardGnomeWorkaround(const QPixmap& pixmap,
                                    QWidget* keepAlive,
                                    const QPixmap& unedited = QPixmap());
bool saveToFilesystemGUI(const QPixmap& capture);
