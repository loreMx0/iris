#!/usr/bin/env bash
# Chrysalis Lock Guard — Launches hyprlock if installed, else notifies cleanly
set -uo pipefail

if command -v hyprlock >/dev/null 2>&1; then
    exec hyprlock
else
    notify-send -a "Chrysalis" \
        -i "$HOME/.config/rofi/butterfly.png" \
        "Hyprlock Not Installed" \
        "Install with: sudo pacman -S hyprlock" 2>/dev/null || true
    exit 1
fi
