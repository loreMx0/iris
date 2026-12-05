#!/usr/bin/env bash
# Iris Dotfiles Installer — Hyprland, Niri, Openbox, Waybar, Polybar, Rofi, Kitty, Starship & Dynamic Material You 3 Theming
set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BACKUP_DIR="$HOME/.iris-backup-$(date +%Y%m%d-%H%M%S)"

echo "=== 1. Backing up existing configs to $BACKUP_DIR ==="
mkdir -p "$BACKUP_DIR" "$HOME/.config" "$HOME/.local/bin" "$HOME/Pictures/wallpapers" "$HOME/Pictures/Screenshots"

for dir in hypr niri openbox waybar polybar rofi kitty mako dunst picom fastfetch btop gtk-3.0 gtk-4.0; do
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

echo "=== 4. Installing ~/.local/bin scripts ==="
cp "$REPO_DIR/scripts/." "$HOME/.local/bin/" 2>/dev/null || cp "$REPO_DIR/scripts/"* "$HOME/.local/bin/"
chmod +x "$HOME/.local/bin/theme-sync" \
         "$HOME/.local/bin/theme-watcher" \
         "$HOME/.local/bin/chrysalis-screenshot" \
         "$HOME/.local/bin/chrysalis-xclip-watch" 2>/dev/null || true
chmod +x "$HOME/.config/rofi/scripts/"*.sh \
         "$HOME/.config/waybar/scripts/"*.sh \
         "$HOME/.config/openbox/autostart" \
         "$HOME/.config/polybar/launch.sh" 2>/dev/null || true

echo "=== 5. Staging Boot Themes (GRUB2 + Animated SDDM) ==="
if [ -d "$REPO_DIR/boot-themes" ]; then
    mkdir -p "$HOME/chrysalis-boot-themes"
    cp -r "$REPO_DIR/boot-themes/." "$HOME/chrysalis-boot-themes/"
    chmod +x "$HOME/chrysalis-boot-themes/install.sh" 2>/dev/null || true
fi

echo "=== 6. Syncing Dynamic Theme ==="
if command -v matugen >/dev/null 2>&1; then
    "$HOME/.local/bin/theme-sync" --auto --no-notify 2>/dev/null || true
fi

echo ""
echo "Iris dotfiles installed! Backup saved to: $BACKUP_DIR"
echo "Optional: install the GRUB2 + animated SDDM boot themes with:"
echo "  ~/chrysalis-boot-themes/install.sh (run with root privileges)"
