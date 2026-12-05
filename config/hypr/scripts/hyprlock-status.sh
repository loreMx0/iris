#!/usr/bin/env bash
# Lightweight single-fork status helper for Chrysalis Hyprlock
set -uo pipefail

case "${1:-}" in
    media)
        if command -v playerctl >/dev/null 2>&1; then
            META="$(playerctl metadata --format '{{status}}|{{title}}|{{artist}}' 2>/dev/null || true)"
            IFS='|' read -r STATUS TITLE ARTIST <<< "$META"
            if [ "$STATUS" = "Playing" ] || [ "$STATUS" = "Paused" ]; then
                TITLE="${TITLE:0:36}"
                ARTIST="${ARTIST:0:24}"
                ICON="󰎈"
                [ "$STATUS" = "Paused" ] && ICON=""
                if [ -n "$ARTIST" ]; then
                    printf '%s  %s — %s\n' "$ICON" "$TITLE" "$ARTIST"
                elif [ -n "$TITLE" ]; then
                    printf '%s  %s\n' "$ICON" "$TITLE"
                fi
            fi
        fi
        ;;
    battery)
        CAP=""
        STAT=""
        for bat in /sys/class/power_supply/BAT*; do
            [ -r "$bat/capacity" ] || continue
            read -r CAP < "$bat/capacity" 2>/dev/null || true
            read -r STAT < "$bat/status" 2>/dev/null || true
            break
        done
        if [ -n "$CAP" ]; then
            ICON="󰁹"
            [ "$STAT" = "Charging" ] && ICON="󰂄"
            printf '%s  %s%% · %s\n' "$ICON" "$CAP" "$STAT"
        fi
        ;;
esac
