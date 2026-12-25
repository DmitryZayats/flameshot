# Flameshot Architecture

This document describes how Flameshot is put together: the process model, the
main classes with their key methods, and the logical message flow from a
screenshot request to the exported file. For per-class API references see the
generated [API docs](flameshot/classes.md) (Doxygen via mkdoxy).

## 1. Process model

The same binary (`flameshot`) runs as two different kinds of process, decided
in `main.cpp` by the argument count:

* **Daemon (background process)** — `flameshot` without arguments:
  `QApplication` + translations, then `Flameshot::instance()`,
  `FlameshotDaemon::start()`, and on Linux a `FlameshotDBusAdapter` that
  registers the session-bus service `org.flameshot.Flameshot`. The tray icon
  (`TrayIcon`) and the update checker live here. It calls `qApp->exec()` and
  stays alive.
* **Short-lived CLI processes** — `flameshot gui|full|screen|launcher|config|
  search`: a `QCoreApplication` is created, arguments are parsed with the
  custom CLI framework (`src/cli`), and for capture commands
  `requestCaptureAndWait()` runs a nested event loop until the capture finishes;
  the process then exits with an `ErrCode` (`E_OK`, `E_ABORTED`, `E_DBUSCONN`,
  `E_SIG*` …).

Single-instance and respawn:

* On macOS/Windows `KDSingleApplication` elects one primary instance; secondary
  instances forward clipboard/pin requests over KDSA messages
  (`FlameshotDaemon::messageReceivedFromSecondaryInstance`).
* On Linux the daemon is D-Bus *activatable*: the package installs
  `/usr/share/dbus-1/services/org.flameshot.Flameshot.service`
  (`Exec=/usr/bin/flameshot`), so a session-bus call to a missing daemon makes
  `dbus-daemon` start a fresh one. `FlameshotDaemon::call()` uses **synchronous**
  session-bus calls, which is why a CLI copy/save reliably reaches the daemon.
* `Flameshot::setOrigin(Flameshot::CLI | Flameshot::DAEMON)` records which kind
  of process is running.

```
┌─────────────────────────── host session ───────────────────────────┐
│                                                                    │
│  flameshot (daemon)                                                │
│    ├─ TrayIcon ─────────────┐                                      │
│    ├─ FlameshotDBusAdapter  │  menu actions                        │
│    │   (org.flameshot.*)    ▼                                      │
│    └─ Flameshot::tagSearch/config/info/…                           │
│                                                                    │
│  flameshot gui   (short-lived CLI process)                         │
│    └─ CaptureWidget (editor) ──export──► Flameshot::exportCapture  │
│           │                                                        │
│           └─ COPY/PIN ──D-Bus (sync)──► daemon attach* ──► disk/   │
│                                         clipboard/TagStore/Pin     │
└────────────────────────────────────────────────────────────────────┘
```

## 2. Core layer (`src/core`)

### `Flameshot` — application facade (`flameshot.h/.cpp`)

QObject singleton (`instance()`), the hub every entry point talks to.

