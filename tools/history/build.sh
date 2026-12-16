#!/usr/bin/env bash
# Builds hud-history reproducibly, without network code.
#
#   tools/history/build.sh [output]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$(realpath -m "${1:-$root/out/linux/hud-history}")
work=$root/out/obj/linux/history
module=github.com/markus-wa/demoinfocs-golang/v6

GOTOOLCHAIN=$(sed -n 's/^go_toolchain *= *//p' "$root/tools/pins.txt")
export GOTOOLCHAIN CGO_ENABLED=0 GOOS=linux GOARCH=amd64 GOAMD64=v1 GOFLAGS=-mod=readonly GOEXPERIMENT=
cd "$here"
go mod download
go mod verify

rm -rf "$work"
mkdir -p "$work"
cp -r "$(go list -m -f '{{.Dir}}' $module)" "$work/demoinfocs-golang"
chmod -R u+w "$work/demoinfocs-golang"
# NewParser's check for a CSTV broadcast reader links net/http: cut it from a copy of parser.go.
# tools/webreport/build.mjs makes the same cut for history.wasm.
python3 -I - "$work/demoinfocs-golang/pkg/demoinfocs/parser.go" <<'PY'
import hashlib
import sys

pinned = "cfa9210066c7358fef1f4938fa5b460c425a3abf726dc2bc6b4fe714f63eed31"
pieces = [
    '\t"github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/cstv"\n',
    "\tif _, ok := demostream.(*cstv.Reader); ok {\n\t\tcfg.Format = config.FormatCSTVBroadcast\n\t}\n\n",
]
data = open(sys.argv[1], "rb").read()
found = hashlib.sha256(data).hexdigest()
if found != pinned:
    sys.exit(f"{sys.argv[1]} has SHA-256 {found}, not {pinned}: check the patch for this version")
text = data.decode("utf-8")
for piece in pieces:
    if text.count(piece) != 1:
        sys.exit(f"parser.go doesn't hold this exactly once: {piece}")
    text = text.replace(piece, "")
open(sys.argv[1], "w", encoding="utf-8", newline="\n").write(text)
PY
cp go.mod go.sum "$work/"
printf '\nreplace %s => %s\n' "$module" "$(realpath --relative-to="$here" "$work/demoinfocs-golang" | sed 's|^[^.]|./&|')" \
    >> "$work/go.mod"

network=$(go list "-modfile=$work/go.mod" -deps . | grep -E '^net(/|$)|/cstv$' || true)
if [ -n "$network" ]; then
    echo "hud-history would contain network code: $network" >&2
    exit 1
fi
mkdir -p "$(dirname "$out")"
go build "-modfile=$work/go.mod" -trimpath -buildvcs=false '-ldflags=-s -w -buildid=' -o "$out" .
