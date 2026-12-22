#!/usr/bin/env bash
# Build an older version of ChessFish5 as its own UCI program, for the compare test.
#
#   comparetest/build_version.sh <tag|branch|commit> [name]
#
# Examples (run in a WSL terminal, in the project folder):
#   comparetest/build_version.sh v7                     -> versions/chessfish-v7
#   comparetest/build_version.sh passed_pawn_bonus pp   -> versions/chessfish-pp
#   comparetest/build_version.sh HEAD~1 previous        -> versions/chessfish-previous
#
# You normally don't need to run this yourself: ChessFishCompareTest runs it when a version in
# comparetest/settings.hpp is missing or its tag/branch now points to a different commit.
#
# The version is checked out in a temporary folder (git worktree), so your own files, branch
# and uncommitted changes are not touched. Only committed code can be built this way.
set -euo pipefail

if [ $# -lt 1 ]; then
    echo "usage: $0 <tag|branch|commit> [name]"
    exit 1
fi
ref="$1"
name="${2:-$1}"
name="${name//\//-}"   # a branch like feature/x becomes feature-x

project="$(cd "$(dirname "$0")/.." && pwd)"
cd "$project"
commit="$(git rev-parse --verify --quiet "$ref^{commit}")" || { echo "Unknown tag, branch or commit: $ref"; exit 1; }

work="$(mktemp -d /tmp/chessfish-build-XXXXXX)"
cleanup() { git -C "$project" worktree remove --force "$work/src" >/dev/null 2>&1 || true; rm -rf "$work"; }
trap cleanup EXIT

echo "Building $ref ($(git log -1 --format='%h %s' "$commit"))"
git worktree add --detach --quiet "$work/src" "$commit"

generator=()
command -v ninja >/dev/null 2>&1 && generator=(-G Ninja)
cmake -S "$work/src" -B "$work/build" "${generator[@]}" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$work/build" --target ChessFish5UCI -j "$(nproc)"

mkdir -p "$project/versions"
cp "$work/build/ChessFish5UCI" "$project/versions/chessfish-$name"
echo "$commit" > "$project/versions/chessfish-$name.commit"   # lets the compare test see when a rebuild is needed
echo "Done: versions/chessfish-$name"
