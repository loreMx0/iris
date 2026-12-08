#!/usr/bin/env bash
# Iris Waybar Battery + Power Profile Module
# Hover: Battery %, state, power draw, time remaining & active power mode
# Right-click (--cycle): Switches between performance -> balanced -> power-saver
set -euo pipefail

STATE_FILE="$HOME/.cache/iris-power-mode"

get_profile() {
    if command -v powerprofilesctl >/dev/null 2>&1; then
        local p
        p="$(powerprofilesctl get 2>/dev/null || true)"
        [ -n "$p" ] && { echo "$p"; return; }
    fi
    local bus
    bus="$(busctl get-property org.freedesktop.UPower.PowerProfiles /org/freedesktop/UPower/PowerProfiles org.freedesktop.UPower.PowerProfiles ActiveProfile 2>/dev/null | awk -F'"' '{print $2}' || true)"
    [ -n "$bus" ] && { echo "$bus"; return; }
    bus="$(busctl get-property net.hadess.PowerProfiles /net/hadess/PowerProfiles net.hadess.PowerProfiles ActiveProfile 2>/dev/null | awk -F'"' '{print $2}' || true)"
    [ -n "$bus" ] && { echo "$bus"; return; }
    if [ -f "$STATE_FILE" ]; then
        cat "$STATE_FILE"
    else
        echo "balanced"
    fi
}

set_profile() {
    local target="$1"
    mkdir -p "$HOME/.cache"
    echo "$target" > "$STATE_FILE"

    if command -v powerprofilesctl >/dev/null 2>&1; then
        powerprofilesctl set "$target" 2>/dev/null || true
    else
        busctl set-property org.freedesktop.UPower.PowerProfiles /org/freedesktop/UPower/PowerProfiles org.freedesktop.UPower.PowerProfiles ActiveProfile s "$target" 2>/dev/null || \
        busctl set-property net.hadess.PowerProfiles /net/hadess/PowerProfiles net.hadess.PowerProfiles ActiveProfile s "$target" 2>/dev/null || true
    fi

    # Lightweight Hyprland visual/power adjustments per profile
    if command -v hyprctl >/dev/null 2>&1; then
        case "$target" in
            power-saver)
                hyprctl keyword animations:enabled false >/dev/null 2>&1 || true
                hyprctl keyword decoration:blur:enabled false >/dev/null 2>&1 || true
                ;;
            balanced)
                hyprctl keyword decoration:blur:enabled false >/dev/null 2>&1 || true
                ;;
            performance)
                hyprctl keyword animations:enabled true >/dev/null 2>&1 || true
                ;;
        esac
    fi

    command -v notify-send >/dev/null 2>&1 && \
        notify-send -a "Iris Power" -t 1800 "Power Mode: ${target^}" "Switched battery profile to $target" || true
    pkill -RTMIN+8 waybar 2>/dev/null || true
}

if [ "${1:-}" = "--cycle" ]; then
    cur="$(get_profile)"
    case "$cur" in
        balanced)    next="performance" ;;
        performance) next="power-saver" ;;
        *)           next="balanced" ;;
    esac
    set_profile "$next"
    exit 0
fi

# Gather live battery telemetry via upower
BAT_INFO="$(upower -i /org/freedesktop/UPower/devices/battery_BAT0 2>/dev/null || true)"
PCT="$(printf '%s\n' "$BAT_INFO" | awk -F':' '/percentage/ {gsub(/[^0-9]/,"",$2); print $2; exit}')"
STATE="$(printf '%s\n' "$BAT_INFO" | awk -F':' '/state:/ {gsub(/^[[:space:]]+/,"",$2); print $2; exit}')"
RATE="$(printf '%s\n' "$BAT_INFO" | awk -F':' '/energy-rate/ {gsub(/^[[:space:]]+/,"",$2); print $2; exit}')"
TIME_REM="$(printf '%s\n' "$BAT_INFO" | awk -F':' '/time to / {gsub(/^[[:space:]]+/,"",$2); print $2; exit}')"

PCT="${PCT:-100}"
STATE="${STATE:-unknown}"
PROFILE="$(get_profile)"

# Pick battery icon
if [ "$STATE" = "charging" ]; then
    BAT_ICON="󰂄"
elif [ "$STATE" = "fully-charged" ]; then
    BAT_ICON="󰁹"
elif [ "$PCT" -le 15 ]; then
    BAT_ICON="󰂎"
elif [ "$PCT" -le 35 ]; then
    BAT_ICON="󰁼"
elif [ "$PCT" -le 60 ]; then
    BAT_ICON="󰁾"
elif [ "$PCT" -le 85 ]; then
    BAT_ICON="󰂀"
else
    BAT_ICON="󰁹"
fi

# Pick power mode icon & label
case "$PROFILE" in
    performance) MODE_ICON="󰓅"; MODE_NAME="Performance"; CLASS="performance" ;;
    power-saver) MODE_ICON="󰌪"; MODE_NAME="Power Saver"; CLASS="power-saver" ;;
    *)           MODE_ICON="󰾅"; MODE_NAME="Balanced";    CLASS="balanced" ;;
esac

if [ "$STATE" != "charging" ] && [ "$PCT" -le 15 ]; then
    CLASS="critical"
elif [ "$STATE" != "charging" ] && [ "$PCT" -le 30 ]; then
    CLASS="warning"
fi

TOOLTIP="Battery: ${PCT}% (${STATE})"
[ -n "$TIME_REM" ] && TOOLTIP="${TOOLTIP}\nTime: ${TIME_REM}"
[ -n "$RATE" ] && TOOLTIP="${TOOLTIP} · ${RATE}"
TOOLTIP="${TOOLTIP}\nPower Mode: ${MODE_NAME}\nRight-click: Switch Performance / Balanced / Saver"

printf '{"text":"%s %s","tooltip":"%s","class":"%s"}\n' "$BAT_ICON" "$MODE_ICON" "$TOOLTIP" "$CLASS"
