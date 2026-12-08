#!/usr/bin/env bash
set -uo pipefail

ROFI_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/rofi"
[ -d "$ROFI_DIR" ] || ROFI_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

CACHE_DIR="${XDG_CACHE_HOME:-$HOME/.cache}"
THEME_STATE="$CACHE_DIR/pond_rofi_theme"
LAYOUT_STATE="$CACHE_DIR/pond_rofi_layout"
WALLPAPER_STATE="$CACHE_DIR/current_wallpaper"
WALLPAPER_DIR="$HOME/Pictures/wallpapers"
CLIP_CACHE="/tmp/pond-clip-cache"
TERMINAL="${TERMINAL:-kitty}"
SYNC_HELPER="$ROFI_DIR/scripts/sync-theme.py"

mkdir -p "$CACHE_DIR" "$CLIP_CACHE"

# Toggle close if Rofi is already open and --toggle is passed
if [ "${1:-}" = "--toggle" ]; then
    shift
    if pgrep -x rofi >/dev/null 2>&1; then
        pkill -x rofi
        exit 0
    fi
fi

# Resolve active Pond theme palette colors for dynamic Pango markup
active_theme_id() {
    if [ -f "$THEME_STATE" ]; then
        cat "$THEME_STATE"
    else
        printf 'pond-midnight'
    fi
}

active_layout_id() {
    local layout="pond-apps"
    if [ -f "$LAYOUT_STATE" ]; then
        layout=$(cat "$LAYOUT_STATE")
    fi
    if [ -f "$ROFI_DIR/${layout}.rasi" ]; then
        printf '%s' "$layout"
    else
        printf 'pond-apps'
    fi
}

layout_display_name() {
    case "$1" in
        pond-apps)      printf 'Grid (3x2)' ;;
        pond-compact)   printf 'Compact List' ;;
        pond-sidebar)   printf 'Left Sidebar' ;;
        pond-spotlight) printf 'Spotlight' ;;
        pond-dock)      printf 'Bottom Dock' ;;
        *)              printf 'Grid (3x2)' ;;
    esac
}

load_palette() {
    C_ACCENT="#cef058"
    C_ACCENT_FG="#0c0d10"
    C_SECOND="#9ba7b5"
    C_FG="#f4f6f8"
    C_MUTED="#8b949e"
    C_DIM="#5c636e"
    C_DANGER="#f38ba8"
    C_WARN="#ff9f67"
    C_MODE="dark"

    if [ -x "$SYNC_HELPER" ] || command -v python3 >/dev/null 2>&1; then
        local env_out
        if env_out=$(python3 "$SYNC_HELPER" --rofi-dir "$ROFI_DIR" --shell 2>/dev/null); then
            eval "$env_out"
        fi
    fi
}

pango_escape() {
    local s="$1"
    s="${s//&/\&amp;}"
    s="${s//</\&lt;}"
    s="${s//>/\&gt;}"
    printf '%s' "$s"
}

notify_user() {
    local title="$1"
    local body="${2:-}"
    if command -v notify-send >/dev/null 2>&1; then
        notify-send -a "Launcher" "$title" "$body" >/dev/null 2>&1 || true
    fi
}

run_rofi_dmenu() {
    rofi -config "$ROFI_DIR/config.rasi" -dmenu -i "$@"
}

confirm_dialog() {
    local prompt="$1"
    local yes_label="${2:-Yes, proceed}"
    local no_label="${3:-Cancel}"
    local idx
    idx=$(printf '<span foreground="%s">󰄬</span>\t%s\n<span foreground="%s">󰅖</span>\t%s\n' \
        "$C_ACCENT" "$(pango_escape "$yes_label")" \
        "$C_MUTED" "$(pango_escape "$no_label")" |
        run_rofi_dmenu -markup-rows -no-custom -format i -p "$prompt" -theme "$ROFI_DIR/pond-list.rasi") || return 1
    [ "$idx" = "0" ]
}

# 1. APPS
section_apps() {
    local layout
    layout="$(active_layout_id)"
    rofi -config "$ROFI_DIR/config.rasi" -show drun -theme "$ROFI_DIR/${layout}.rasi"
}

