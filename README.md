# Iris —  Arch Linux Dotfiles

Minimal, ultra-low-RAM, razor-sharp **0px-corner** dotfiles with **zero window gaps, zero borders, zero blur shaders, and zero heavy shadows** — tuned for smooth 60 Hz performance even on low-power Intel hardware (Celeron N3350 / 3.7 GiB RAM).

Every surface (Hyprland, Niri, Openbox, Waybar, Polybar, Rofi + dynamically tinted butterfly artwork, Kitty, Mako, Dunst, GTK 3/4 + Nautilus, Btop, and Hyprlock) re-themes automatically from your wallpaper via `matugen` Material You 3 palettes.

---

## Showcase

### Clean Desktop & Minimal Centered Waybar
![Clean Desktop](screenshots/01-desktop-clean.png)

### Wallpaper & Dynamic Theme Selector
![Wallpaper Picker](screenshots/04-wallpaper-theme-picker.png)

### Instant Dynamic Re-Theming (Alternate Wallpaper Palette)
![Alternate Dynamic Theme](screenshots/05-dynamic-theme-alt.png)

---

## Included Stack

- **Window Managers / Compositors**: Hyprland (Lua config), Niri (`config.kdl`), Openbox (`1.25x` HiDPI scaling + lightweight `xrender` Picom)
- **Status Bars**: Compact centered top-attached 28px Waybar (Hyprland & Niri) + Polybar (Openbox)
- **Launchers & Menus**: Rofi split-hero launcher, fuzzy wallpaper/theme picker, `Super + V` clipboard history picker (`cliphist`), power menu
- **Terminal & Shell**: Kitty, Starship prompt, Fastfetch, `ble.sh` inline autosuggestions, `fzf`, `eza`, `bat`, `zoxide`
- **Boot Themes (`boot-themes/`)**: Matching custom **GRUB2** theme + animated 1080p30 Qt6 **SDDM** theme (`Instrument Serif` + `JetBrains Mono`)

## Installation

```bash
git clone https://github.com/loreMx0/iris.git
cd iris
chmod +x install.sh
./install.sh
```

Required Arch packages (core):
`hyprland niri openbox waybar polybar rofi kitty mako dunst picom fastfetch starship btop matugen swww swaybg grim slurp cliphist wl-clipboard`

---

## How to Customize Iris

### 1. Wallpapers & Dynamic Themes
- Drop any `.jpg`, `.png`, or `.webp` wallpapers into `~/Pictures/wallpapers/`.
- Press **`Super + Ctrl + Space`** to open the visual wallpaper picker, or **`Super + Shift + W`** for a random wallpaper.
- Run `~/.local/bin/theme-sync --mode toggle` (or middle-click the Waybar theme icon) to switch between dark and light Material You 3 modes.
- Edit `~/.local/bin/theme-sync` to tweak color mappings or add new apps to the automatic sync loop.

### 2. Waybar (`~/.config/waybar/`)
- **Hyprland layout**: Edit `~/.config/waybar/config.jsonc` (add/remove modules inside `group/center-bar`).
- **Niri layout**: Edit `~/.config/waybar/niri-config.jsonc`.
- **Styling, height & fonts**: Edit `~/.config/waybar/style.css` (colors come from auto-generated `colors.css`).

### 3. Rofi (`~/.config/rofi/`)
- **Main launcher**: Edit `~/.config/rofi/chrysalis.rasi` (window size, font, padding).
- **Replace the left artwork**: Swap `~/.config/rofi/butterfly-src.png` (or `butterfly.png`) and re-run `theme-sync --auto` to auto-tint it to your current palette.
- **Clipboard picker**: Edit `~/.config/rofi/chrysalis-clipboard.rasi`.

