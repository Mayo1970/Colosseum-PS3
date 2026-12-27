#!/bin/sh
# Builds in ps3dev-latest:latest, in the Docker volume pkmn-ps3: a Windows mount is too slow for 2,000 sources.
# Usage: [SYNC=ps3] build.sh <make arguments>; SYNC names what to copy first, to skip the slow copy of src.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 1
tar cf - --exclude=ps3/build --exclude=__pycache__ ${SYNC:-config src include ps3} |
    MSYS_NO_PATHCONV=1 docker run --rm -i -v pkmn-ps3:/w -w /w/ps3 ps3dev-latest:latest \
        sh -c 'tar xf - -C /w && make "$@"' make "$@"