# 2A. APPS LAYOUT SWITCHER
section_layout() {
    local current
    current="$(active_layout_id)"

    local -a ids=("pond-apps" "pond-compact" "pond-sidebar" "pond-spotlight" "pond-dock")
    local -a names=("Grid (3x2)" "Compact List" "Left Sidebar" "Spotlight" "Bottom Dock")
    local -a descs=("Balanced 3-column icon cards" "Single-column dense vertical list" "Full-height left glass drawer" "Centered wide search bar" "Bottom floating dock strip")

    local rows="" row="" active_idx="" i
    for i in "${!ids[@]}"; do
        if [ "${ids[$i]}" = "$current" ]; then
            active_idx="$i"
            printf -v row '<span foreground="%s">󰕮</span>\t<b>%s</b>\t<span foreground="%s" size="small">%s · Active</span>\n' \
                "$C_ACCENT" "${names[$i]}" "$C_ACCENT" "${descs[$i]}"
        else
            printf -v row '<span foreground="%s">󰕮</span>\t<b>%s</b>\t<span foreground="%s" size="small">%s</span>\n' \
                "$C_MUTED" "${names[$i]}" "$C_MUTED" "${descs[$i]}"
        fi
        rows+="$row"
    done

    printf -v row '<span foreground="%s">󰁍</span>\tBack\n' "$C_MUTED"
    rows+="$row"

    local -a extra_args=()
    [ -n "$active_idx" ] && extra_args+=(-a "$active_idx")

    local idx
    idx=$(printf '%s' "$rows" | run_rofi_dmenu -markup-rows -no-custom -format i \
        -p "Apps Layout" "${extra_args[@]}" -theme "$ROFI_DIR/pond-list.rasi") || return 1

    if [ "$idx" -eq "${#ids[@]}" ]; then
        return 1
    fi

    local chosen_id="${ids[$idx]}"
    local chosen_name="${names[$idx]}"
    printf '%s' "$chosen_id" > "$LAYOUT_STATE"

    # Keep @theme in config.rasi aligned with chosen layout
    if [ -f "$ROFI_DIR/config.rasi" ]; then
        sed -i -E "s|^@theme \".*\"|@theme \"${chosen_id}.rasi\"|" "$ROFI_DIR/config.rasi" 2>/dev/null || true
    fi

    notify_user "Launcher Layout" "Applied $chosen_name"
    return 0
}

# 2B. THEME (Dynamic Color Theme + Layout Picker + Live Waybar Sync)
section_theme() {
    local from_hub="${1:-0}"

    while true; do
        load_palette
        local current current_layout layout_label
        current="$(active_theme_id)"
        current_layout="$(active_layout_id)"
        layout_label="$(layout_display_name "$current_layout")"

        local -a ids=() names=() vibes=() modes=() swatches=()
        local tid tname tvibe tmode taccent
        while IFS=$'\t' read -r tid tname tvibe tmode taccent; do
            [ -z "$tid" ] && continue
            ids+=("$tid")
            names+=("$tname")
            vibes+=("$tvibe")
            modes+=("$tmode")
            swatches+=("$taccent")
        done < <(python3 "$SYNC_HELPER" --rofi-dir "$ROFI_DIR" --list-themes 2>/dev/null)

        if [ "${#ids[@]}" -eq 0 ]; then
            rofi -config "$ROFI_DIR/config.rasi" -e "No theme files found in $ROFI_DIR/themes" -theme "$ROFI_DIR/pond-list.rasi"
            return 1
        fi

        local rows="" row="" active_idx="" i mode_tag
        for i in "${!ids[@]}"; do
            mode_tag=""
            [ "${modes[$i]}" = "light" ] && mode_tag=" · Light"
            if [ "${ids[$i]}" = "$current" ]; then
                active_idx="$i"
                printf -v row '<span foreground="%s">●</span>\t<b>%s</b>\t<span foreground="%s" size="small">%s%s</span>\t<span foreground="%s" size="small">Active</span>\n' \
                    "${swatches[$i]}" "$(pango_escape "${names[$i]}")" "$C_MUTED" "$(pango_escape "${vibes[$i]}")" "$mode_tag" "$C_ACCENT"
            else
                printf -v row '<span foreground="%s">●</span>\t<b>%s</b>\t<span foreground="%s" size="small">%s%s</span>\n' \
                    "${swatches[$i]}" "$(pango_escape "${names[$i]}")" "$C_MUTED" "$(pango_escape "${vibes[$i]}")" "$mode_tag"
            fi
            rows+="$row"
        done

        local layout_idx="${#ids[@]}"
        printf -v row '<span foreground="%s">󰕮</span>\t<b>Apps Layout</b>\t<span foreground="%s" size="small">%s</span>\n' \
            "$C_SECOND" "$C_MUTED" "$(pango_escape "$layout_label")"
        rows+="$row"

        local back_idx=$((layout_idx + 1))
        if [ "$from_hub" = "1" ]; then
            printf -v row '<span foreground="%s">󰁍</span>\tBack\n' "$C_MUTED"
            rows+="$row"
        fi

        local -a extra_args=()
        [ -n "$active_idx" ] && extra_args+=(-a "$active_idx")

        local idx
        idx=$(printf '%s' "$rows" | run_rofi_dmenu -markup-rows -no-custom -format i \
            -p "Theme (${#ids[@]})" \
            "${extra_args[@]}" -theme "$ROFI_DIR/pond-list.rasi") || return 1

        if [ "$idx" -eq "$layout_idx" ]; then
            section_layout || true
            continue
        fi

        if [ "$from_hub" = "1" ] && [ "$idx" -eq "$back_idx" ]; then
            return 1
        fi

        local chosen_id="${ids[$idx]}"
        local chosen_name="${names[$idx]}"
        local src="$ROFI_DIR/themes/${chosen_id}.rasinc"
        if [ -f "$src" ]; then
            cp "$src" "$ROFI_DIR/colors.rasinc"
            printf '%s' "$chosen_id" > "$THEME_STATE"
            python3 "$SYNC_HELPER" --rofi-dir "$ROFI_DIR" --sync-waybar >/dev/null 2>&1 || true
            load_palette
            notify_user "Theme Applied" "$chosen_name (Rofi & Waybar)"
        fi

        if [ "$from_hub" != "1" ]; then
            return 0
        fi
    done
}

