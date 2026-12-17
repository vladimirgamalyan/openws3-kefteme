#!/bin/sh
# One-command build in Docker (Linux, macOS, Git Bash): same as build.ps1.
#   ./build.sh            build + tests + simulator + screens
#   ./build.sh --pd       also the experimental USB-C PD boot variant (issue #3, README.md) into build-pd/
#   ./build.sh --colortest  also the colour-test firmware (a display test, no charging) into build-colortest/  (both: --pd --colortest)
#   ./build.sh --fonttest   also the font-test firmware (a display test, no charging) into build-fonttest/
set -e
cd "$(dirname "$0")"
image=whoopstor-fw-build:sdcc-4.6.0
docker build -q -t "$image" - < Dockerfile > /dev/null
steps='make && make test && make simtest && make screens-custom'
for a in "$@"; do
    [ "$a" = "--pd" ] && steps="$steps && make BUILD=build-pd EXTRA_CFLAGS=\"-DBYPASS_SETTLE=1 -DUSB_LATE=1\" all"
    [ "$a" = "--colortest" ] && steps="$steps && make BUILD=build-colortest EXTRA_CFLAGS=\"-DCOLOR_TEST=1\" all"
    [ "$a" = "--fonttest" ] && steps="$steps && make BUILD=build-fonttest EXTRA_CFLAGS=\"-DFONT_TEST=1\" all"
done
MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd):/src" -w /src "$image" sh -c "$steps"
