#!/usr/bin/env bash
# Download and build one opponent engine for the CCRL test.
#
#   ccrltest/build_opponents.sh <file> <github-url> <tag> "<build command>" <binary>
#
# Example (run in a WSL terminal, in the project folder):
#   ccrltest/build_opponents.sh Stash-17.0 https://github.com/mhouppin/stash-bot v17.0 \
#       "cd src && make -j4 ARCH=x86-64-modern EXE=stash" src/stash
#   -> ccrltest/engines/Stash-17.0
#
# You normally don't need to run this yourself: ChessFishCCRLTest runs it for every opponent in
# ccrltest/settings.hpp whose program is missing, or was built from another repository or tag.
#
# The source is downloaded into a temporary folder (only that one tag) and removed afterwards;
# only the finished program is kept, in ccrltest/engines/ (not part of your Git repository).
set -euo pipefail

if [ $# -lt 5 ]; then
    echo "usage: $0 <file> <github-url> <tag> \"<build command>\" <binary>"
    exit 1
fi
file="$1"; repo="$2"; tag="$3"; build="$4"; binary="$5"

project="$(cd "$(dirname "$0")/.." && pwd)"
engines="$project/ccrltest/engines"
mkdir -p "$engines"

work="$(mktemp -d /tmp/ccrl-opponent-XXXXXX)"
trap 'rm -rf "$work"' EXIT

echo "Downloading $repo at $tag"
git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$tag" "$repo" "$work/src"

echo "Building: $build"
( cd "$work/src" && bash -c "$build" )

if [ ! -x "$work/src/$binary" ]; then
    echo "The build finished, but $binary was not made. Check the build command in ccrltest/settings.hpp."
    exit 1
fi
cp "$work/src/$binary" "$engines/$file"
echo "$repo $tag" > "$engines/$file.tag"   # lets the test see when a rebuild is needed
echo "Done: ccrltest/engines/$file"
