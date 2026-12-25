# SnowLite

A lightweight, offline-first note-taking application for Windows. Native Win32 GUI, a single SQLite database file, no network access, no account, no background services.

---

## Features

**Editor**

- Rich text editing on the native Windows RichEdit control: fonts, text color, highlight background, superscript/subscript, bullet lists, to-do items.
- Tables — insert a table, then add or remove rows and columns (up to 200 rows per table).
- Images — paste from the clipboard (under 100 KB per image). A WIC-based compatibility layer keeps images intact on Windows 7, where RichEdit 4.1 would otherwise drop them silently.

**Organization**

- Note list with pin-to-top, a per-note read-only flag, and per-note password encryption.
- Tags, comma-separated, with a filter dropdown in the list panel.
- Multi-selection with `Shift` / `Ctrl`, plus batch read-only operations.

**Search**

- Full-text search (SQLite FTS5) across note bodies, attachment names and table text.
- Three modes toggled in the search box: case-insensitive, case-sensitive, title-only.
- `Ctrl+7` / `Ctrl+8` step through matches backward / forward.

**Links**

- **Internal links** — write `[Another Note Title]` in the body. If a note with exactly that title exists in the current database, the bracketed text turns dark red; double-click jumps to it. `Alt+←` goes back.
- **Explicit internal links** — select text, right-click → *Create internal link*, to produce a blue hyperlink that jumps on a single click.
- **Attachments** — insert via the menu or drag-and-drop. The file is copied into the managed `files\` folder and a blue `» filename` link is inserted at the cursor.

**Import / Export**

- **XML** — full backup and migration format. Preserves fonts, formatting, tables, encryption state and tags; restores exactly.
- **CSV** — plain-text exchange format for editing in Excel and similar tools. No formatting; notes with an existing title are merged on import.

**Data**

- Everything lives next to the executable: `databases\SnowLite.db` plus the `files\` attachment folder. Copy the folder and you have copied everything.
- Multiple databases supported — create, open and switch from the *Database* menu.
- Auto-save every 3 minutes.

---

## Attachment handling

Attachments are managed rather than referenced, so a note never breaks because a file moved.

**Choosing where files go**

On insert (menu or drag-and-drop) a dialog asks where to store the file: the `files\` root, or any one-level subfolder under it. You can create a new subfolder from the same dialog, and the last used location is remembered.

**Safety**

Every path is validated before a file is opened:

- Files must resolve inside the `files\` root; the root, each subfolder and the file itself must be real directories or files, not reparse points.
- Relative paths may not contain `..`, drive letters or backslashes. Subfolder names may not be reserved device names (`CON`, `PRN`, `AUX`, `NUL`, `COM1`–`COM9`, `LPT1`–`LPT9`).
- Executable and script extensions are blocked from opening, with a fallback to the alternate name before refusing.
- Over-long names are truncated with the extension preserved, and the rename is reported in the completion dialog. Subfolder names are capped at 100 characters, file names at 255, and the full path must stay under `MAX_PATH` (Windows 7 has no long-path support).
- Per-file size limit: 500 MB.

**Right-click menu on an attachment link**

- *Open file*
- *Open containing folder* — opens Explorer with the file selected
- *Save file as…*

---

## Encryption

Notes can be encrypted individually with a password:

- Key derivation: PBKDF2, 200,000 iterations, 16-byte random salt (via CNG / `bcrypt`).
- Content: AES-256-CBC with a separate HMAC key. Only a verification segment of the derived material is stored — the content key is never written to disk.
- Encrypted notes are skipped by batch read-only operations and reported in the summary.

---

## Keyboard shortcuts

| Shortcut                   | Action                          |
| -------------------------- | ------------------------------- |
| `Ctrl+N`                   | New note                        |
| `Ctrl+S`                   | Save                            |
| `Ctrl+Del`                 | Delete note                     |
| `Ctrl+A` / `C` / `V` / `X` | Select all / copy / paste / cut |
| `Ctrl+B`                   | Bold                            |
| `Ctrl+Alt+F`               | Font dialog                     |
| `Ctrl+Shift+C`             | Text color                      |
| `Ctrl+Shift+H`             | Highlight background            |
| `Ctrl+Shift+P` / `D`       | Superscript / subscript         |
| `Ctrl+Shift+L`             | Bullet list                     |
| `Ctrl+;`                   | Insert date                     |
| `Ctrl+7` / `Ctrl+8`        | Find previous / next            |
| `Alt+←`                    | Back to previous note           |
| `F1`                       | Usage guide                     |

---

## Requirements

| Build                   | Runs on              | C runtime                 |
| ----------------------- | -------------------- | ------------------------- |
| `snowlitewin10v1.0.exe` | Windows 10 and later | UCRT (`api-ms-win-crt-*`) |
| `snowlitewin7v1.0.exe`  | Windows 7 and later  | `msvcrt.dll` only         |

No installer and no runtime redistributable. Copy the executable anywhere and run it — the `databases\` and `files\` folders are created on first launch.

---

## Building from source

The whole application is one C file (`snowlite.c`) plus the SQLite amalgamation.

**Prerequisites:** MSYS2 with MinGW-w64. Two toolchains are used — `ucrt64` for the Windows 10 build and `mingw64` for the Windows 7 build.

```bat
compileWIN10.bat    :: -> SnowLiteWin10.exe   (C:\msys64\ucrt64\bin, UCRT)
compileWIN7.bat     :: -> SnowLiteWin7.exe    (C:\msys64\mingw64\bin, msvcrt)
```

Or invoke the compiler directly:

```
CFLAGS  = -c -Os -Wall -Wextra -Wshadow -Wformat=2 -Warray-bounds=2 \
          -ffunction-sections -fdata-sections -DNDEBUG -D_CRT_SECURE_NO_WARNINGS