# 3. INSTALL (Official pacman + AUR yay)
section_install() {
    local mode="pacman"

    while true; do
        if [ "$mode" = "pacman" ]; then
            local -a pkgs=()
            mapfile -t pkgs < <(pacman -Slq | sort -u)

            local selected
            selected=$({
                printf '<span foreground="%s">󰣇</span>\t<b>Switch to AUR (yay)</b>\n' \
                    "$C_SECOND"
                printf '%s\n' "${pkgs[@]}"
            } | run_rofi_dmenu -markup-rows -matching fuzzy -no-custom -p "Install (pacman)" \
                -theme "$ROFI_DIR/pond-list.rasi") || return 1

            if [[ "$selected" == *"Switch to AUR (yay)"* ]]; then
                mode="aur"
                continue
            fi

            [ -z "$selected" ] && return 1
            "$TERMINAL" --title "Pacman Install: $selected" bash -c '
                sudo pacman -S --needed "$1"
                echo
                read -rp "Press Enter to close..."
            ' _ "$selected"
            return 0
        else
            if ! command -v yay >/dev/null 2>&1; then
                rofi -config "$ROFI_DIR/config.rasi" -e "yay is not installed." -theme "$ROFI_DIR/pond-list.rasi"
                mode="pacman"
                continue
            fi

            local -a aur_pkgs=()
            mapfile -t aur_pkgs < <(yay -Slq aur 2>/dev/null | sort -u || true)

            if [ "${#aur_pkgs[@]}" -eq 0 ]; then
                local query
                query=$(printf '' | run_rofi_dmenu -p "Search AUR" \
                    -mesg "Enter package name or keyword to query yay" \
                    -theme "$ROFI_DIR/pond-list.rasi") || { mode="pacman"; continue; }
                [ -z "$query" ] && { mode="pacman"; continue; }
                mapfile -t aur_pkgs < <(yay -Ssq "$query" 2>/dev/null | sort -u || true)
                if [ "${#aur_pkgs[@]}" -eq 0 ]; then
                    notify_user "AUR Search" "No packages found for '$query'"
                    mode="pacman"
                    continue
                fi
            fi

            local selected
            selected=$({
                printf '<span foreground="%s">󰏖</span>\t<b>Official Repos (pacman)</b>\n' \
                    "$C_ACCENT"
                printf '%s\n' "${aur_pkgs[@]}"
            } | run_rofi_dmenu -markup-rows -matching fuzzy -no-custom -p "Install (AUR)" \
                -theme "$ROFI_DIR/pond-list.rasi") || { mode="pacman"; continue; }

            if [[ "$selected" == *"Official Repos (pacman)"* ]]; then
                mode="pacman"
                continue
            fi

            [ -z "$selected" ] && return 1
            "$TERMINAL" --title "AUR Install: $selected" bash -c '
                yay -S --needed "$1"
                echo
                read -rp "Press Enter to close..."
            ' _ "$selected"
            return 0
        fi
    done
}

# 4. UNINSTALL
section_uninstall() {
    local selected
    selected=$(pacman -Qq | sort -u |
        run_rofi_dmenu -matching fuzzy -no-custom \
            -p "Uninstall" \
            -theme "$ROFI_DIR/pond-list.rasi") || return 1

    [ -z "$selected" ] && return 1

    if ! confirm_dialog "Remove $selected?" "Remove $selected" "Keep package"; then
        return 1
    fi

    "$TERMINAL" --title "Pacman Uninstall: $selected" bash -c '
        sudo pacman -Rns "$1"
        echo
        read -rp "Press Enter to close..."
    ' _ "$selected"
}

