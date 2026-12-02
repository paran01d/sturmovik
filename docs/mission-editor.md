# The mission editor

`sturmovik --mission-editor` serves the mission editor to your browser from the game itself. What the
editor edits is `docs/formats/custom-missions.md`.

## Using it

```
$ sturmovik --mission-editor

  Mission editor: http://127.0.0.1:41875/?key=...
  (Ctrl+C or the editor's Close button to stop)
```

The address opens in your default browser; if that fails, open it yourself. Options: `--no-open` (no
browser), `--editor-port N` (default 0: any free port), `--missions-dir DIR` (edit that folder instead
of `missions/` in the config folder), `--data DIR` and `--settings FILE` as always (the games the
editor starts get them too).

- **Missions** (left): the files of the folder; a cross and a reason mark those the game cannot fly.
  Click to open; New, Duplicate, Delete.
- **Save** (Ctrl+S) writes into the folder. A dot marks unsaved changes. If the file changed on disk
  since you opened it, the page asks before it overwrites it. Unfinished missions can be saved.
- **Problems**: the page's checks and, half a second after each change, the game's own validator (the
  one of `--validate-mission`), with the line it means.
- **Fly it / Explore**: saves, then starts the game in a window of its own (at most four at once).
  The editor goes on meanwhile, and closing it leaves those games running.
- **Explore markers** (M in explore mode) are offered for import within a few seconds; Clear deletes
  the markers file.
- If the tab crashes, unsaved changes are offered again the next time the address is opened. A file
  that is not UTF-8, or whose parts have the wrong form, is not opened, so saving can't damage it.
- **Open mission / Import original** bring a mission in under a free name, unsaved until you save it.
- **Close editor** or Ctrl+C in the terminal stops the server; a second Ctrl+C ends it at once.

Reloading the tab keeps the session; unsaved changes are asked about. Opened as a file
(`mission-editor/index.html` in the config folder), the page works as before: no server, saving by
download. That is also what the **classic Windows 98 / XP build** does: it has no server.

## API

JSON, on `http://127.0.0.1:PORT/api/`. Each request needs the session's key: the header
`X-Editor-Key: KEY`, or `?key=KEY`. Errors are `{"error": "..."}` with the status.

| Request | Answer |
|---|---|
| `GET info` | `server`, `version`, `years`, `data_dir`, `missions_dir`, `markers_file`, `program` |
| `GET world/YEAR` | the data of `--export-world YEAR` (made once a session) |
| `GET missions` | `missions`: `name`, `title`, `year`, `valid`, `reason`, `editable`, `mtime` (seconds), `etag` |
| `GET missions/NAME` | `name`, `text` (the file), `etag`, `mtime` |
| `PUT missions/NAME` | the body is the file, stored byte for byte. `If-Match: ETAG` and `If-None-Match: *` (must be new) give 409 with the current `etag` / `exists` if they don't hold; neither: overwrites. Answers `etag`, `mtime`, `valid`, `messages` |
| `DELETE missions/NAME` | `If-Match` as above |
| `POST validate` | the body is a mission; `valid`, `messages` (`line`, 0 = none; `text`). The validator stops at the first error |
| `GET markers`, `DELETE markers` | `explore-markers.json` |
| `POST run` | `{"mode": "fly" or "explore", "mission": NAME}`; `pid` |
| `POST shutdown` | stops the server |

An etag is a hash of the file's bytes. Saving writes a temporary file in the folder and renames it.

## Security

The server can write files and start the game, so on a shared machine:

- It listens on 127.0.0.1 only, one session at a time, while `--mission-editor` runs.
- The key (128 random bits from the system, new each run) is needed for every API request; other
  users of the machine don't have it. The page removes it from the address bar and keeps it in the
  tab's session storage. (It is on the terminal, and for a moment in the arguments of `xdg-open` and
  perhaps the browser, where other users may see it unless `/proc` is mounted with `hidepid`:
  `--no-open` and pasting the address avoids that.)
- The `Host` must be `127.0.0.1:PORT` or `localhost:PORT` (DNS rebinding); an `Origin` must be the
  same; there are no CORS headers. The page has a Content-Security-Policy, cannot be framed and sends
  no referrer.
- Mission names are `[A-Za-z0-9 _-]{1,64}` (no space at either end, no DOS device names) plus `.json`,
  checked after percent-decoding, always in the missions folder. Symbolic links there are neither
  read, written, deleted nor flown through the API.
- The page's files are a fixed list; nothing else is served. Bodies are capped at 1 MB, heads at
  16 KB, 5 s for a silent connection. The game is started without a shell.
- HTTP itself is CivetWeb 1.16 with security patches (MIT, `third_party/civetweb/README.vendor`), built without TLS, CGI and
  file serving. Our handlers answer every path, so its file and form code is not used. It has 40 threads,
  because a browser's silent spare connections each hold one until the 5 s timeout.

Not covered: programs run by the same user (they can read the folder anyway).

## Code

`src/mods/cm_server.c` (requests and the API, on CivetWeb's threads: everything between reading a
request and sending its answer runs under one lock), `src/proc.c` (random bytes, processes), started by `custom_missions_editor` in `src/mods/cm_export.c`;
`tools/mission-editor/server.js` (the page's side). CMake leaves these, CivetWeb and
`STURMOVIK_EDITOR_SERVER` out with `STURMOVIK_BACKEND=win32`.

Test aids: `--headless` makes the games it starts headless; `SU_OPEN_TRACE=1` prints `open-url: URL`
instead of opening a browser. `tests/missions/run.sh` drives the API with curl and the page in
headless Chrome (`editor_server_ui.js`; `editor_findings.js`: the ways unsaved work could be lost).
