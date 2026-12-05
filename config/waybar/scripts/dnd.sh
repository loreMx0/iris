#!/usr/bin/env bash
set -uo pipefail

emit_status() {
    if ! command -v makoctl >/dev/null 2>&1; then
        printf '{"text":"󰂚","class":"default","tooltip":"Notifications"}\n'
        return 0
    fi

    local modes
    modes=$(makoctl mode 2>/dev/null || printf 'default')
    if printf '%s\n' "$modes" | grep -qx 'do-not-disturb'; then
        printf '{"text":"󰂛","alt":"dnd","class":"dnd","tooltip":"Do Not Disturb: ON\\nLeft-click: Enable notifications\\nRight-click: Dismiss all"}\n'
    else
        printf '{"text":"󰂚","alt":"default","class":"default","tooltip":"Notifications: Active\\nLeft-click: Enable Do Not Disturb\\nRight-click: Dismiss all"}\n'
    fi
}

case "${1:-}" in
    --toggle)
        if command -v makoctl >/dev/null 2>&1; then
            makoctl mode -t do-not-disturb >/dev/null 2>&1 || true
            pkill -RTMIN+8 waybar >/dev/null 2>&1 || true
        fi
        ;;
    *)
        emit_status
        ;;
esac
