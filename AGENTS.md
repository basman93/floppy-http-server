# AGENTS.md

Notes for agents working in this repository.

## Goal

Tiny C99 HTTP server for a floppy web app. The server serves files from `data/` and stores blobs under `db/`. Application logic belongs in the browser, not in the server.

## Do not add

- No external libraries: no Lua, no TLS/OpenSSL, no SQLite
- Keep TMR in the server, do not move it to JavaScript
- No automatic floppy writes; save only on user action

## Code

- C99, sources under `src/`, public module ABI in `include/floppy_module.h`
- POSIX and Winsock, no further dependencies
- Database names: 1–7 characters from `a-z`, `0-9`, `_`, `-`
- Config is `server.conf` with `key=value`, no INI sections
- Optional LAN keys: `hosts` (comma-separated names or `*`) and `cross_site` (`0` or `1`)
- Example config is `server.conf.example`; copy it to `server.conf`
- Tokens: `db.<name>.read|write|delete=plain:...` or `sha256:...`
- Copies: `db.<name>.copies=1` or `3`, default `3`
- Modules: `module.<name>=<path>`, then `<name>.<key>=<value>`
- Modules include `floppy_module.h` from `include/`, not the core headers in `src/`
- Default build has the loader only; Lua and TLS stay optional modules
- Do not commit `server.conf` or `db/*.dat`; `server.conf.example` may be committed

## Build and run

```bash
make
./build/release/floppy-http-server
make debug
```

- Release: `build/release/`
- Debug: `build/debug/`
- Default: `127.0.0.1:8080`
- Demo blog: `data/demo/`, login `admin` / `admin`
- Demo snake: `data/demo2/`

## Changes

- Keep the README current when build, API, or config changes
- License is MIT; do not remove `LICENSE`
- Keep the binary small; do not weaken the release flags without a reason
- After server changes, run `make test`
- Tests live in `tests/` and must not go into `data/`
