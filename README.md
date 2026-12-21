# floppy-http-server

Small C99 HTTP server for a web application on a 1.44 MB floppy disk (FAT12). The server serves static files from `data/` and stores database blobs under `db/`, with three copies by default. Application logic lives in the browser.

Repository: https://github.com/basman93/floppy-http-server

The default build contains the HTTP core and the module loader. Lua and TLS can follow later as optional modules.

## Build

```bash
make            # Release → build/release/floppy-http-server
make debug      # Debug   → build/debug/floppy-http-server
make all        # both
make clean      # removes build/
make test       # unit tests and HTTP smoke test
```

Tests live in `tests/` and run from `build/test/`. They are not copied to the floppy. `make test` deletes `build/test/` afterwards.

Release is optimized, stripped, and built without unwind tables. Debug builds with `-O0 -g`. Linux links `libdl` for the module loader. On Windows the Makefile links `ws2_32` (`mingw32-make`).

## Start

```bash
./build/release/floppy-http-server
./build/release/floppy-http-server --port 8080 --data data --db db
./build/release/floppy-http-server --config server.conf
./build/release/floppy-http-server --wsl
./build/release/floppy-http-server --wsl --hosts 192.168.0.10
./build/release/floppy-http-server --cross-site
./build/release/floppy-http-server --sha256 hallo123
```

- Default: `127.0.0.1:8080`, files from `data/`, databases from `db/`
- Precedence: default, then config, then CLI
- `server.conf` is optional; `--config FILE` makes the given file required
- Copy `server.conf.example` to `server.conf` for the demo tokens
- `--wsl`: bind to `0.0.0.0`
- `--hosts LIST`: extra `Host` names, comma-separated, or `*`
- `--cross-site`: allow foreign `Origin`/`Referer` and send CORS headers
- `--port N`: TCP port 1–65535
- `--data DIR`: directory of static files
- `--db DIR`: directory of database copies
- `--config FILE`: config file, default `server.conf`
- `--sha256 TEXT`: print the SHA-256 hex of `TEXT` and exit

## Configuration

Copy the example file, then edit the local copy:

```bash
cp server.conf.example server.conf
```

`server.conf` stays local and is not committed. Example contents:

```
port=8080
data=data
db=db
wsl=0
hosts=
cross_site=0
db.blog.write=plain:admin
db.blog.delete=plain:admin
db.note.copies=1
```

Keys: `port`, `data`, `db`, `wsl`, `hosts`, `cross_site`, plus optional `db.<name>.read`, `db.<name>.write`, `db.<name>.delete`, and `db.<name>.copies`. Token values: `plain:<token>` or `sha256:<64 hex>`. Empty or missing tokens leave that action open; that is intentional so a database can stay usable without auth. `copies` is `1` or `3`; omitted means `3`.

`hosts` adds allowed `Host` names besides `localhost`, `127.0.0.1`, and `[::1]`. Use a comma-separated list such as `192.168.0.10,stick.local`, or `*` for any host. Empty keeps localhost only. LAN access also needs `wsl=1` so the server binds to `0.0.0.0`.

`cross_site=1` skips the Origin/Referer check on `PUT`/`POST`/`DELETE` and adds CORS headers. Default `0` keeps same-site browser writes.

Optional modules:

```
module.echo=echo.mod
echo.body=pong
```

- `module.<name>=<path>` loads a shared library. A bare file name is read from the current directory.
- Keys `<name>.<key>` belong to that module and are applied after the library is loaded.
- Unknown keys are rejected.
- At most 8 modules. Module names are 1–15 characters from `a-z`, `0-9`, `_`, `-`.
- On a FAT12 floppy, use 8.3 file names such as `lua.mod`.

## Demo

`GET /` serves `data/index.html` with links to the demos.

- Blog: `data/demo/`, http://localhost:8080/demo/. Reading works without login. Editing: `admin` / `admin`. This login is a client-side demo; the write token is the same example password.
- Snake: `data/demo2/`, http://localhost:8080/demo2/. Play with arrows or WASD. After game over, enter a name and save. The scoreboard is stored in `/db/snake` and stays writable without a token unless one is configured.

## HTTP API

Static files:

- `GET /` serves `data/index.html` with the demo links
- `GET` and `HEAD` serve assets from `data/` with a matching `Content-Type` and `Cache-Control: no-store`
- Directories such as `/demo` serve `index.html`; a missing trailing slash redirects to `/demo/`
- `.dat`, `.tmp`, `.exe`, and paths containing `..` are rejected with `403 Forbidden`
- Resolved paths must stay under the data directory

Blob API (`/db/<name>`, name 1–7 characters from `a-z`, `0-9`, `_`, `-`):

- `GET /db/<name>`: repaired raw stream, `application/octet-stream`, or `404`
- `HEAD /db/<name>`: existence and `Content-Length` without reading content
- `PUT` / `POST`: raw body, `201` on create, `200` on update
- `DELETE`: removes every copy `1`–`3`, `204` or `404`
- `OPTIONS`: `204`
- Configured tokens require `Authorization: Bearer <token>`, otherwise `401`
- Maximum blob size: 400 KB, otherwise `413`

## Storage

- Default: a resource `<name>` is stored as `db/<name>1.dat`, `db/<name>2.dat`, `db/<name>3.dat`
- `db.<name>.copies=1` stores only `db/<name>1.dat`
- Writes go to the matching `*.tmp` files first, then rename the live copies
- With three copies, reads use majority voting and repair damaged copies
- Switching a database to one copy takes effect on the next write, which also removes leftover `2` and `3` files
- Switching back to three copies lets the next read recreate the missing copies

## Security

- Bind to `127.0.0.1` by default
- `Host` must be `localhost`, `127.0.0.1`, or `[::1]` with the listen port, unless `hosts` allows more
- Mutating requests with a foreign `Origin`/`Referer` are rejected unless `cross_site=1`
- Missing `Origin` and `Referer` stay allowed so CLI clients such as `curl` can write
- CORS headers are sent only when `cross_site=1`
- Empty or omitted tokens leave that database action open
- Database copies are opened without following symlinks
- Request read timeout 10 seconds, static files max. 512 KB

## Modules

A module is a shared library that exports:

```c
const floppy_module *floppy_module_entry(const floppy_host *host);
```

The ABI is in `include/floppy_module.h`. A module includes that header only and is built with `-Iinclude`. It can take config keys, handle HTTP requests, and optionally wrap accept/read/write for transports such as TLS. `tests/echo_mod.c` is a minimal example used by `make test`.

## Limits

| Limit | Value |
| --- | --- |
| Floppy capacity | 1.44 MB, FAT12, 8.3 names |
| Default bind | `127.0.0.1:8080` |
| TCP port | 1–65535 |
| Listen backlog | 8 |
| Database name | 1–7 characters from `a-z`, `0-9`, `_`, `-` |
| Database copies | `1` or `3` per database, default `3` |
| Blob size | 400 KB |
| Static file size | 512 KB |
| Request headers | 8192 bytes |
| Path buffer | 512 bytes |
| Resolved path | 4096 bytes |
| Request read timeout | 10 seconds |
| Token length | 64 characters |
| Token slots | 16 databases |
| Modules | 8 |
| Module name | 1–15 characters from `a-z`, `0-9`, `_`, `-` |
| Module ABI | 1 |

- Target systems: Linux and Windows
- Default build: POSIX, Winsock, and the system loader (`dlopen` / `LoadLibrary`)
- Optional modules are separate shared libraries

## License

MIT. See [LICENSE](LICENSE). Use at your own risk, without warranty. Redistributions must keep the copyright notice and the license.
