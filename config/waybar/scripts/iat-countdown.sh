#!/usr/bin/env bash
# Lightweight IAT 2027 countdown for Waybar (target: 2027-06-05)
set -uo pipefail

TARGET_EPOCH="$(date -d '2027-06-05 00:00:00' +%s 2>/dev/null || echo 1812133800)"
NOW_EPOCH="$(date +%s)"
DAYS=$(( (TARGET_EPOCH - NOW_EPOCH + 86399) / 86400 ))
[ "$DAYS" -lt 0 ] && DAYS=0

printf '{"text":"%dd to IAT 2027","tooltip":"Target: June 5, 2027 (%d days remaining)"}\n' "$DAYS" "$DAYS"