SQLITE  = -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED -DSQLITE_THREADSAFE=1 \
          -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_MEMSTATUS=0
LDFLAGS = -mwindows -s -Wl,--gc-sections -Wl,--strip-all
LIBS    = -lgdi32 -luser32 -lcomctl32 -lcomdlg32 -lole32 -luxtheme -ladvapi32 \
          -lcrypt32 -lbcrypt -lshlwapi -lshell32 -lws2_32 -lversion -lwindowscodecs -luuid
```

> **Build pitfall:** in Git Bash, `export PATH="C:/msys64/mingw64/bin:$PATH"` does **not** take effect — MSYS does not recognize the Windows-style path entry, so the build silently falls back to the `ucrt64` toolchain already on `PATH` and the "Windows 7" binary ends up linked against UCRT. Call the tools by absolute path (`/c/msys64/mingw64/bin/gcc.exe`) and verify the import table with `objdump -p` to confirm only `msvcrt.dll` is required.

---

## Repository layout

| Path                                   | Description                                       |
| -------------------------------------- | ------------------------------------------------- |
| `snowlite.c`                           | Application source                                |
| `sqlite3.c` / `sqlite3.h`              | SQLite amalgamation (third-party, unmodified)     |
| `snowlite.ico`                         | Application icon                                  |
| `resource.rc`                          | Resource script (icon + manifest)                 |
| `dpi-aware.manifest`                   | Visual styles and DPI-awareness manifest          |
| `snowlite-import-export-rules.html`    | CSV / XML import-export format reference          |
| `compileWIN10.bat` / `compileWIN7.bat` | Build scripts                                     |
| `databases\`                           | Database directory (created on first run)         |
| `files\`                               | Managed attachment storage (created on first run) |

---

## Known behavior

- Deleting a note does **not** delete its attachment files. They remain in `files\` as orphans — they take no space in the database and do not break any link.
- Moving or renaming a subfolder by hand invalidates existing links that point into it. There is no automatic repair.
- Empty subfolders are not cleaned up automatically.
- Search also matches subfolder names, since the link target text is part of the indexed content.
- Batch read-only operations process up to 2048 notes per invocation, in transactions of 500. When more notes are selected, the menu states how many will be processed and the completion dialog reports exactly what was changed, skipped and left untouched.

---

## License

No license has been granted yet. Until one is added, all rights are reserved.
