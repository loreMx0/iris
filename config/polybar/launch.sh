#!/usr/bin/env bash
# Launch Chrysalis Polybar cleanly
pkill -x polybar 2>/dev/null || true
while pgrep -u "$UID" -x polybar >/dev/null 2>&1; do sleep 0.1; done
exec polybar chrysalis >/tmp/polybar-chrysalis.log 2>&1 &
