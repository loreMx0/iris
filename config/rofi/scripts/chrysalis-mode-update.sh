#!/usr/bin/env bash
# Chrysalis Rofi Mode: System Update
set -uo pipefail

TERMINAL="${TERMINAL:-kitty}"

if [ -z "${1:-}" ]; then
    printf '󰚰  Full System Update (pacman + AUR)\0icon\x1fsystem-software-update\n'
    printf '󰣇  Official Repos Only (pacman -Syu)\0icon\x1fsystem-software-update\n'
    printf '󰏗  AUR Packages Only (yay -Sua)\0icon\x1fsystem-software-update\n'
    printf '󰃢  Clean Package Cache & Orphans\0icon\x1fuser-trash\n'
    exit 0
fi

case "$1" in
    *"Full System Update"*)
        UPDATER="$HOME/.local/bin/system-update.sh"
        if [ -x "$UPDATER" ]; then
            setsid -f "$TERMINAL" --title "System Update" bash -c '
                "$1"
                echo
                read -rp "Press Enter to close..."
            ' _ "$UPDATER" >/dev/null 2>&1 </dev/null
        else
            setsid -f "$TERMINAL" --title "System Update" bash -c '
                sudo pacman -Syu
                command -v yay >/dev/null 2>&1 && yay -Sua
                echo
                read -rp "Press Enter to close..."
            ' >/dev/null 2>&1 </dev/null
        fi
        ;;
    *"Official Repos Only"*)
        setsid -f "$TERMINAL" --title "Pacman Update" bash -c '
            sudo pacman -Syu
            echo
            read -rp "Press Enter to close..."
        ' >/dev/null 2>&1 </dev/null
        ;;
    *"AUR Packages Only"*)
        setsid -f "$TERMINAL" --title "AUR Update (yay)" bash -c '
            yay -Sua
            echo
            read -rp "Press Enter to close..."
        ' >/dev/null 2>&1 </dev/null
        ;;
    *"Clean Package Cache"*)
        setsid -f "$TERMINAL" --title "Package Cache & Orphans" bash -c '
            if command -v yay >/dev/null 2>&1; then
                yay -Sc
            else
                sudo pacman -Sc
            fi
            echo
            echo "=== Orphaned Packages ==="
            pacman -Qdtq || echo "No orphans found."
            echo
            read -rp "Press Enter to close..."
        ' >/dev/null 2>&1 </dev/null
        ;;
esac
