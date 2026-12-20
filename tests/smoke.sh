#!/bin/sh
# HTTP smoke test. Uses a temp dir and removes it afterwards.
set -eu

server=${1:-./build/release/floppy-http-server}
mod=${2:-}
port=18080
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d /tmp/floppy_smoke_XXXXXX)
pid=

cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    rm -rf "$tmp"
}
trap cleanup EXIT INT TERM

mkdir -p "$tmp/data/demo" "$tmp/db"
printf 'ok\n' > "$tmp/data/index.html"
printf 'demo\n' > "$tmp/data/demo/index.html"
cat > "$tmp/server.conf" <<'EOF'
port=18080
db.blog.write=plain:admin
db.blog.delete=plain:admin
db.note.copies=1
EOF

"$server" --config "$tmp/server.conf" --port "$port" --data "$tmp/data" --db "$tmp/db" \
    >"$tmp/server.log" 2>&1 &
pid=$!

i=0
while [ "$i" -lt 50 ]; do
    if curl -fsS "http://127.0.0.1:$port/" >/dev/null 2>&1; then
        break
    fi
    i=$((i + 1))
    sleep 0.1
done

code() {
    curl -sS -o "$tmp/body" -w '%{http_code}' "$@"
}

expect_code() {
    want=$1
    shift
    got=$(code "$@")
    if [ "$got" != "$want" ]; then
        echo "FAIL expected $want got $got for $*" >&2
        cat "$tmp/server.log" >&2 || true
        exit 1
    fi
}

expect_code 200 "http://127.0.0.1:$port/"
expect_code 200 "http://127.0.0.1:$port/demo/"
expect_code 404 "http://127.0.0.1:$port/db/blog"
expect_code 401 -X PUT --data-binary 'hello' "http://127.0.0.1:$port/db/blog"
expect_code 201 -X PUT -H 'Authorization: Bearer admin' --data-binary 'hello' \
    "http://127.0.0.1:$port/db/blog"
expect_code 200 "http://127.0.0.1:$port/db/blog"
test "$(cat "$tmp/body")" = hello
expect_code 400 "http://127.0.0.1:$port/db/abcdefghijklmnopqrst"
expect_code 403 --path-as-is "http://127.0.0.1:$port/../README.md"
expect_code 401 -X DELETE "http://127.0.0.1:$port/db/blog"
expect_code 204 -X DELETE -H 'Authorization: Bearer admin' "http://127.0.0.1:$port/db/blog"
expect_code 404 "http://127.0.0.1:$port/db/blog"
expect_code 201 -X PUT --data-binary 'solo' "http://127.0.0.1:$port/db/note"
test -f "$tmp/db/note1.dat"
test ! -f "$tmp/db/note2.dat"
test ! -f "$tmp/db/note3.dat"
expect_code 200 "http://127.0.0.1:$port/db/note"
test "$(cat "$tmp/body")" = solo

if [ -n "$pid" ]; then
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
    pid=
fi

if [ -n "$mod" ]; then
    port=18081
    cat > "$tmp/mod.conf" <<EOF
port=18081
module.echo=$mod
echo.body=pong
EOF
    "$server" --config "$tmp/mod.conf" --port "$port" --data "$tmp/data" --db "$tmp/db" \
        >"$tmp/mod.log" 2>&1 &
    pid=$!
    i=0
    while [ "$i" -lt 50 ]; do
        if curl -fsS "http://127.0.0.1:$port/echo" >/dev/null 2>&1; then
            break
        fi
        i=$((i + 1))
        sleep 0.1
    done
    expect_code 200 "http://127.0.0.1:$port/echo"
    test "$(cat "$tmp/body")" = pong
    expect_code 200 "http://127.0.0.1:$port/"
    expect_code 405 -X PUT --data-binary 'x' "http://127.0.0.1:$port/echo"
fi

echo "smoke tests ok"