| Method | Role |
|---|---|
| `setOrigin()` / `origin()` | CLI vs daemon bookkeeping |
| `requestCapture(req)` | Entry point for CLI requests; switches on `CaptureRequest::captureMode()` and fires `QTimer(req.delay())` into `gui()` / `full()` / `screen()` |
| `gui(req)` | Creates the `CaptureWidget` (fullscreen overlay, or an image-sized editor window when `req.sourceImage()` is set — the fork's "open for editing" mode); waits out modal widgets first |
| `full(req)` / `screen(req, n)` | Grabs via `ScreenGrabber` (`grabFullDesktop()` / `grabEntireDesktop()` / `grabScreen()`) and calls `exportCapture()` directly (no editor) |
| `exportCapture(p, selection, req, unedited)` | Runs the `ExportTask` bitmask (see flows in §7): geometry/raw printing, save, copy, pin, upload; records tags; emits `captureTaken()` |
| `launcher()`, `config()`, `info()`, `tagSearch()`, `openSavePath()`, `history()` | Open the respective windows (kept in `QPointer` members) |
| `eventFilter()` | Fork guard: drops application-level `QEvent::Quit` while a capture window is open |
| signals `captureTaken(QPixmap)`, `captureFailed()` | Notify `requestCaptureAndWait()` in `main.cpp` to exit |

`setExternalWidget()` / `haveExternalWidget()` tell a CLI process whether the
daemon is hosting the widgets (affects when the CLI may quit).

### `FlameshotDaemon` — daemon side services (`flameshotdaemon.h/.cpp`)

* `start()`, `instance()` — lifecycle.
* Static relays used by capture processes: `createPin(capture, geometry)`,
  `copyToClipboard(capture, unedited, tags)`, `copyToClipboard(text, notification)`.
  On Linux these build a `QDBusMessage` (`createMethodCall()` + `call()`, a
  synchronous `sessionBus.call()`) — or call the `attach*` methods directly when
  this process *is* the daemon (`instance()`). On macOS/Windows they use
  `KDSingleApplication::sendMessage`.
* Private `attach*` slots (the D-Bus/KDSA endpoints): `attachPin`,
  `attachScreenshotToClipboard` (with `tags`), `attachTextToClipboard`. They
  deserialize the payload and perform clipboard/pin/disk work.
  `attachScreenshotToClipboard` tolerates missing `unedited`/`tags` fields via
  `QDataStream::atEnd()` so new senders can talk to older daemons.
* Tray: `initTrayIcon()`, `enableTrayIcon()`, `sendTrayNotification()`;
  `quitIfIdle()` for the idle-daemon behaviour.
* Update checker: `checkForUpdates()`, `getLatestAvailableVersion()`,
  `handleReplyCheckUpdates()`, signal `newVersionAvailable`.

### `FlameshotDBusAdapter` — D-Bus interface (`flameshotdbusadapter.h/.cpp`)

A `QDBusAbstractAdaptor` with `Q_CLASSINFO("D-Bus Interface",
"org.flameshot.Flameshot")`. Public slots: `captureScreen()` (→
`Flameshot::instance()->gui(GRAPHICAL_MODE)`), `attachScreenshotToClipboard`,
`attachTextToClipboard`, `attachPin`. This is the public D-Bus API; the
`attach*` slots forward into `FlameshotDaemon` (friend class).

### `CaptureRequest` — request value object (`capturerequest.h/.cpp`)

Carries everything from CLI/tray/D-Bus into the editor and back out to export:

* `CaptureMode { FULLSCREEN_MODE, GRAPHICAL_MODE, SCREEN_MODE }`
* `ExportTask` flag set `{ COPY, SAVE, PRINT_RAW, PRINT_GEOMETRY, PIN, UPLOAD,
  ACCEPT_ON_SELECT }` with `operator|` / `operator&`
* Mutators/accessors: `addTask()`, `removeTask()`, `addSaveTask(path)`,
  `addPinTask(geometry)`, `setInitialSelection()`,
  `setSelectedMonitor()` / `selectedMonitor()` / `hasSelectedMonitor()`,
  `id()`, `delay()`, `path()`, `data()`, `tasks()`, `initialSelection()`
* Fork additions: `tags()` / `setTags()` (labels assigned in the editor) and
  `sourceImage()` / `setSourceImage()` (edit an existing file instead of
  grabbing the screen).

Also in `src/core`: `GlobalShortcutFilter` (Windows hotkeys), `SignalDaemon`
(unix SIGINT/SIGTERM → `SignalDaemon::intSignalHandler` /
`termSignalHandler`), and the `ErrCode` enum in `flameshot.h`.

## 3. Editor layer (`src/widgets/capture`, `src/tools`)

### `CaptureWidget` — the annotation editor (`capturewidget.h/.cpp`)

One widget instance is the whole editing UI (fullscreen overlay or image-size
window in fork edit mode). Key members and methods:

* Construction: `initContext()` grabs the screenshot through `ScreenGrabber`
  into `m_context.screenshot` / `m_context.origScreenshot` (or loads
  `req.sourceImage()`), then `initSelection()`, `initPanel()`, `initButtons()`,
  `initShortcuts()`, `initHelpMessage()`, `initQuitPrompt()`.
* State: `m_context` (`CaptureContext`), `m_tools` (`QMap<CaptureTool::Type,
  CaptureTool*>`), `m_captureToolObjects` (annotation layers,
  `CaptureToolObjects`), `m_undoStack` (`QUndoStack` + `ModificationCommand`),
  `m_selection` (`SelectionWidget`), `m_magnifier`, `m_panel`/`m_sidePanel`
  (`UtilityPanel`, `SidePanelWidget`), `m_colorPicker`, `m_buttonHandler`,
  `m_notifierBox`, `m_activeTool` / `m_activeButton`.
* Input: mouse/key/wheel handlers route events to the active tool
  (`drawStart()` / `drawMove()` / `drawEnd()`), selection handles, grid snapping
  (`snapToGrid()`).
* Tool activation: a `CaptureToolButton` click reaches `handleButtonLeftClick()`
  → `setState()` → `tool->pressed(m_context)`; tool `requestAction()` signals
  arrive in `handleToolSignal(CaptureTool::Request)`.
* Finishing: when `m_captureDone` is set (e.g. by `REQ_CAPTURE_DONE_OK`), the
  editor stores the last region (`setLastRegion()`) and calls
  `Flameshot::instance()->exportCapture(pixmap(), geometry + widgetOffset,
  m_context.request, m_context.uneditedSelectedScreenshotArea())`.
* Public API: `pixmap()`, `commitCurrentTool()`, `setCaptureToolObjects()`,
  `showAppUpdateNotification()`; signals `colorChanged(QColor)`,
  `toolSizeChanged(int)`.

### `CaptureContext` — editor state bundle (`src/tools/capturecontext.h`)

Plain struct: `screenshot`, `origScreenshot`, `selection`, `color`, `savePath`,
`widgetOffset`, `mousePos`, `toolSize`, `circleCount`, `fullscreen`, `request`;
methods `selectedScreenshotArea()` and `uneditedSelectedScreenshotArea()`
(pre-annotation region).

### `CaptureTool` hierarchy (`src/tools/capturetool.h`)

`CaptureTool` (QObject) is the base: `Type` enum (`TYPE_PENCIL` … `TYPE_TAG`),
`Request` enum (`REQ_CLOSE_GUI`, `REQ_HIDE_GUI`, `REQ_UNDO_MODIFICATION`,
`REQ_REDO_MODIFICATION`, `REQ_SHOW_COLOR_PICKER`, `REQ_CAPTURE_DONE_OK`,
`REQ_CLEAR_SELECTION`, `REQ_ADD_CHILD_WIDGET`, `REQ_ADD_EXTERNAL_WIDGETS`,
`REQ_INCREASE/DECREASE_TOOL_SIZE`, `REQ_COMMIT_CURRENT_TOOL`), the drawing
virtuals (`pressed()`, `drawStart()`, `drawMove()`, `drawEnd()`, `process()`,
`paintMousePreview()`), metadata (`icon()`, `name()`, `type()`, `description()`),
`widget()` / `configurationWidget()`, `copy()`, and the `requestAction(Request)`
signal. Three intermediate bases group the tools:

* `AbstractActionTool` — click-and-done buttons: `CopyTool`, `SaveTool`,
  `ExitTool`, `PinTool`, `UndoTool`, `RedoTool`, `MoveTool`,
  `SizeIncreaseTool`, `SizeDecreaseTool`, `ImgUploaderTool`, `AppLauncher`,
  `AcceptTool`, and the fork's `TagTool`.
* `AbstractPathTool` — freehand drawing: `PencilTool`.
* `AbstractTwoPointTool` — drag-between-two-points: `LineTool`, `ArrowTool`,
  `RectangleTool`, `CircleTool`, `MarkerTool`, `PixelateTool`,
  `CircleCountTool`, `SelectionTool`, `InvertTool`.
* `TextTool` derives directly from `CaptureTool` and owns a `TextWidget`.

`ToolFactory::CreateTool(Type, parent)` is the instantiation hub used by the
capture widget and the launcher.

Supporting widgets: `CaptureToolButton`, `ButtonHandler`, `SelectionWidget`,
`MagnifierWidget`, `ColorPicker`, `UtilityPanel`, `SidePanelWidget`,
`NotifierBox`, `OverlayMessage`, `HoverEventFilter`, `ImageLabel`,
`LoadSpinner`, `ColorGrabWidget`.

## 4. Screen acquisition (`src/utils/screengrabber.{h,cpp}`)

`ScreenGrabber` abstracts "give me pixels":

* `grabEntireDesktop(ok, preSelectedMonitor)`, `grabFullDesktop(ok)`,
  `grabScreen(screen, ok)` — public entry points.
* Backends: `freeDesktopPortal()` (asynchronous xdg-desktop-portal
  `org.freedesktop.portal.Screenshot`, driven with a local event loop),
  `x11LegacyScreenshot()`, `unixScreenshot(ok)`; the choice depends on
  `DesktopInfo` and the `useX11LegacyScreenshot` setting.
* Monitor selection UI: `createMonitorPreviews()` → `MonitorPreview` widgets →
  `selectMonitorAndCrop()` / `cropToMonitor()`; `adjustDevicePixelRatio()`.

## 5. Export & persistence (`src/utils`)

### `screenshotsaver` (free functions, `screenshotsaver.h/.cpp`)

| Function | Role |
|---|---|
| `saveToFilesystem(capture, path, messagePrefix, savedPath*)` | Write PNG to a directory or filename pattern (`FileNameHandler::properScreenshotPath`); reports the final path |
| `saveToFilesystemGUI(capture, tags)` | `ShowSaveFileDialog()` then `saveToFilesystem()`; records tags |
| `saveCopyToFilesystem(capture, unedited, tags)` | On-disk copy under `~/flameshot/` plus `<base>_unedited.png`; records tags for both files |
| `saveToClipboard(capture, unedited, tags)`, `saveToClipboardMime()`, `saveToClipboardGnomeWorkaround()` | Clipboard export (the GNOME/Wayland variant keeps a widget alive until the data is fetched) |

### `TagStore` — fork's tag database (`tagstore.h/.cpp`)

SQLite store in `QStandardPaths::AppDataLocation`
(`~/.local/share/flameshot/flameshot/flameshot.db` on Linux), normalized schema
`screenshots` / `tags` / `screenshot_tags`. Methods: `instance()`,
`addScreenshot(path, tags)` (indexes **every** saved file, tagged or not;
re-tagging replaces), `tagsFor(path)`, `allTags()`, `tagsWithCounts()`,
`searchByTag(tag, ascending)` (skips files missing on disk). A `BUSY_TIMEOUT`
connect option lets the daemon and CLI processes share the database.

Other utils: `ConfigHandler` (ini + shortcuts, e.g. `TYPE_TAG` keys),
`FileNameHandler`, `PathInfo`, `AbstractLogger`, `SystemNotification`,
`History` (upload history), `CacheUtils`.

## 6. Fork extensions: tagging & search

* `TagTool` (`src/tools/tag/`) — an `AbstractActionTool` in the editor toolbar;
  `pressed(context)` opens `TagDialog` parented to the active capture window;
  on accept it calls `context.request.setTags(...)`.
* `TagDialog` (`src/widgets/tagdialog.{h,cpp}`) — tag input with a completer
  over `TagStore::allTags()`, list of chosen tags, `Return` to add/accept.
* `TagSearchWindow` (`src/widgets/tagsearchwindow.{h,cpp}`) — opened by
  `Flameshot::tagSearch()` (tray action "Search screenshots" or
  `flameshot search`). Sidebar lists tags with counts (`TagStore::
  tagsWithCounts()`); tag input + Search; sort combo (newest/oldest first →
  `searchByTag(tag, ascending)`); thumbnail-size slider (debounced rebuild,
  adaptive column count); clicking a thumbnail calls `openForEditing(path)` →
  `CaptureRequest(GRAPHICAL_MODE)` + `setSourceImage(path)` →
  `Flameshot::gui()` (image-sized editor).
* Tags travel inside `CaptureRequest::tags()` from the editor through
  `Flameshot::exportCapture()` into `screenshotsaver` / the daemon, which write
  the `TagStore` rows for every produced file.

## 7. End-to-end message flows

### 7.1 CLI capture with copy (`flameshot gui -c`)

1. `main.cpp` parses `gui`, builds a `CaptureRequest` (`GRAPHICAL_MODE`,
   `COPY` task), calls `requestCaptureAndWait()`.
2. `Flameshot::requestCapture()` → `QTimer(delay)` → `Flameshot::gui(req)` →
   `CaptureWidget` (grab via `ScreenGrabber`).
3. User annotates; clicks **Copy** → `CopyTool::pressed()` →
   `emit requestAction(REQ_CAPTURE_DONE_OK)` → `CaptureWidget::
   handleToolSignal()` sets `m_captureDone`; the editor closes and calls
   `Flameshot::exportCapture(pixmap(), geometry, req, unedited)`.
4. `exportCapture()` sees the `COPY` task → `FlameshotDaemon::copyToClipboard(
   capture, unedited, tags)` → in the CLI process this is a synchronous D-Bus
   call → daemon's `attachScreenshotToClipboard()` → clipboard write +
   `saveCopyToFilesystem()` (`~/flameshot/` + `_unedited`) +
   `TagStore::addScreenshot()` per file.
5. `captureTaken` → `requestCaptureAndWait()` exits with `E_OK`.

### 7.2 Tray-triggered capture

`TrayIcon` menu action → `Flameshot::requestCapture()` inside the **daemon**
process; the same editor is hosted there (widget lifetime tracked via
`m_widgets` / `isThisInstanceHostingWidgets()`), and export runs in the daemon.

### 7.3 External D-Bus capture

A client calling `org.flameshot.Flameshot.captureScreen()` lands in
`FlameshotDBusAdapter::captureScreen()` → `Flameshot::gui(GRAPHICAL_MODE)` in
the daemon.

### 7.4 Headless export (`flameshot full` / `screen`)

`Flameshot::full()` / `screen()` → `ScreenGrabber` grab → `exportCapture()`
directly (no editor); `PRINT_RAW` / `PRINT_GEOMETRY` write to stdout.

### 7.5 Tag → search → re-edit (fork)

`TagTool::pressed()` → `TagDialog` → `request.setTags()` → export writes
`TagStore` rows → later `TagSearchWindow` reads `tagsWithCounts()` /
`searchByTag()` → thumbnail click → `openForEditing()` → `Flameshot::gui()`
with `sourceImage()` → edited copy saved (and re-tagged) as usual.

### 7.6 Package upgrade lifecycle

`packaging/debian/postinst` stops a running daemon on install/upgrade and
best-effort restarts the new binary (the daemon is D-Bus activatable, so it
also respawns on demand); `postrm` stops it on removal. This prevents a stale
pre-upgrade daemon from serving captures with old code.
### 7.7 Flow: unedited original over D-Bus, dual filesystem save

The copy path ships *both* pixmaps from the capturing process to the daemon
and keeps a paired copy of each on disk:

1. `CaptureWidget` keeps two pixmaps: `m_context.screenshot` (annotated) and
   `m_context.origScreenshot` (the raw grab). When the capture finishes it
   calls `Flameshot::exportCapture(pixmap(), geometry, m_context.request,
   m_context.uneditedSelectedScreenshotArea())` — the last argument is the
   *pre-annotation* crop of the selection.
2. `Flameshot::exportCapture()` sees the `COPY` task and calls
   `FlameshotDaemon::copyToClipboard(capture, unedited, tags)`.
3. Serialization: a `QDataStream` writes `capture`, `unedited` and `tags`
   into a `QByteArray`. On Linux that byte string is the single argument of a
   session-bus method call (`createMethodCall("attachScreenshotToClipboard")`
   plus `FlameshotDaemon::call()`, a synchronous `QDBusConnection::call()`);
   on macOS/Windows the method name is prefixed and the payload travels as a
   KDSA message instead. If the calling process *is* the daemon, the attach
   method runs directly instead of crossing the bus.
4. The daemon deserializes in
   `FlameshotDaemon::attachScreenshotToClipboard()`; `QDataStream::atEnd()`
   guards tolerate payloads from senders that omit `unedited`/`tags`.
5. The daemon blocks clipboard signals (`m_hostingClipboard`,
   `clipboard->blockSignals(true)`), calls
   `saveToClipboard(pixmap, unedited, tags)`, then unblocks.
6. `saveToClipboard()` calls `saveCopyToFilesystem()`: it creates
   `~/flameshot/`, derives the edited filename via
   `FileNameHandler::properScreenshotPath()` and writes it with
   `saveCopyImage()`. When `unedited` is non-null it also writes
   `<base>_unedited.png` next to it, so the pair stays together on disk.
7. `TagStore::addScreenshot()` records *both* files (and untagged captures
   too), so an empty search lists them and a tag search finds either copy.
8. Optionally (`saveAfterCopy` plus a non-empty `savePath`) the edited
   capture is additionally written through `saveToFilesystem()` and recorded
   in `TagStore` as well.
9. Finally the clipboard is filled: `saveToClipboardMime()` (png or jpeg) or
   `QClipboard::setPixmap()` on X11; Wayland forces the png-mime path and
   macOS always serializes, because a lazy clipboard dies with the process.

Note: the explicit **Save** task (Ctrl+S, `--path`) writes only the edited
file — the `_unedited` companion is a property of the *copy* path. The **Pin**
path (`FlameshotDaemon::createPin`) sends only the annotated capture.

## 8. Tag database (SQLite): architecture & schema

The fork's tagging feature persists file-to-tag mappings in a small SQLite
database managed by `TagStore` (`src/utils/tagstore.h/.cpp`).

### 8.1 Connection & lifecycle

* Singleton `TagStore::instance()`; one `QSqlDatabase` connection named
  `flameshot-tagstore`, driver `QSQLITE`.
* Location: `QStandardPaths::AppDataLocation` + `/flameshot.db` — on Linux
  `~/.local/share/flameshot/flameshot/flameshot.db`, because Qt6 nests the
  organization under the application name; the directory is created with
  `QDir().mkpath()`.
* Concurrency: the daemon and the short-lived CLI processes share the file,
  so the connection sets `QSQLITE_BUSY_TIMEOUT=5000` and waits for locks
  instead of failing on concurrent writes.
* The schema is created idempotently on first use
  (`CREATE TABLE IF NOT EXISTS …`) with `PRAGMA foreign_keys = ON`.
* Every method is a no-op when the database could not be opened, so a broken
  DB degrades gracefully instead of crashing captures.

### 8.2 Schema

```sql
PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS screenshots (
  id         INTEGER PRIMARY KEY AUTOINCREMENT,
  path       TEXT NOT NULL UNIQUE,
  created_at TEXT NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE IF NOT EXISTS tags (
  id   INTEGER PRIMARY KEY AUTOINCREMENT,
  name TEXT NOT NULL UNIQUE COLLATE NOCASE
);

CREATE TABLE IF NOT EXISTS screenshot_tags (
  screenshot_id INTEGER NOT NULL REFERENCES screenshots(id) ON DELETE CASCADE,
  tag_id        INTEGER NOT NULL REFERENCES tags(id)        ON DELETE CASCADE,
  PRIMARY KEY (screenshot_id, tag_id)
);

CREATE INDEX IF NOT EXISTS idx_screenshot_tags_tag ON screenshot_tags(tag_id);
```

* `screenshots` — one row per saved file (edited *and* `_unedited` copies,
  untagged captures included). `path UNIQUE` makes re-recording idempotent;
  `created_at` drives the search ordering.
* `tags` — one row per distinct tag name; `COLLATE NOCASE` combined with
  `UNIQUE` gives case-insensitive identity, and the first spelling used wins.
* `screenshot_tags` — the many-to-many link. The composite primary key
  prevents duplicate links; `ON DELETE CASCADE` on both foreign keys keeps the
  link table consistent if a screenshot row is ever removed.
* The extra index on `tag_id` speeds "which screenshots carry tag X"
  lookups (`searchByTag`, `tagsWithCounts`).

<!--TAG-SCHEMA-DIAGRAM-->

### 8.3 Methods & semantics

| Method | Role |
|---|---|
| `addScreenshot(path, tags)` | Records the file (even without tags); when tags are given it replaces the file's previous tags. Names are normalized (trim, drop empties, case-insensitive dedupe). Runs in a transaction and rolls back on failure. |
| `tagsFor(path)` | Tags of one file, alphabetical — used by thumbnail tooltips. |
| `allTags()` | Distinct tag names for the `TagDialog` completer. |
| `tagsWithCounts()` | (tag, count) pairs, most used first, ties alphabetical; counts only files that still exist on disk. |
| `searchByTag(tag, ascending)` | Files carrying `tag` (case-insensitive), ordered by `created_at` (insertion order breaks ties), newest first by default; missing files are skipped; an empty tag returns every indexed screenshot. |

### 8.4 Who writes, who reads

* **Writers:** `screenshotsaver` (`saveCopyToFilesystem`, `saveToClipboard`,
  `saveToFilesystemGUI`, the save-after-copy path) and the save branch of
  `Flameshot::exportCapture()` — i.e. whichever process (daemon or CLI)
  performed the export, which is why the busy timeout matters.
* **Readers:** `TagDialog` (completer via `allTags`) and `TagSearchWindow`
  (counts panel via `tagsWithCounts`, results via `searchByTag`, tooltips via
  `tagsFor`).
* **Consistency rule:** counts and search results both filter to files that
  still exist, so the numbers shown in the sidebar always match what a search
  returns.
