#!/usr/bin/env bash
# Chrysalis Wallpaper & Dynamic Theme Picker
# Uses native fan-blade overlay (iris-wallfan) by default; pass --rofi for legacy Rofi picker.
set -uo pipefail

WALLFAN="$HOME/.local/bin/iris-wallfan"
if [ "${1:-}" != "--rofi" ] && [ -x "$WALLFAN" ] && [ -n "${WAYLAND_DISPLAY:-}" ]; then
    exec "$WALLFAN"
fi

WALL_DIR="$HOME/Pictures/wallpapers"
THUMB_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/chrysalis/thumbs"
THEME_SYNC="$HOME/.local/bin/theme-sync"
ROFI_THEME="$HOME/.config/rofi/chrysalis-wallpaper.rasi"

if pgrep -x rofi >/dev/null 2>&1; then
    pkill -x rofi
    exit 0
fi

mkdir -p "$THUMB_DIR"

mapfile -t WALLS < <(
    find "$WALL_DIR" -maxdepth 2 -type f \
        \( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' -o -iname '*.webp' \) \
        | sort
)

if [ "${#WALLS[@]}" -eq 0 ]; then
    notify-send -a "Chrysalis" "No Wallpapers Found" "Add images to $WALL_DIR" 2>/dev/null || true
    exit 1
fi

IDX="$(python3 -u - "$THUMB_DIR" "${WALLS[@]}" << 'PYEOF' | rofi -dmenu -i -matching fuzzy -tokenize -format i -show-icons -theme "$ROFI_THEME"
import hashlib, re, subprocess, sys
from pathlib import Path

thumb_dir = Path(sys.argv[1])
missing = []
out = sys.stdout

for raw in sys.argv[2:]:
    p = Path(raw)
    try:
        st = p.stat()
        key = hashlib.md5(f"{p}:{st.st_mtime_ns}".encode()).hexdigest()[:16]
    except OSError:
        continue
    thumb = thumb_dir / f"{key}.png"
    if thumb.is_file():
        icon_path = thumb
    else:
        icon_path = p
        missing.append((str(p), str(thumb)))
    label = re.sub(r'[_-]+', ' ', p.stem).strip()
    out.write(f"{label}\0icon\x1f{icon_path}\n")

out.flush()

if missing:
    code = (
        "import sys; from concurrent.futures import ThreadPoolExecutor; "
        "from PIL import Image, ImageOps\n"
        "def mk(pair):\n"
        "  src, dst = pair\n"
        "  try:\n"
        "    with Image.open(src) as im:\n"
        "      ImageOps.fit(im.convert('RGB'), (260, 150), Image.Resampling.BILINEAR).save(dst, 'PNG')\n"
        "  except Exception: pass\n"
        "pairs = [(sys.argv[i], sys.argv[i+1]) for i in range(1, len(sys.argv), 2)]\n"
        "with ThreadPoolExecutor(max_workers=4) as ex: list(ex.map(mk, pairs))\n"
    )
    flat = [x for pair in missing for x in pair]
    subprocess.Popen(
        [sys.executable, "-c", code, *flat],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        start_new_session=True,
    )
PYEOF
)" || exit 0

[ -n "$IDX" ] || exit 0

CHOSEN="${WALLS[$IDX]}"
if [ -f "$CHOSEN" ] && [ -x "$THEME_SYNC" ]; then
    "$THEME_SYNC" "$CHOSEN"
fi
