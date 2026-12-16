#!/usr/bin/env bash
# Every check CI runs on a pull request, in CI's order. Run it before a push.
#
#   tools/check.sh
set -euo pipefail
cd "$(dirname "$0")/.."
GOTOOLCHAIN=$(sed -n 's/^go_toolchain *= *//p' tools/pins.txt)
export GOTOOLCHAIN

step() { printf '\n===== %s\n' "$1"; }

step 'format C++'
python3 -I tools/format.py --check --install

step 'gofmt'
unformatted=$(gofmt -l tools/history tools/reference tools/shotreport tools/g2/match)
if [ -n "$unformatted" ]; then
    echo "run gofmt -w on: $unformatted" >&2
    exit 1
fi

step 'Go: history reader, reference parser, shot report'
(cd tools/history && go vet . && go test .)
(cd tools/reference && go vet .)
(cd tools/shotreport && go vet . && go test .)

step 'build and unit tests'
linux/build.sh --test

step 'hud-history: Go modules = notices'
python3 -I tools/third_party.py go-check out/linux/hud-history

step 'launcher end to end'
tests/linux/launcher_check.sh

step 'Python tests'
python3 -I -m unittest discover -s tools -p 'test_*.py'

step 'THIRD-PARTY-NOTICES.md'
python3 -I tools/third_party.py notices --check

printf '\nAll checks passed.\n'
