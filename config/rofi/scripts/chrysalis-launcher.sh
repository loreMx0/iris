#!/usr/bin/env bash
# Chrysalis Rofi Toggle Launcher (supports drun, run, window, Install, Uninstall, Update)
set -uo pipefail

MODE="${1:-drun}"
if pgrep -x rofi >/dev/null 2>&1; then
    pkill -x rofi
    exit 0
fi

exec rofi -show "$MODE" -config "$HOME/.config/rofi/config.rasi" -theme "$HOME/.config/rofi/chrysalis.rasi"
