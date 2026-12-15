#!/usr/bin/env bash
# Builds hud-history for Linux: build.ps1's steps, with the same pins and the same cut of the parser's network code.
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
# The hash and the pieces to cut come from build.ps1, so the two can't drift apart.
python3 -I - "$here/build.ps1" "$work/demoinfocs-golang/pkg/demoinfocs/parser.go" <<'PY'
import hashlib
import re
import sys

script = open(sys.argv[1], encoding="utf-8-sig").read()
pinned = re.search(r"\$parserSha256 = '([0-9a-f]{64})'", script).group(1)
block = re.search(r"\$cut = @\((.*?)\n\)", script, re.S).group(1)
pieces = re.findall(r'^\s*"((?:`.|[^`"])*)",?$', block, re.M)
escapes = {"t": "\t", "n": "\n", '"': '"', "`": "`"}
pieces = [re.sub(r"`(.)", lambda m: escapes[m.group(1)], piece) for piece in pieces]
if len(pieces) != 2:
    sys.exit("build.ps1's $cut has changed: update tools/history/build.sh")

data = open(sys.argv[2], "rb").read()
found = hashlib.sha256(data).hexdigest()
if found != pinned:
    sys.exit(f"{sys.argv[2]} has SHA-256 {found}, not {pinned}: check the patch for this version")
text = data.decode("utf-8")
for piece in pieces:
    if text.count(piece) != 1:
        sys.exit(f"parser.go doesn't hold this exactly once: {piece}")
    text = text.replace(piece, "")
open(sys.argv[2], "w", encoding="utf-8", newline="\n").write(text)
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
