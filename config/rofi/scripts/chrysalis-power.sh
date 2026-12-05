#!/usr/bin/env bash
# Chrysalis Session & Power Menu
set -uo pipefail

if pgrep -x rofi >/dev/null 2>&1; then
    pkill -x rofi
    exit 0
fi

ROFI_THEME="$HOME/.config/rofi/chrysalis-power.rasi"
OPTIONS="󰌾  Lock\n󰤄  Sleep\n󰍃  Logout\n󰜉  Reboot\n⏻  Power"
SELECTED="$(printf '%b' "$OPTIONS" | rofi -dmenu -i -theme "$ROFI_THEME")" || exit 0

case "$SELECTED" in
    *Lock*)
        ~/.config/hypr/scripts/chrysalis-lock.sh
        ;;
    *Sleep*)
        systemctl suspend
        ;;
    *Logout*)
        if [ "${XDG_CURRENT_DESKTOP:-}" = "river" ] || pgrep -x river >/dev/null 2>&1; then
            riverctl exit
        elif pgrep -x Hyprland >/dev/null 2>&1; then
            hyprctl dispatch exit
        elif pgrep -x niri >/dev/null 2>&1; then
            niri msg action quit
        elif pgrep -x openbox >/dev/null 2>&1; then
            openbox --exit
        fi
        ;;
    *Reboot*)
        systemctl reboot
        ;;
    *Power*)
        systemctl poweroff
        ;;
esac
