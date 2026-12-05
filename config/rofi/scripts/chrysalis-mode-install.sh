#!/usr/bin/env bash
# Chrysalis Rofi Mode: Install (pacman + AUR via yay)
set -uo pipefail

TERMINAL="${TERMINAL:-kitty}"

if [ -z "${1:-}" ]; then
    printf '󰣇  Search AUR (yay)\0icon\x1fsystem-software-install\n'
    pacman -Slq 2>/dev/null | sort -u
    exit 0
fi

SELECTED="$1"
if [[ "$SELECTED" == *"Search AUR"* ]]; then
    setsid -f "$TERMINAL" --title "AUR Install (yay)" bash -c '
        read -rp "AUR package or search term: " q
        [ -n "$q" ] && yay -S --needed "$q"
        echo
        read -rp "Press Enter to close..."
    ' >/dev/null 2>&1 </dev/null
else
    setsid -f "$TERMINAL" --title "Pacman Install: $SELECTED" bash -c '
        sudo pacman -S --needed "$1"
        echo
        read -rp "Press Enter to close..."
    ' _ "$SELECTED" >/dev/null 2>&1 </dev/null
fi
