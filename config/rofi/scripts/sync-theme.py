#!/usr/bin/env python3
"""Parse Pond Rofi .rasinc themes, expose palette metadata, and sync colors to Waybar."""

from __future__ import annotations

import argparse
import os
import re
import shlex
import signal
import subprocess
from pathlib import Path

ROFI_DIR = Path(os.environ.get("ROFI_DIR") or (Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config") / "rofi"))
WAYBAR_DIR = Path(os.environ.get("WAYBAR_DIR") or (Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config") / "waybar"))

TOKEN_RE = re.compile(r"^\s*([a-z0-9-]+)\s*:\s*(.+?)\s*;\s*$")
META_RE = re.compile(r"@pond-meta:\s*(.+?)\s*\*/")
RGBA_PCT_RE = re.compile(
    r"rgba\s*\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+(?:\.\d+)?)\s*%\s*\)",
    re.IGNORECASE,
)


def parse_rasinc(path: Path) -> tuple[dict[str, str], dict[str, str]]:
    """Return (meta, tokens) parsed from a Pond .rasinc file."""
    meta: dict[str, str] = {}
    tokens: dict[str, str] = {}
    if not path.is_file():
        return meta, tokens

    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if m := META_RE.search(line):
            for part in m.group(1).split(";"):
                if "=" in part:
                    k, v = part.split("=", 1)
                    meta[k.strip()] = v.strip()
        if m := TOKEN_RE.match(line):
            tokens[m.group(1)] = m.group(2)
    return meta, tokens


def rasi_color_to_css(value: str) -> str:
    """Convert Rofi rasi rgba(r, g, b, pct%) syntax to standard GTK CSS rgba(r, g, b, alpha)."""
    def _repl(match: re.Match[str]) -> str:
        r, g, b, pct = match.groups()
        alpha = max(0.0, min(1.0, float(pct) / 100.0))
        return f"rgba({r}, {g}, {b}, {alpha:.2f})"

    return RGBA_PCT_RE.sub(_repl, value.strip())


def list_themes(rofi_dir: Path) -> list[dict[str, str]]:
    """Return sorted theme descriptors from rofi/themes/*.rasinc."""
    themes_dir = rofi_dir / "themes"
    priority = [
        "pond-midnight",
        "pond-dark",
        "pond-north",
        "pond-hazelnut",
        "pond-wisteria",
    ]
    items: list[dict[str, str]] = []
    if not themes_dir.is_dir():
        return items

    for path in sorted(themes_dir.glob("*.rasinc")):
        tid = path.stem
        meta, tokens = parse_rasinc(path)
        name = meta.get("name") or tid.replace("-", " ").title()
        vibe = meta.get("vibe") or ""
        mode = meta.get("mode") or "dark"
        accent = tokens.get("accent", "#cbe25b")
        items.append({
            "id": tid,
            "name": name,
            "vibe": vibe,
            "mode": mode,
            "accent": accent,
        })

    def sort_key(item: dict[str, str]) -> tuple[int, int, str]:
        tid = item["id"]
        if tid in priority:
            return (0, priority.index(tid), tid)
        return (1 if item["mode"] == "dark" else 2, 0, item["name"].lower())

    items.sort(key=sort_key)
    return items


def emit_shell(colors_path: Path) -> None:
    """Print bash-sourceable color variables from colors.rasinc."""
    meta, tokens = parse_rasinc(colors_path)
    mapping = {
        "C_ACCENT": tokens.get("accent", "#cbe25b"),
        "C_ACCENT_FG": tokens.get("accent-fg", "#0c0d10"),
        "C_SECOND": tokens.get("secondary", "#9ba7b5"),
        "C_FG": tokens.get("fg", "#f4f6f8"),
        "C_MUTED": tokens.get("fg-muted", "#8b949e"),
        "C_DIM": tokens.get("fg-dim", "#5c636e"),
        "C_DANGER": tokens.get("danger", "#f38ba8"),
        "C_WARN": tokens.get("warn", "#ff9f67"),
        "C_MODE": meta.get("mode", "dark"),
    }
    for k, v in mapping.items():
        print(f"{k}={shlex.quote(v)}")


def sync_waybar(colors_path: Path, waybar_dir: Path, reload_bar: bool = True) -> None:
    """Generate waybar/colors.css from rofi/colors.rasinc and reload Waybar if running."""
    meta, tokens = parse_rasinc(colors_path)
    if not tokens:
        return

    ordered_keys = [
        "bg",
        "bg-bar",
        "bg-elevated",
        "bg-selected",
        "bg-active",
        "bg-urgent",
        "fg",
        "fg-muted",
        "fg-dim",
        "accent",
        "accent-fg",
        "secondary",
        "warn",
        "danger",
        "border-outer",
        "border-inner",
        "border-selected",
    ]

    mode = meta.get("mode", "dark")
    lines = [
        "/* Auto-generated from ~/.config/rofi/colors.rasinc — do not edit manually */",
        f"/* Mode: {mode} */",
    ]
    for key in ordered_keys:
        if key in tokens:
            css_name = key.replace("-", "_")
            css_val = rasi_color_to_css(tokens[key])
            lines.append(f"@define-color {css_name} {css_val};")

    # Provide subtle surface alias that reads crisply on glass bar
    if "bg-bar" in tokens:
        lines.append(f"@define-color bar_bg {rasi_color_to_css(tokens['bg-bar'])};")
    if "bg" in tokens:
        lines.append(f"@define-color bar_glass {rasi_color_to_css(tokens['bg'])};")

    waybar_dir.mkdir(parents=True, exist_ok=True)
    out_file = waybar_dir / "colors.css"
    out_file.write_text("\n".join(lines) + "\n", encoding="utf-8")

    if reload_bar:
        res = subprocess.run(["pgrep", "-x", "waybar"], capture_output=True, text=True)
        for pid_str in res.stdout.split():
            try:
                os.kill(int(pid_str), signal.SIGUSR2)
            except (ValueError, OSError):
                pass


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rofi-dir", type=Path, default=ROFI_DIR)
    parser.add_argument("--waybar-dir", type=Path, default=WAYBAR_DIR)
    parser.add_argument("--shell", action="store_true", help="Print shell palette variables")
    parser.add_argument("--list-themes", action="store_true", help="List available themes as TSV")
    parser.add_argument("--sync-waybar", action="store_true", help="Write waybar/colors.css and reload")
    parser.add_argument("--no-reload", action="store_true", help="Do not send SIGUSR2 to waybar")
    args = parser.parse_args()

    colors_path = args.rofi_dir / "colors.rasinc"

    if args.shell:
        emit_shell(colors_path)
    if args.list_themes:
        for item in list_themes(args.rofi_dir):
            print(f"{item['id']}\t{item['name']}\t{item['vibe']}\t{item['mode']}\t{item['accent']}")
    if args.sync_waybar:
        sync_waybar(colors_path, args.waybar_dir, reload_bar=not args.no_reload)


if __name__ == "__main__":
    main()
