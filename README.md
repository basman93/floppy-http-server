# Floppy HTTP Server

Small C99 HTTP server for a web application on a 1.44 MB floppy disk (FAT12). The server serves static files from `data/` and stores database blobs with triple redundancy under `db/`. Application logic lives in the browser.

Lua and TLS support are not included.

## Build

```bash
make            # Release → build/release/floppy_server
make debug      # Debug   → build/debug/floppy_server
make all        # both
make clean      # removes build/
```

Release is optimized, stripped, and built without unwind tables. Debug builds with `-O0 -g`. On Windows the Makefile links `ws2_32` (`mingw32-make`).

## Start

```bash
./build/release/floppy_server
./build/release/floppy_server --port 8080 --data data --db db
./build/release/floppy_server --config server.conf
./build/release/floppy_server --wsl
./build/release/floppy_server --sha256 hallo123
```

- Default: `127.0.0.1:8080`, files from `data/`, databases from `db/`
- Precedence: default, then config, then CLI
- `server.conf` is optional; `--config FILE` makes the given file required
- `--wsl`: bind to `0.0.0.0`
- `--port N`: TCP port 1–65535
- `--data DIR`: directory of static files
- `--db DIR`: directory of database copies
- `--config FILE`: config file, default `server.conf`
- `--sha256 TEXT`: print the SHA-256 hex of `TEXT` and exit

## Configuration

Example `server.conf`:

```
port=8080
data=data
db=db
wsl=0
db.blog.write=plain:admin
db.blog.delete=plain:admin
```

Keys: `port`, `data`, `db`, `wsl`, plus optional `db.<name>.read`, `db.<name>.write`, and `db.<name>.delete`. Token values: `plain:<token>` or `sha256:<64 hex>`. Empty or missing tokens leave that action open.

## Demo

The example page lives under `data/demo/` and is available at http://localhost:8080/demo/. `GET /` redirects to the demo. Reading works without login. Editing: `admin` / `admin`.

## HTTP API

Static files:

- `GET /` serves `data/index.html`
- `GET` and `HEAD` serve assets from `data/` with a matching `Content-Type` and `Cache-Control: no-store`
- Directories such as `/demo` serve `index.html`; a missing trailing slash redirects to `/demo/`
- `.dat`, `.tmp`, `.exe`, and paths containing `..` are rejected with `403 Forbidden`
- Resolved paths must stay under the data directory

Blob API (`/db/<name>`, name 1–7 characters from `a-z`, `0-9`, `_`, `-`):

- `GET /db/<name>`: repaired raw stream, `application/octet-stream`, or `404`
- `HEAD /db/<name>`: existence and `Content-Length` without reading content
- `PUT` / `POST`: raw body, `201` on create, `200` on update
- `DELETE`: removes the three copies, `204` or `404`
- `OPTIONS`: `204`
- Configured tokens require `Authorization: Bearer <token>`, otherwise `401`
- Maximum blob size: 400 KB, otherwise `413`

## Storage

- A resource `<name>` is stored as `db/<name>1.dat`, `db/<name>2.dat`, `db/<name>3.dat`
- Writes go to all `*.tmp` files first, then rename the three copies
- Reads use majority voting across the three copies and repair damaged copies

## Security

- Bind to `127.0.0.1` by default
- `Host` must be `localhost`, `127.0.0.1`, or `[::1]` with the listen port
- Mutating browser requests with a foreign `Origin`/`Referer` are rejected
- No `Access-Control-Allow-Origin: *`
- Socket timeout 10 seconds, static files max. 512 KB

## Limits

- Floppy: 1.44 MB, FAT12
- Database names at most 7 characters, because of `<name>1.dat`
- Target systems: Linux and Windows
- No external libraries: no SQLite, no Lua, no OpenSSL

## License

MIT. See [LICENSE](LICENSE). Use at your own risk, without warranty. Redistributions must keep the copyright notice and the license.