# 5. WALLPAPER
section_wallpaper() {
    if [ ! -d "$WALLPAPER_DIR" ]; then
        rofi -config "$ROFI_DIR/config.rasi" -e "Wallpaper folder not found: $WALLPAPER_DIR" -theme "$ROFI_DIR/pond-list.rasi"
        return 1
    fi

    local current_wall=""
    [ -f "$WALLPAPER_STATE" ] && current_wall=$(cat "$WALLPAPER_STATE")

    local -a paths=()
    mapfile -t paths < <(find "$WALLPAPER_DIR" -maxdepth 2 -type f \
        \( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' -o -iname '*.webp' \) | sort)

    if [ "${#paths[@]}" -eq 0 ]; then
        rofi -config "$ROFI_DIR/config.rasi" -e "No images found in $WALLPAPER_DIR" -theme "$ROFI_DIR/pond-list.rasi"
        return 1
    fi

    local active_idx="" i
    local -a extra_args=()
    for i in "${!paths[@]}"; do
        if [ "${paths[$i]}" = "$current_wall" ]; then
            active_idx="$i"
            break
        fi
    done
    [ -n "$active_idx" ] && extra_args+=(-a "$active_idx")

    local idx
    idx=$({
        for p in "${paths[@]}"; do
            printf '%s\0icon\x1f%s\n' "$(basename "$p")" "$p"
        done
    } | run_rofi_dmenu -show-icons -no-custom -format i -p "Wallpaper" \
        "${extra_args[@]}" -theme "$ROFI_DIR/pond-wallpaper.rasi") || return 1

    local chosen="${paths[$idx]}"
    rm -f "$CACHE_DIR/iris-live-wallpaper-state" "$CACHE_DIR/iris-current-live-wallpaper"
    printf '%s\n' "$chosen" > "$WALLPAPER_STATE"

    if [ -n "${WAYLAND_DISPLAY:-}" ] && command -v awww >/dev/null 2>&1 && command -v awww-daemon >/dev/null 2>&1; then
        if ! awww query >/dev/null 2>&1; then
            pgrep -u "$UID" -x awww-daemon >/dev/null 2>&1 || setsid -f awww-daemon >/dev/null 2>&1
            local wait_i
            for wait_i in $(seq 1 30); do
                awww query >/dev/null 2>&1 && break
                sleep 0.1
            done
        fi
        awww img "$chosen" --transition-type fade --transition-duration 0.6 >/dev/null 2>&1 || true
    elif command -v swaybg >/dev/null 2>&1; then
        pkill -x swaybg >/dev/null 2>&1 || true
        sleep 0.15
        setsid swaybg -i "$chosen" -m fill >/tmp/swaybg.log 2>&1 &
        disown || true
    fi

    notify_user "Wallpaper Updated" "$(basename "$chosen")"
}

# 6. WIFI
wifi_signal_icon() {
    local sig="${1:-0}"
    if [ "$sig" -ge 75 ]; then
        printf '󰤨'
    elif [ "$sig" -ge 50 ]; then
        printf '󰤥'
    elif [ "$sig" -ge 25 ]; then
        printf '󰤢'
    else
        printf '󰤟'
    fi
}

section_wifi() {
    local from_hub="${1:-0}"

    if ! command -v nmcli >/dev/null 2>&1; then
        rofi -config "$ROFI_DIR/config.rasi" -e "NetworkManager (nmcli) is not available." -theme "$ROFI_DIR/pond-list.rasi"
        return 1
    fi

    while true; do
        local radio
        radio=$(nmcli radio wifi 2>/dev/null || printf 'disabled')

        local status_prompt
        local -a row_kind=() row_ssid=() row_sec=()
        local rows="" row="" active_idx="" idx_counter=0

        if [ "$radio" = "enabled" ]; then
            status_prompt="Wi-Fi · ON"
            printf -v row '<span foreground="%s">󰖩</span>\tTurn Wi-Fi Off\n' \
                "$C_ACCENT"
            rows+="$row"
            row_kind+=("toggle")
            row_ssid+=("off")
            row_sec+=("")
            idx_counter=$((idx_counter + 1))

            printf -v row '<span foreground="%s">󰑓</span>\tRescan Networks\n' \
                "$C_MUTED"
            rows+="$row"
            row_kind+=("rescan")
            row_ssid+=("")
            row_sec+=("")
            idx_counter=$((idx_counter + 1))

            declare -A seen_ssid=()
            while IFS= read -r line; do
                [ -z "$line" ] && continue
                local in_use signal security ssid
                IFS=$'\t' read -r in_use signal security ssid <<< "$line"
                [ -z "$ssid" ] && continue
                [ -n "${seen_ssid[$ssid]+x}" ] && continue
                seen_ssid["$ssid"]=1

                local sig_icon right_badge icon_color
                sig_icon=$(wifi_signal_icon "$signal")
                if [ "$in_use" = "*" ]; then
                    active_idx="$idx_counter"
                    icon_color="$C_ACCENT"
                    right_badge="<span foreground=\"$C_ACCENT\">Disconnect</span>"
                    row_kind+=("disconnect")
                else
                    icon_color="$C_MUTED"
                    if [ -n "$security" ] && [ "$security" != "--" ]; then
                        right_badge="<span foreground=\"$C_MUTED\">󰌾</span>"
                    else
                        right_badge="<span foreground=\"$C_MUTED\" size=\"small\">Open</span>"
                    fi
                    row_kind+=("connect")
                fi

                printf -v row '<span foreground="%s">%s</span>\t%s\t%s\n' \
                    "$icon_color" "$sig_icon" "$(pango_escape "$ssid")" "$right_badge"
                rows+="$row"
                row_ssid+=("$ssid")
                row_sec+=("$security")
                idx_counter=$((idx_counter + 1))
            done < <(nmcli -t -f IN-USE,SIGNAL,SECURITY,SSID device wifi list 2>/dev/null | \
                python3 -c '
import sys, re
rows = []
for raw in sys.stdin:
    raw = raw.rstrip("\n")
    parts = re.split(r"(?<!\\):", raw, maxsplit=3)
    if len(parts) == 4:
        parts = [p.replace(r"\:", ":") for p in parts]
        rows.append(parts)
rows.sort(key=lambda r: (0 if r[0] == "*" else 1, -int(r[1] or 0)))
for r in rows:
    print("\t".join(r))
')
            unset seen_ssid
        else
            status_prompt="Wi-Fi · OFF"
            printf -v row '<span foreground="%s">󰖪</span>\tTurn Wi-Fi On\n' \
                "$C_ACCENT"
            rows+="$row"
            row_kind+=("toggle")
            row_ssid+=("on")
            row_sec+=("")
            idx_counter=$((idx_counter + 1))
        fi

        if [ "$from_hub" = "1" ]; then
            printf -v row '<span foreground="%s">󰁍</span>\tBack\n' \
                "$C_MUTED"
            rows+="$row"
            row_kind+=("back")
            row_ssid+=("")
            row_sec+=("")
        fi

        local -a extra_args=()
        [ -n "$active_idx" ] && extra_args+=(-a "$active_idx")

        local sel
        sel=$(printf '%s' "$rows" | run_rofi_dmenu -markup-rows -no-custom -format i \
            -p "$status_prompt" "${extra_args[@]}" -theme "$ROFI_DIR/pond-wifi.rasi") || return 1

        local kind="${row_kind[$sel]}"
        local ssid="${row_ssid[$sel]}"
        local sec="${row_sec[$sel]}"

        case "$kind" in
            back)
                return 1
                ;;
            toggle)
                nmcli radio wifi "$ssid" >/dev/null 2>&1 || true
                sleep 0.6
                ;;
            rescan)
                notify_user "Wi-Fi" "Scanning for networks..."
                nmcli device wifi rescan >/dev/null 2>&1 || true
                sleep 1.0
                ;;
            disconnect)
                if nmcli connection down id "$ssid" >/dev/null 2>&1; then
                    notify_user "Wi-Fi Disconnected" "$ssid"
                else
                    local dev
                    dev=$(nmcli -t -f DEVICE,TYPE device | awk -F: '$2=="wifi"{print $1; exit}')
                    [ -n "$dev" ] && nmcli device disconnect "$dev" >/dev/null 2>&1 || true
                    notify_user "Wi-Fi Disconnected" "$ssid"
                fi
                ;;
            connect)
                if nmcli device wifi connect "$ssid" >/dev/null 2>&1; then
                    notify_user "Wi-Fi Connected" "$ssid"
                    return 0
                fi

                if [ -n "$sec" ] && [ "$sec" != "--" ]; then
                    local pass
                    pass=$(printf '' | run_rofi_dmenu -password -p "Password" \
                        -mesg "Enter passphrase for $(pango_escape "$ssid")" \
                        -theme "$ROFI_DIR/pond-list.rasi") || continue
                    [ -z "$pass" ] && continue
                    nmcli connection delete id "$ssid" >/dev/null 2>&1 || true
                    if nmcli device wifi connect "$ssid" password "$pass" >/dev/null 2>&1; then
                        notify_user "Wi-Fi Connected" "$ssid"
                        return 0
                    else
                        notify_user "Wi-Fi Failed" "Could not connect to $ssid"
                    fi
                else
                    notify_user "Wi-Fi Failed" "Could not connect to $ssid"
                fi
                ;;
        esac
    done
}

