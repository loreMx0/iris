#!/usr/bin/env bash
# Chrysalis Rofi Mode: Uninstall (explicitly installed packages via pacman -Rns)
set -uo pipefail

TERMINAL="${TERMINAL:-kitty}"

if [ -z "${1:-}" ]; then
    pacman -Qeq 2>/dev/null | sort -u
    exit 0
fi

SELECTED="$1"
setsid -f "$TERMINAL" --title "Uninstall: $SELECTED" bash -c '
    sudo pacman -Rns "$1"
    echo
    read -rp "Press Enter to close..."
' _ "$SELECTED" >/dev/null 2>&1 </dev/null
