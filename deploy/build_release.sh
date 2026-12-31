#!/usr/bin/env bash
# Build ChessFish5 as stand-alone UCI engines for a GitHub release / CCRL testers:
# Windows (.exe) and Linux, each for two CPU levels.
#
# Completely separate from the normal CMake builds: it does not use CMakeLists.txt or the
# out/build/... folders, and changes no source file. It compiles the same engine code as the
# ChessFish5UCI target, only without the visuals (PNG/OpenGL), statically linked so the programs
# need no extra DLLs/libraries, and for a fixed CPU level instead of -march=native:
#   x86-64-v2  runs on practically every 64-bit PC of the last ~12 years
#   x86-64-v3  needs AVX2 (Intel 2013+, AMD 2015+)
# Tested: same moves, scores and node counts as the native Linux build, same speed.
#
# Run in WSL, in the project folder:   deploy/build_release.sh
# One-time setup (Windows builds):      sudo apt install g++-mingw-w64-x86-64
# Result, in out/release/:              ChessFish5-<version>-windows-x86-64-v2.exe  (and -v3)
#                                       ChessFish5-<version>-linux-x86-64-v2        (and -v3)
set -euo pipefail

project="$(cd "$(dirname "$0")/.." && pwd)"
out="$project/out/release"

# the -posix compiler supports std::thread (the engine searches on a background thread)
cxx="$(command -v x86_64-w64-mingw32-g++-posix || true)"
if [ -z "$cxx" ]; then
    echo "MinGW is missing. Install it once with:  sudo apt install g++-mingw-w64-x86-64"
    exit 1
fi

# version name from Git: "v13" on a tagged commit, "v13-2-gabc1234" after it, "-dirty" with uncommitted changes
version="$(git -C "$project" describe --tags --dirty 2>/dev/null || echo dev)"

# a tiny main() that only starts the UCI loop (main.cpp also pulls in the visuals)
work="$(mktemp -d /tmp/chessfish-win-XXXXXX)"
trap 'rm -rf "$work"' EXIT
printf '#include "uci/UCIEngine.h"\nint main() { return RunUCI(); }\n' > "$work/main.cpp"

# The NNUE net built into every program (the same file as NNUE_RELEASE_NET in CMakeLists.txt)
net="$project/nnue/release/v16.1nnue-768-2x128-1.nnue"
[ -f "$net" ] || { echo "NNUE net missing: $net"; exit 1; }

mkdir -p "$out"
for level in x86-64-v2 x86-64-v3; do
    exe="$out/ChessFish5-$version-windows-$level.exe"
    echo "Building $exe"
    "$cxx" -std=c++23 -O3 -march="$level" -DNDEBUG -DUCI -DNNUE_EMBED_FILE="\"$net\"" -I"$project" "$work/main.cpp" \
        -static -s -o "$exe"

    bin="$out/ChessFish5-$version-linux-$level"
    echo "Building $bin"
    g++ -std=c++23 -O3 -march="$level" -DNDEBUG -DUCI -DNNUE_EMBED_FILE="\"$net\"" -I"$project" "$work/main.cpp" \
        -static -pthread -s -o "$bin"
done
echo "Done. Test in PowerShell: .\\out\\release\\ChessFish5-$version-windows-x86-64-v2.exe   or in WSL: out/release/ChessFish5-$version-linux-x86-64-v2   then type: uci"