# 7. INFO (System Information — Pond Information panel style)
section_info() {
    local from_hub="${1:-0}"

    local os_name host_name board_name kernel_ver wm_name cpu_name gpu_name mem_info disk_info pkg_count aur_count uptime_str bat_info=""

    os_name=$(awk -F= '/^PRETTY_NAME=/{gsub(/"/,"",$2); print $2; exit}' /etc/os-release 2>/dev/null || printf 'Arch Linux')
    host_name=$(uname -n 2>/dev/null || cat /etc/hostname 2>/dev/null || printf 'arch')

    local b_vendor="" b_name=""
    [ -r /sys/devices/virtual/dmi/id/sys_vendor ] && b_vendor=$(tr -d '\0\n' </sys/devices/virtual/dmi/id/sys_vendor)
    [ -r /sys/devices/virtual/dmi/id/board_name ] && b_name=$(tr -d '\0\n' </sys/devices/virtual/dmi/id/board_name)
    [ -z "$b_name" ] && [ -r /sys/devices/virtual/dmi/id/product_name ] && b_name=$(tr -d '\0\n' </sys/devices/virtual/dmi/id/product_name)
    board_name=$(printf '%s %s' "$b_vendor" "$b_name" | sed 's/^ *//; s/ *$//')
    [ -z "$board_name" ] && board_name="Unknown"

    kernel_ver=$(uname -r)
    wm_name="${XDG_CURRENT_DESKTOP:-Hyprland} (${XDG_SESSION_TYPE:-wayland})"

    cpu_name=$(awk -F: '/^model name/{gsub(/^ +| +\(R\)| +\(TM\)/,"",$2); print $2; exit}' /proc/cpuinfo 2>/dev/null || printf 'Unknown CPU')
    local threads
    threads=$(nproc 2>/dev/null || printf '?')
    cpu_name="$cpu_name (${threads} Threads)"

    gpu_name=$(lspci 2>/dev/null | awk -F': ' '/VGA|3D|Display/{gsub(/ \(rev [0-9a-f]+\)/,"",$2); print $2; exit}')
    [ -z "$gpu_name" ] && gpu_name="Integrated Graphics"

    mem_info=$(free -h 2>/dev/null | awk '/^Mem:/{printf "%s / %s", $3, $2}')
    disk_info=$(df -h / 2>/dev/null | awk 'NR==2{printf "%s / %s (%s)", $3, $2, $5}')

    pkg_count=$(pacman -Qq 2>/dev/null | wc -l)
    aur_count=$(pacman -Qqm 2>/dev/null | wc -l)

    uptime_str=$(uptime -p 2>/dev/null | sed 's/^up //')
    [ -z "$uptime_str" ] && uptime_str="Unknown"

    local bat_dir=""
    for d in /sys/class/power_supply/BAT*; do
        [ -d "$d" ] && { bat_dir="$d"; break; }
    done
    if [ -n "$bat_dir" ]; then
        local cap stat
        cap=$(cat "$bat_dir/capacity" 2>/dev/null || printf '?')
        stat=$(cat "$bat_dir/status" 2>/dev/null || printf 'Unknown')
        bat_info="${cap}% (${stat})"
    fi

    local -a keys=("OS" "Host" "Board" "Kernel" "WM" "CPU" "GPU" "Memory" "Disk" "Packages" "Uptime")
    local -a vals=("$os_name" "$host_name" "$board_name" "$kernel_ver" "$wm_name" "$cpu_name" "$gpu_name" "$mem_info" "$disk_info" "${pkg_count} (${aur_count} AUR)" "$uptime_str")
    if [ -n "$bat_info" ]; then
        keys+=("Battery")
        vals+=("$bat_info")
    fi

    local rows="" row="" i num
    for i in "${!keys[@]}"; do
        num=$((i + 1))
        printf -v row '<span foreground="%s" font_desc="JetBrainsMono Nerd Font 9">%02d</span>\t<span foreground="%s">%s</span>\t%s\n' \
            "$C_MUTED" "$num" "$C_MUTED" "$(pango_escape "${keys[$i]}")" "$(pango_escape "${vals[$i]}")"
        rows+="$row"
    done

    local ff_idx="${#keys[@]}"
    printf -v row '<span foreground="%s">󰊠</span>\t<span foreground="%s">Fastfetch</span>\n' \
        "$C_ACCENT" "$C_ACCENT"
    rows+="$row"

    if [ "$from_hub" = "1" ]; then
        printf -v row '<span foreground="%s">󰁍</span>\t<span foreground="%s">Back</span>\n' \
            "$C_MUTED" "$C_MUTED"
        rows+="$row"
    fi

    local sel
    sel=$(printf '%s' "$rows" | run_rofi_dmenu -markup-rows -no-custom -format i \
        -p "System Info" -a "$ff_idx" -theme "$ROFI_DIR/pond-info.rasi") || return 1

    if [ "$sel" -lt "${#keys[@]}" ]; then
        local copy_val="${keys[$sel]}: ${vals[$sel]}"
        if command -v wl-copy >/dev/null 2>&1; then
            printf '%s' "$copy_val" | wl-copy
            notify_user "Copied to Clipboard" "$copy_val"
        fi
        return 0
    elif [ "$sel" -eq "$ff_idx" ]; then
        "$TERMINAL" --title "System Info" bash -c 'fastfetch; echo; read -rp "Press Enter to close..."'
        return 0
    else
        return 1
    fi
}

