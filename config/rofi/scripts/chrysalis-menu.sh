#!/usr/bin/env bash
# Chrysalis Quick Menu (Super + Alt + Space)
# Entries: Apps, Install (pacman + yay), Uninstall (all packages), Wallpaper (iris-wallfan), Update (~/Downloads/system-update.sh)
set -uo pipefail

THEME="$HOME/.config/rofi/chrysalis.rasi"
TERMINAL="${TERMINAL:-kitty}"
UPDATE_SCRIPT="$HOME/Downloads/system-update.sh"

# Toggle if Rofi is already open
if pgrep -x rofi >/dev/null 2>&1; then
    pkill -x rofi
    exit 0
fi

run_rofi_menu() {
    local prompt="$1"
    shift
    rofi -dmenu -i \
        -matching normal \
        -sort -sorting-method normal \
        -theme "$THEME" -no-show-icons \
        -theme-str "entry { placeholder: \"$prompt\"; } element { children: [ element-text ]; padding: 9px 14px; }" \
        "$@"
}

COMPACT_THEME='window { width: 520px; height: 280px; } left-panel { width: 170px; padding: 45px 14px; } listview { lines: 5; }'

CHOICE="$(
    {
        printf '󰀻   Apps\n'
        printf '󰏗   Install\n'
        printf '󰆴   Uninstall\n'
        printf '󰸉   Wallpaper\n'
        printf '󰚰   Update\n'
    } | run_rofi_menu "Menu..." -theme-str "$COMPACT_THEME"
)" || exit 0

[ -n "$CHOICE" ] || exit 0

case "$CHOICE" in
    *"Apps"*)
        exec "$HOME/.config/rofi/scripts/chrysalis-launcher.sh" drun
        ;;

    *"Install"*)
        # Show all official repo packages with exact substring search; typing any custom query searches AUR + repos via yay
        PKG="$(
            pacman -Slq 2>/dev/null | sort -u \
                | run_rofi_menu "Install (pacman + AUR)..."
        )" || exit 0
        [ -n "$PKG" ] || exit 0

        # If exact repo package exists, install directly; otherwise search AUR + official repos via yay -Ss
        if pacman -Si "$PKG" >/dev/null 2>&1; then
            TARGET="$PKG"
        else
            # Live search both official repos and AUR via yay
            RESULTS="$(yay -Ss --topdown "$PKG" 2>/dev/null | awk '
                /^[^ ]/ {
                    split($1, a, "/")
                    repo = a[1]
                    name = a[2]
                    ver = $2
                    getline desc
                    gsub(/^[ \t]+/, "", desc)
                    printf "%s  [%s %s]  %s\n", name, repo, ver, desc
                }
            ')"
            if [ -z "$RESULTS" ]; then
                notify-send -a "Chrysalis" "No Packages Found" "No pacman or AUR matches for: $PKG" 2>/dev/null || true
                exit 0
            fi
            PICKED="$(printf '%s\n' "$RESULTS" | run_rofi_menu "Select package to install...")" || exit 0
            [ -n "$PICKED" ] || exit 0
            TARGET="${PICKED%% *}"
        fi

        [ -n "$TARGET" ] || exit 0
        setsid -f "$TERMINAL" --title "Install: $TARGET" bash -c '
            echo "==> Installing $1..."
            yay -S --needed "$1"
            echo
            read -rp "Press Enter to close..."
        ' _ "$TARGET" >/dev/null 2>&1 </dev/null
        ;;

    *"Uninstall"*)
        # List all installed packages (official + AUR) with exact substring search
        PKG="$(
            pacman -Qq 2>/dev/null | sort -u \
                | run_rofi_menu "Uninstall app or package..."
        )" || exit 0
        [ -n "$PKG" ] || exit 0

        if ! pacman -Qi "$PKG" >/dev/null 2>&1; then
            notify-send -a "Chrysalis" "Package Not Installed" "$PKG is not installed." 2>/dev/null || true
            exit 0
        fi

        setsid -f "$TERMINAL" --title "Uninstall: $PKG" bash -c '
            echo "==> Uninstalling $1..."
            yay -Rns "$1"
            echo
            read -rp "Press Enter to close..."
        ' _ "$PKG" >/dev/null 2>&1 </dev/null
        ;;

    *"Wallpaper"*)
        exec "$HOME/.config/rofi/scripts/chrysalis-wallpaper.sh"
        ;;

    *"Update"*)
        if [ ! -f "$UPDATE_SCRIPT" ]; then
            notify-send -a "Chrysalis" "Update Script Missing" "Not found: $UPDATE_SCRIPT" 2>/dev/null || true
            exit 1
        fi
        setsid -f "$TERMINAL" --title "System Update" bash -c '
            bash "$1"
            echo
            read -rp "Press Enter to close..."
        ' _ "$UPDATE_SCRIPT" >/dev/null 2>&1 </dev/null
        ;;
esac
