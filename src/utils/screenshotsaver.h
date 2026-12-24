// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QWidget>

// `savedPath`, when non-null, receives the final file path on success (the
// `path` argument may name a directory or a pattern).
bool saveToFilesystem(const QPixmap& capture,
                      const QString& path,
                      const QString& messagePrefix = "",
                      QString* savedPath = nullptr);
// Writes a PNG copy of the given capture into ~/flameshot/ (directory is
// created if missing). When `unedited` is non-null, the pre-annotation
// original is also written next to it as "<base>_unedited.png". Invoked by
// the saveToClipboard() paths so every clipboard copy is also kept on disk.
// Non-empty `tags` are recorded in the tag database for both files.
void saveCopyToFilesystem(const QPixmap& capture,
                          const QPixmap& unedited = QPixmap(),
                          const QStringList& tags = {});
QString ShowSaveFileDialog(const QString& title, const QString& directory);
void saveToClipboardMime(const QPixmap& capture, const QString& imageType);
void saveToClipboard(const QPixmap& capture,
                     const QPixmap& unedited = QPixmap(),
                     const QStringList& tags = {});
// GNOME Wayland: keeps the widget alive until clipboard data is fetched
bool saveToClipboardGnomeWorkaround(const QPixmap& pixmap,
                                    QWidget* keepAlive,
                                    const QPixmap& unedited = QPixmap(),
                                    const QStringList& tags = {});
bool saveToFilesystemGUI(const QPixmap& capture,
                         const QStringList& tags = {});