# 8. UPDATE
section_update() {
    if ! confirm_dialog "Run system update?" "Run full system update" "Cancel"; then
        return 1
    fi

    local updater="$HOME/.local/bin/system-update.sh"
    if [ -x "$updater" ]; then
        "$TERMINAL" --title "System Update" bash -c '
            "$1"
            echo
            read -rp "Press Enter to close..."
        ' _ "$updater"
    else
        "$TERMINAL" --title "System Update" bash -c '
            sudo pacman -Syu
            command -v yay >/dev/null 2>&1 && yay -Sua
            echo
            read -rp "Press Enter to close..."
        '
    fi
}

# 9. CLIPBOARD
section_clipboard() {
    local from_hub="${1:-0}"

    if ! command -v cliphist >/dev/null 2>&1; then
        rofi -config "$ROFI_DIR/config.rasi" -e "cliphist is not installed." -theme "$ROFI_DIR/pond-list.rasi"
        return 1
    fi

    while true; do
        local -a raw_lines=()
        mapfile -t raw_lines < <(cliphist list 2>/dev/null || true)

        if [ "${#raw_lines[@]}" -eq 0 ]; then
            printf '󰅌\tClipboard history is empty\n󰁍\tBack\n' |
                run_rofi_dmenu -no-custom -format i -p "Clipboard" -theme "$ROFI_DIR/pond-list.rasi" >/dev/null || true
            return 1
        fi

        local rows="" row="" img_count=0
        local -a entry_kinds=()
        local line id preview

        for line in "${raw_lines[@]}"; do
            id="${line%%$'\t'*}"
            preview="${line#*$'\t'}"

            if [[ "$preview" =~ ^\[\[\ binary\ data\ .*\ (png|jpg|jpeg|webp|bmp|gif)\ .*\]\]$ ]]; then
                local ext="${BASH_REMATCH[1]}"
                local thumb="$CLIP_CACHE/${id}.${ext}"
                if [ ! -f "$thumb" ] && [ "$img_count" -lt 30 ]; then
                    cliphist decode "$id" > "$thumb" 2>/dev/null || rm -f "$thumb"
                fi
                img_count=$((img_count + 1))
                entry_kinds+=("item")
                if [ -s "$thumb" ]; then
                    printf -v row '󰋩  Image (%s)\0icon\x1f%s\n' "$ext" "$thumb"
                else
                    printf -v row '󰋩  %s\n' "$preview"
                fi
            elif [[ "$preview" =~ ^https?:// ]]; then
                entry_kinds+=("item")
                printf -v row '󰌷  %s\n' "$preview"
            else
                entry_kinds+=("item")
                printf -v row '󰦨  %s\n' "$preview"
            fi
            rows+="$row"
        done

        local wipe_idx="${#raw_lines[@]}"
        entry_kinds+=("wipe")
        printf -v row '󰃢  Wipe Clipboard History\n'
        rows+="$row"

        if [ "$from_hub" = "1" ]; then
            entry_kinds+=("back")
            printf -v row '󰁍  Back to Launcher\n'
            rows+="$row"
        fi

        local sel rc=0
        sel=$(printf '%s' "$rows" | rofi -config "$ROFI_DIR/config.rasi" -dmenu -i -show-icons \
            -no-custom -format i -u "$wipe_idx" \
            -kb-delete-entry "" -kb-custom-1 "Shift+Delete" -kb-custom-2 "Alt+w" \
            -theme "$ROFI_DIR/pond-clipboard.rasi") || rc=$?

        if [ "$rc" -eq 1 ]; then
            return 1
        elif [ "$rc" -eq 11 ]; then
            if confirm_dialog "Wipe all clipboard history?" "Wipe history" "Cancel"; then
                cliphist wipe
                rm -f "$CLIP_CACHE"/*
                notify_user "Clipboard" "History wiped"
            fi
            continue
        fi

        [ -z "$sel" ] && return 1

        local kind="${entry_kinds[$sel]}"
        case "$kind" in
            back)
                return 1
                ;;
            wipe)
                if confirm_dialog "Wipe all clipboard history?" "Wipe history" "Cancel"; then
                    cliphist wipe
                    rm -f "$CLIP_CACHE"/*
                    notify_user "Clipboard" "History wiped"
                fi
                ;;
            item)
                local target="${raw_lines[$sel]}"
                if [ "$rc" -eq 10 ]; then
                    printf '%s\n' "$target" | cliphist delete
                    local del_id="${target%%$'\t'*}"
                    rm -f "$CLIP_CACHE/${del_id}".*
                    notify_user "Clipboard" "Deleted entry #$del_id"
                else
                    printf '%s\n' "$target" | cliphist decode | wl-copy
                    notify_user "Clipboard" "Copied selection"
                    return 0
                fi
                ;;
        esac
    done
}

# 10. POWER MENU (Standalone / Waybar Triggered)
section_power() {
    local host_str
    host_str="$(whoami)@$(uname -n 2>/dev/null || printf 'arch')"

    local item_lock item_suspend item_logout item_reboot item_shutdown rows
    printf -v item_lock '<span size="xx-large" foreground="%s">󰌾</span>\n<b>Lock</b>' "$C_ACCENT"
    printf -v item_suspend '<span size="xx-large" foreground="%s">󰤄</span>\n<b>Suspend</b>' "$C_SECOND"
    printf -v item_logout '<span size="xx-large" foreground="%s">󰍃</span>\n<b>Log Out</b>' "$C_WARN"
    printf -v item_reboot '<span size="xx-large" foreground="%s">󰜉</span>\n<b>Reboot</b>' "$C_DANGER"
    printf -v item_shutdown '<span size="xx-large" foreground="%s">󰐥</span>\n<b>Shutdown</b>' "$C_DANGER"
    rows="${item_lock}|${item_suspend}|${item_logout}|${item_reboot}|${item_shutdown}"

    local sel
    sel=$(printf '%s' "$rows" | run_rofi_dmenu -sep '|' -markup-rows -no-custom -format i \
        -p "Power · $host_str" -u 3,4 -theme "$ROFI_DIR/pond-power.rasi") || return 1

    case "$sel" in
        0)
            if command -v hyprlock >/dev/null 2>&1; then
                hyprlock
            elif command -v swaylock >/dev/null 2>&1; then
                local wall=""
                [ -f "$WALLPAPER_STATE" ] && wall=$(cat "$WALLPAPER_STATE")
                if [ -n "$wall" ] && [ -f "$wall" ]; then
                    swaylock -f -i "$wall" -s fill
                else
                    swaylock -f -c 0c0d10
                fi
            else
                notify_user "Power" "No screen locker installed"
            fi
            ;;
        1)
            systemctl suspend
            ;;
        2)
            confirm_dialog "Log out of Hyprland?" "Log Out" "Cancel" && hyprctl dispatch exit
            ;;
        3)
            confirm_dialog "Reboot system?" "Reboot" "Cancel" && systemctl reboot
            ;;
        4)
            confirm_dialog "Power off system?" "Shutdown" "Cancel" && systemctl poweroff
            ;;
    esac
}

# 11. EMOJI PICKER
section_emoji() {
    rofi -config "$ROFI_DIR/config.rasi" -show emoji -modi emoji \
        -emoji-format "{emoji} {name}" -theme "$ROFI_DIR/pond-emoji.rasi"
}

# MAIN LAUNCHER HUB (Super + Space)
section_hub() {
    while true; do
        load_palette

        local -a ids=("apps" "theme" "install" "uninstall" "wallpaper" "wifi" "info" "update" "clipboard")
        local -a icons=("󰀻" "󰏘" "󰏖" "󰆴" "󰸉" "󰖩" "󰋼" "󰚰" "󰅌")
        local -a titles=("Apps" "Theme" "Install" "Uninstall" "Wallpaper" "Wi-Fi" "Info" "Update" "Clipboard")

        local rows="" row="" i
        for i in "${!ids[@]}"; do
            printf -v row '<span foreground="%s">%s</span>\t<b>%s</b>\n' \
                "$C_ACCENT" "${icons[$i]}" "${titles[$i]}"
            rows+="$row"
        done

        local sel
        sel=$(printf '%s' "$rows" | run_rofi_dmenu -markup-rows -no-custom -format i \
            -theme "$ROFI_DIR/pond-hub.rasi") || exit 0

        case "${ids[$sel]}" in
            apps)      section_apps && exit 0 ;;
            theme)     section_theme 1 && exit 0 ;;
            install)   section_install && exit 0 ;;
            uninstall) section_uninstall && exit 0 ;;
            wallpaper) section_wallpaper && exit 0 ;;
            wifi)      section_wifi 1 && exit 0 ;;
            info)      section_info 1 && exit 0 ;;
            update)    section_update && exit 0 ;;
            clipboard) section_clipboard 1 && exit 0 ;;
        esac
    done
}

load_palette

case "${1:-hub}" in
    hub|main)  section_hub ;;
    apps|drun) section_apps ;;
    theme)     section_theme 0 ;;
    layout)    section_layout ;;
    install)   section_install ;;
    uninstall) section_uninstall ;;
    wallpaper) section_wallpaper ;;
    wifi)      section_wifi 0 ;;
    info)      section_info 0 ;;
    update)    section_update ;;
    clipboard) section_clipboard 0 ;;
    power)     section_power ;;
    emoji)     section_emoji ;;
    *)         section_hub ;;
esac
