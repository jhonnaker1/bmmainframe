//
// webui_fs.h
//
// BMC64 - A bare metal Commodore emulator for Raspberry Pi
// Copyright (C) 2026 aminch <https://github.com/aminch>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// From BMC64's src/webui/webui_fs.h, unchanged.
//
// Modified for BMApple2, BMAtariST, BMTI994A, BMTRS80 and BMMainframe.
//
// Filesystem endpoints for the web UI: directory listing and download
// (read-only) plus a single streamed upload path. All access is confined
// to the configured SD card volume and sandboxed against path traversal;
// upload additionally refuses a small denylist of config/firmware files.
// FatFs calls are serialised with the emulator by FF_FS_REENTRANT and
// chunked so a transfer never holds the volume lock for long.
//

#ifndef _webui_fs_h
#define _webui_fs_h

class CSocket;

// GET /api/volumes  -> JSON list of browsable volumes with size/free.
void WebUiFsVolumes(CSocket *socket);

// GET /api/fs/list?vol=SD&path=/dir  -> JSON directory listing.
void WebUiFsList(CSocket *socket, const char *query);

// GET /api/fs/download?vol=SD&path=/dir/file  -> raw file bytes.
void WebUiFsDownload(CSocket *socket, const char *query);

// POST /api/fs/upload?vol=SD&path=/dir/file  <- the raw request body is
// the file. prefetched[0..prefetched_len) are body bytes already read
// with the request headers; the remainder (up to content_length total)
// is streamed from the socket. content_length < 0 means no
// Content-Length header was sent (rejected with 411). An optional
// &mtime=YYYY-MM-DDTHH:MM:SS (local time) query parameter sets the
// file's modified time; without it the file gets the current FAT time.
void WebUiFsUpload(CSocket *socket, const char *query,
                   const unsigned char *prefetched, unsigned prefetched_len,
                   long content_length);

// POST /api/fs/save?vol=SD&path=/settings.txt  <- the raw request body
// replaces one of the editable config files (cmdline.txt, config.txt,
// wpa_supplicant.conf, bmmainframe.cfg): up to 256 KB of
// text, no NUL bytes. Written to "<name>.part", with the previous version
// kept as "<name>.bak". Arguments are as for WebUiFsUpload. GET /api/fs/list
// marks the editable entries with "edit":true.
void WebUiFsSave(CSocket *socket, const char *query,
                 const unsigned char *prefetched, unsigned prefetched_len,
                 long content_length);

// POST /api/fs/delete?vol=SD&path=/dir/file  -> remove a file (or an
// empty directory). The same protected paths as upload are refused.
// With &recursive=1 a directory is removed together with its contents (up
// to 24 levels deep). If something can't be deleted it stops there with 409.
void WebUiFsDelete(CSocket *socket, const char *query);

// POST /api/fs/mkdir?vol=SD&path=/dir/newname  -> create a folder. The
// last path segment is the new name (plain ASCII); its parent must exist.
// Refused (403) inside /firmware or under a protected name, and 409 when
// something of that name already exists.
void WebUiFsMkdir(CSocket *socket, const char *query);

// POST /api/fs/rename?vol=SD&path=/dir/old&to=new  -> rename a file or
// folder within its own folder; `to` is a bare plain-ASCII name. The
// protected paths are refused as the source or the new name, and 409 is
// answered if the new name is taken (a change of case only is allowed).
void WebUiFsRename(CSocket *socket, const char *query);

// POST /api/fs/autostart?vol=SD&path=/jobs/x.jcl  -> queue the file to be
// started: a job, put in the card reader, or a configuration (.cnf), which
// the mainframe is switched on with. Answers 202 once queued; the outcome
// isn't reported.
void WebUiFsAutostart(CSocket *socket, const char *query);

// GET /api/devices  -> {"devices":[{"address":"150","type":"3350",
// "file":"mvsres.3350","problem":""},...]}: the mainframe's, with why it
// doesn't have one that is off.
void WebUiDevices(CSocket *socket);

// GET /api/profiles  -> {"running":"main","message":"","profiles":[{"id":"main",
// "name":"Main","machine":"mvs38j",
// "media":[{"drive":"Configuration","image":"x.cnf"},...]},...]}
void WebUiProfiles(CSocket *socket);

// POST /api/profiles/switch?id=x, .../create?name=X, .../rename?id=x&name=X
// and .../delete?id=x (WHAT is the last part). A switch starts the machine again,
// and a new profile is the one running from then on. Answers once it is
// done: 409 with the reason if it can't be.
void WebUiProfileChange(CSocket *socket, const char *what, const char *query);

#endif
