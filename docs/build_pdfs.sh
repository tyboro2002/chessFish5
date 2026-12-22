#!/usr/bin/env bash
# Builds the PDF guides from the editable sources in docs/src.
#
#   bash docs/build_pdfs.sh              -> every guide: docs/src/*.html -> docs/pdf/*.pdf
#   bash docs/build_pdfs.sh EloTest      -> only docs/src/EloTest.html
#
# Needs a Chromium-based browser. It uses, in this order:
#   1. google-chrome / chromium installed in Linux or WSL, or $CHROME if you set it;
#   2. under WSL: Microsoft Edge (or Chrome) from Windows, so nothing has to be installed.
set -euo pipefail

docs="$(cd "$(dirname "$0")" && pwd)"
src="$docs/src"
outdir="$docs/pdf"   # output folder (git-ignored)
mkdir -p "$outdir"

# --- which guides -----------------------------------------------------------------------------
pages=()
if [ $# -gt 0 ]; then
    for n in "$@"; do
        n="$(basename "$n" .html)"
        [ -f "$src/$n.html" ] || { echo "Not found: $src/$n.html"; exit 1; }
        pages+=("$src/$n.html")
    done
else
    shopt -s nullglob
    pages=("$src"/*.html)
    [ ${#pages[@]} -gt 0 ] || { echo "No guides in $src"; exit 1; }
fi

# --- find a browser ---------------------------------------------------------------------------
browser="${CHROME:-}"
windows=0
if [ -z "$browser" ]; then
    for b in google-chrome google-chrome-stable chromium chromium-browser microsoft-edge; do
        if command -v "$b" >/dev/null 2>&1; then browser="$(command -v "$b")"; break; fi
    done
fi
if [ -z "$browser" ] && grep -qi microsoft /proc/version 2>/dev/null; then
    for b in "/mnt/c/Program Files (x86)/Microsoft/Edge/Application/msedge.exe" \
             "/mnt/c/Program Files/Microsoft/Edge/Application/msedge.exe" \
             "/mnt/c/Program Files/Google/Chrome/Application/chrome.exe"; do
        if [ -f "$b" ]; then browser="$b"; windows=1; break; fi
    done
fi
if [ -z "$browser" ]; then
    echo "No Chrome, Chromium or Edge found."
    echo "Install one (e.g. sudo apt install chromium) or set CHROME=/path/to/chrome."
    exit 1
fi
case "$browser" in *.exe) windows=1 ;; esac

# Paths as the browser sees them (a Windows browser needs Windows paths).
to_browser_path() { if [ "$windows" = 1 ]; then wslpath -w "$1"; else echo "$1"; fi; }
to_url() {
    if [ "$windows" = 1 ]; then
        local w; w="$(wslpath -w "$1")"
        case "$w" in
            \\\\*) w="${w#\\\\}"; echo "file://${w//\\//}" ;;   # \\wsl.localhost\... -> file://wsl.localhost/...
            *)     echo "file:///${w//\\//}" ;;                 # C:\...              -> file:///C:/...
        esac
    else
        echo "file://$1"
    fi
}

# A separate, temporary profile, so this doesn't touch (or wait for) your open browser windows.
if [ "$windows" = 1 ]; then
    wintemp="$(cmd.exe /c 'echo %TEMP%' 2>/dev/null | tr -d '\r')"
    profile="$wintemp\\chessfish-docs-$$"
    cleanup() { rm -rf "$(wslpath -u "$profile")" 2>/dev/null || true; }
else
    profile="$(mktemp -d)"
    cleanup() { rm -rf "$profile"; }
fi
trap cleanup EXIT

extra=()
[ "$windows" = 0 ] && [ "$(id -u)" = 0 ] && extra+=(--no-sandbox)   # Chrome refuses to run as root otherwise

# --- build ------------------------------------------------------------------------------------
failed=0
for page in "${pages[@]}"; do
    name="$(basename "$page" .html)"
    out="$outdir/$name.pdf"
    printf 'Building %s.pdf ... ' "$name"
    rm -f "$out"
    "$browser" --headless --disable-gpu --no-first-run --no-default-browser-check "${extra[@]}" \
        --user-data-dir="$profile" --no-pdf-header-footer --run-all-compositor-stages-before-draw \
        --virtual-time-budget=5000 --print-to-pdf="$(to_browser_path "$out")" "$(to_url "$page")" \
        >/dev/null 2>&1 || true
    if [ -s "$out" ]; then
        echo "done ($(( $(stat -c %s "$out") / 1024 )) KB)"
    else
        echo "FAILED"; failed=1
    fi
done
exit $failed
