#!/bin/sh
# Build the ROM inside the BlocksDS container.  Usage: ./build.sh [make arguments]
set -e
cd "$(dirname "$0")"
# make does not watch the assets: if any is newer than the ROM, have it packed again
[ -z "$(find nitrofs -newer ShobdonAirfieldDS.nds -type f 2>/dev/null | head -1)" ] || rm -f ShobdonAirfieldDS.nds
version=2.1.0                                               # of BlocksDS
id=$(git describe --tags --always --dirty 2>/dev/null || true)
exec docker run --rm -v "$PWD":/work -w /work -e BLOCKSDS=/opt/wonderful/thirdparty/blocksds/core -e BLOCKSDS_VERSION=$version -e BUILD_ID="$id" \
    skylyrac/blocksds:slim-v$version make -j8 "$@"