### 4. Window Managers & Keybinds
- **Hyprland**: Main config in `~/.config/hypr/hyprland.lua`; custom binds, animations, and zero-gap/zero-blur rules in `~/.config/hypr/rofi.lua`.
- **Niri**: `~/.config/niri/config.kdl` (dynamic colors auto-included from `colors.kdl`).
- **Openbox**: `~/.config/openbox/rc.xml` (keybinds), `autostart`, `environment` (`1.25x` scaling), and `~/.Xresources` (`Xft.dpi: 120`).

### 5. Terminal, Prompt & Fastfetch
- **Kitty**: `~/.config/kitty/kitty.conf` (colors synced in `chrysalis-colors.conf`).
- **Starship prompt**: `~/.config/starship.toml`.
- **Fastfetch**: `~/.config/fastfetch/config.jsonc` (swap `butterfly.png` for any PNG logo).

### 6. GRUB2 & Animated SDDM Boot Themes
- Staged in `boot-themes/` (installed to `~/chrysalis-boot-themes/`).
- Swap `sddm/chrysalis-sddm/assets/bg.mp4` with any 1080p30 H.264 `.mp4` and re-run `install.sh` with root privileges.

---

## Core Keybindings

| Shortcut | Action |
| :--- | :--- |
| `Super + Return` | Open Kitty terminal |
| `Super + Space` | Rofi App Launcher |
| `Super + Ctrl + Space` | Wallpaper & Dynamic Theme Picker |
| `Super + Shift + W` | Random Wallpaper + Instant Theme Sync |
| `Super + V` | Clipboard History Picker (`cliphist`) |
| `Super + S` / `Super + Shift + S` | Region / Fullscreen Screenshot -> Clipboard + `~/Pictures/Screenshots` |
| `Super + L` | Lock Screen (`hyprlock`) |
| `Super + Escape` | Power Menu |
| `Super + 1..4` | Switch Workspaces |

## License

MIT — see [LICENSE](LICENSE).

## Native Iris Desktop Suite (`apps/` & `scripts/`)

All custom apps are written in lean **C11** (plus a small Go/Tarang FX helper for Sclera), synced live to `~/.config/kitty/chrysalis-colors.conf`, styled with strict **0px sharp corners**, and tuned for ultra-low RAM/CPU hardware (Intel Celeron N3350, 3.7 GiB RAM).

| App / Tool | Source | Keybind / Command | What It Does |
| :--- | :--- | :--- | :--- |
| **Iris Control Center** | `apps/iris-settings/` | `Super + Shift + N` | C11 + GTK4 unified settings app (themes, Waybar styles, Hyprland, live wallpapers, power) |
| **Sclera** | `apps/sclera/` | `Super + Shift + D` | Ad-free YouTube Music CLI player (`libmpv` + `libcurl` + `yt-dlp` + Kitty cover art + Tarang FX + offline saves & playlists) |
| **Cornea** | `apps/cornea/` | `cornea` / `cornea --phone` | Companion telemetry dashboard (CPU/RAM/ZRAM/Temp/Bat, Pomodoro, media, notifications) with USB phone-offloaded web mode |
| **Retina** | `apps/retina/` + `scripts/retina-logger` | `Super + Shift + I` | Smart notification center & event-driven D-Bus history logger with Mako Do Not Disturb toggle |
| **Unified Iris Hub** | `apps/iris-hub/` | `Super + /` | Quick-launch command palette & live Hyprland-Lua keybind cheat-sheet |
| **Phone Second Monitor** | `scripts/phone-monitor` | `phone-monitor on/off` | Turns an ADB-connected Android phone into a Hyprland virtual display (`PHONE-1`, Workspace 10) over USB via `wayvnc` + AVNC |
| **Smart Waybar & Live Wallpaper** | `scripts/iris-waybar-style`, `scripts/iris-live-wallpaper`, `scripts/iris-workspace-watcher` | Rofi / Iris Settings | 4 Waybar layouts (`pills`/`strip`/`island`/`centered`), battery power-profile toggle, and auto-hide/pause when a window is open |
