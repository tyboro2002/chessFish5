#!/usr/bin/env bash
# Usage: ./run_bot.sh /path/to/ChessFish5UCI 4
ENGINE_BIN=${1:-/opt/engine/ChessFish5UCI}
DEPTH=${2:-4}
export LICHESS_TOKEN="${LICHESS_TOKEN:-}"
if [ -z "$LICHESS_TOKEN" ]; then
  echo "Set LICHESS_TOKEN environment variable before running."
  exit 1
fi
python ../uci/lichess_bot.py --engine "$ENGINE_BIN" --depth "$DEPTH" --persistent
