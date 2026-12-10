#!/usr/bin/env bash
# Iris Dotfiles & Native Desktop Suite Installer
# Hyprland, Niri, Openbox, Waybar, Rofi, Kitty + Iris Control Center, Wallfan, Sclera, Cornea, Retina & Iris Hub
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BACKUP_DIR="$HOME/.iris-backup-$(date +%Y%m%d-%H%M%S)"

echo "=== 1. Backing up existing configs to $BACKUP_DIR ==="
mkdir -p "$BACKUP_DIR" "$HOME/.config" "$HOME/.local/bin" "$HOME/.local/share/applications" \
         "$HOME/Pictures/wallpapers" "$HOME/Pictures/live-wallpapers" "$HOME/Pictures/Screenshots"

for dir in hypr niri openbox tint2 waybar polybar rofi kitty mako dunst picom fastfetch btop gtk-3.0 gtk-4.0 wayvnc yt-dlp; do
    if [ -e "$HOME/.config/$dir" ]; then
        cp -a "$HOME/.config/$dir" "$BACKUP_DIR/" 2>/dev/null || true
    fi
done

echo "=== 2. Installing ~/.config dotfiles ==="
cp -r "$REPO_DIR/config/." "$HOME/.config/"

echo "=== 3. Installing home shell & X11 rc files ==="
for f in .bashrc .inputrc .blerc .Xresources; do
    if [ -f "$REPO_DIR/home/$f" ]; then
        [ -f "$HOME/$f" ] && cp -a "$HOME/$f" "$BACKUP_DIR/"
        cp "$REPO_DIR/home/$f" "$HOME/$f"
    fi
done

echo "=== 4. Installing ~/.local/bin scripts & .desktop entries ==="
cp "$REPO_DIR/scripts/"* "$HOME/.local/bin/"
chmod +x "$HOME/.local/bin/"* 2>/dev/null || true
chmod +x "$HOME/.config/rofi/scripts/"*.sh \
         "$HOME/.config/waybar/scripts/"*.sh \
         "$HOME/.config/openbox/autostart" \
         "$HOME/.config/polybar/launch.sh" 2>/dev/null || true

if [ -d "$REPO_DIR/applications" ]; then
    cp "$REPO_DIR/applications/"*.desktop "$HOME/.local/share/applications/" 2>/dev/null || true
    update-desktop-database "$HOME/.local/share/applications" 2>/dev/null || true
fi

echo "=== 5. Building & installing native Iris C11/Go apps ==="
if command -v gcc >/dev/null 2>&1 && command -v make >/dev/null 2>&1; then
    for app in iris-settings iris-wallfan sclera cornea retina iris-hub; do
        if [ -f "$REPO_DIR/apps/$app/Makefile" ]; then
            echo "  -> Building $app..."
            (cd "$REPO_DIR/apps/$app" && make clean install) || echo "  [warn] Skipped $app (missing optional build deps)"
        fi
    done
else
    echo "  [skip] gcc/make not found; skipping native app builds."
fi

echo "=== 6. Staging Boot Themes (GRUB2 + Animated SDDM) ==="
if [ -d "$REPO_DIR/boot-themes" ]; then
    mkdir -p "$HOME/chrysalis-boot-themes"
    cp -r "$REPO_DIR/boot-themes/." "$HOME/chrysalis-boot-themes/"
    chmod +x "$HOME/chrysalis-boot-themes/install.sh" 2>/dev/null || true
fi

echo "=== 7. Syncing Dynamic Theme ==="
if command -v matugen >/dev/null 2>&1; then
    "$HOME/.local/bin/theme-sync" --auto --no-notify 2>/dev/null || true
fi

echo ""
echo "Iris dotfiles & desktop suite installed! Backup saved to: $BACKUP_DIR"
echo "Keybinds: Super+/ (Iris Hub) | Super+Ctrl+Space (Iris Wallfan) | Super+Shift+N (Iris Settings) | Super+Shift+D (Sclera) | Super+Shift+I (Retina)"
