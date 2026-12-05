#!/usr/bin/env bash
# Chrysalis Boot Themes Installer — Installs SDDM & GRUB themes safely (ext4 & FAT32 /boot compatible)
set -euo pipefail

if [ "$EUID" -ne 0 ]; then
    echo "Run with sudo: sudo $0"
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDDM_SRC="$SCRIPT_DIR/sddm/chrysalis-sddm"
GRUB_SRC="$SCRIPT_DIR/grub/chrysalis-grub"

echo "=== 1. Installing SDDM theme -> /usr/share/sddm/themes/chrysalis-sddm ==="
mkdir -p /usr/share/sddm/themes /etc/sddm.conf.d
rm -rf /usr/share/sddm/themes/chrysalis-sddm
cp -r --no-preserve=ownership "$SDDM_SRC" /usr/share/sddm/themes/chrysalis-sddm
chown -R root:root /usr/share/sddm/themes/chrysalis-sddm
chmod -R a+rX /usr/share/sddm/themes/chrysalis-sddm

cat > /etc/sddm.conf.d/99-chrysalis.conf << 'EOF'
[Theme]
Current=chrysalis-sddm
EOF

if [ -f /etc/sddm.conf ] && grep -qE '^\s*Current\s*=' /etc/sddm.conf; then
    echo "WARNING: /etc/sddm.conf defines Current=... which overrides /etc/sddm.conf.d/."
    echo "         Update or remove the Current= line in /etc/sddm.conf to activate chrysalis-sddm."
fi

echo "=== 2. Installing GRUB theme -> /boot/grub/themes/chrysalis-grub ==="
mkdir -p /boot/grub/themes
rm -rf /boot/grub/themes/chrysalis-grub
# Use --no-preserve=ownership,mode because /boot is often FAT32 (vfat) where chown/chmod fail
cp -r --no-preserve=ownership,mode "$GRUB_SRC" /boot/grub/themes/chrysalis-grub
chown -R root:root /boot/grub/themes/chrysalis-grub 2>/dev/null || true
chmod -R a+rX /boot/grub/themes/chrysalis-grub 2>/dev/null || true

if [ -f /etc/default/grub ]; then
    cp -a /etc/default/grub "/etc/default/grub.bak.$(date +%Y%m%d-%H%M%S)"
    if grep -q '^GRUB_THEME=' /etc/default/grub; then
        sed -i 's|^GRUB_THEME=.*|GRUB_THEME="/boot/grub/themes/chrysalis-grub/theme.txt"|' /etc/default/grub
    elif grep -q '^#GRUB_THEME=' /etc/default/grub; then
        sed -i 's|^#GRUB_THEME=.*|GRUB_THEME="/boot/grub/themes/chrysalis-grub/theme.txt"|' /etc/default/grub
    else
        echo 'GRUB_THEME="/boot/grub/themes/chrysalis-grub/theme.txt"' >> /etc/default/grub
    fi

    if grep -q '^#GRUB_GFXMODE=' /etc/default/grub; then
        sed -i 's|^#GRUB_GFXMODE=.*|GRUB_GFXMODE=1920x1080,auto|' /etc/default/grub
    elif grep -q '^GRUB_GFXMODE=' /etc/default/grub; then
        sed -i 's|^GRUB_GFXMODE=.*|GRUB_GFXMODE=1920x1080,auto|' /etc/default/grub
    else
        echo 'GRUB_GFXMODE=1920x1080,auto' >> /etc/default/grub
    fi

    # Ensure graphical output is not disabled by GRUB_TERMINAL_OUTPUT=console or GRUB_TERMINAL=console
    if grep -qE '^GRUB_TERMINAL(_OUTPUT)?=["'\'']?console["'\'']?' /etc/default/grub; then
        sed -i -E 's|^(GRUB_TERMINAL(_OUTPUT)?=["'\'']?console["'\'']?.*)|#\1|' /etc/default/grub
        echo "Note: Commented out GRUB_TERMINAL_OUTPUT=console so graphical theme renders."
    fi
fi

echo "=== 3. Regenerating /boot/grub/grub.cfg ==="
if command -v grub-mkconfig >/dev/null 2>&1; then
    grub-mkconfig -o /boot/grub/grub.cfg
else
    echo "WARNING: grub-mkconfig not found; regenerate grub.cfg manually."
fi

echo ""
echo "Done! To preview SDDM in a test window (press Alt+F4 or Super+Q to close — test mode does not unlock):"
echo "  sddm-greeter-qt6 --test-mode --theme /usr/share/sddm/themes/chrysalis-sddm"
