#!/usr/bin/env bash
# Chrysalis Clipboard History Picker (Works on both Hyprland/Wayland & Openbox/X11 via cliphist)
set -euo pipefail

THEME="$HOME/.config/rofi/chrysalis-clipboard.rasi"

copy_to_clipboard() {
    if [ -n "${WAYLAND_DISPLAY:-}" ] && command -v wl-copy >/dev/null 2>&1; then
        wl-copy
    elif command -v xclip >/dev/null 2>&1; then
        xclip -selection clipboard -in
    elif command -v xsel >/dev/null 2>&1; then
        xsel --clipboard --input
    fi
}

if ! command -v cliphist >/dev/null 2>&1; then
    notify-send -a Chrysalis "Clipboard" "cliphist is not installed."
    exit 1
fi

ENTRIES="$(cliphist list || true)"
if [ -z "$ENTRIES" ]; then
    notify-send -a Chrysalis "Clipboard History" "History is empty."
    exit 0
fi

set +e
SELECTION="$(printf '%s\n' "$ENTRIES" | rofi -dmenu \
    -i \
    -p "CLIPBOARD" \
    -mesg "Enter: Copy   |   Alt+D: Delete Entry   |   Alt+X: Wipe All" \
    -kb-custom-1 "Alt+d" \
    -kb-custom-2 "Alt+x" \
    -theme "$THEME")"
RC=$?
set -e

case "$RC" in
    0)
        [ -n "$SELECTION" ] || exit 0
        printf '%s' "$SELECTION" | cliphist decode | copy_to_clipboard
        notify-send -a Chrysalis -t 1500 "Clipboard" "Copied selection to clipboard."
        ;;
    10)
        # Alt+D -> delete single entry
        [ -n "$SELECTION" ] || exit 0
        printf '%s' "$SELECTION" | cliphist delete
        notify-send -a Chrysalis -t 1500 "Clipboard" "Deleted entry from history."
        ;;
    11)
        # Alt+X -> wipe all history
        cliphist wipe
        notify-send -a Chrysalis -t 1500 "Clipboard" "Wiped clipboard history."
        ;;
    *)
        exit 0
        ;;
esac
