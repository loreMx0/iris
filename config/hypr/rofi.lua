-- Chrysalis Rofi blur, sharp 0px corners, no gaps, no borders, no shadows, keybindings & watcher

hl.config({
    general = {
        gaps_in = 0,
        gaps_out = 0,
        border_size = 0,
    },
    decoration = {
        rounding = 0,
        shadow = {
            enabled = true,
        },
        blur = {
            enabled = true,
            size = 3,
            passes = 1,
            new_optimizations = true,
            xray = true,
        },
    },
    animations = {
        enabled = false,
    },
})

-- Low-overhead, snappy bezier animations (short durations, no border/spring overhead, VFR enabled)
hl.curve("snappy", { type = "bezier", points = { { 0.16, 1 }, { 0.3, 1 } } })
hl.curve("fastOut", { type = "bezier", points = { { 0.25, 1 }, { 0.5, 1 } } })

hl.animation({ leaf = "global", enabled = true, speed = 2.5, bezier = "snappy" })
hl.animation({ leaf = "border", enabled = false })
hl.animation({ leaf = "borderangle", enabled = false })
hl.animation({ leaf = "windows", enabled = true, speed = 2.6, bezier = "snappy", style = "popin 92%" })
hl.animation({ leaf = "windowsIn", enabled = true, speed = 2.6, bezier = "snappy", style = "popin 92%" })
hl.animation({ leaf = "windowsOut", enabled = true, speed = 2.0, bezier = "fastOut", style = "popin 92%" })
hl.animation({ leaf = "windowsMove", enabled = true, speed = 2.4, bezier = "snappy" })
hl.animation({ leaf = "fade", enabled = true, speed = 2.2, bezier = "fastOut" })
hl.animation({ leaf = "fadeIn", enabled = true, speed = 2.0, bezier = "fastOut" })
hl.animation({ leaf = "fadeOut", enabled = true, speed = 1.6, bezier = "fastOut" })
hl.animation({ leaf = "layers", enabled = false })
hl.animation({ leaf = "layersIn", enabled = false })
hl.animation({ leaf = "layersOut", enabled = false })
hl.animation({ leaf = "fadeLayersIn", enabled = false })
hl.animation({ leaf = "fadeLayersOut", enabled = false })
hl.layer_rule({
    name = "waybar-no-anim",
    match = { namespace = "^waybar$" },
    no_anim = true,
})
hl.animation({ leaf = "workspaces", enabled = true, speed = 2.8, bezier = "snappy", style = "slide" })
hl.animation({ leaf = "specialWorkspace", enabled = true, speed = 2.6, bezier = "snappy", style = "fade" })

-- Enable fast 1-pass xray blur ONLY for Rofi layer (no frame-by-frame re-blurring on HD 500)
hl.layer_rule({
    name = "rofi-blur",
    match = { namespace = "^rofi$" },
    blur = true,
    ignore_alpha = 0.2,
    no_anim = true,
})

-- Super + Space -> Chrysalis Main Launcher (with butterfly.png hero)
hl.unbind("SUPER + space")
hl.bind("SUPER + space", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-launcher.sh drun"))

-- Super + Alt + Space -> Chrysalis Quick Menu (Apps, Install, Uninstall, Wallpaper, Update)
hl.unbind("SUPER + ALT + space")
hl.bind("SUPER + ALT + space", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-menu.sh"))

-- Super + Ctrl + Space -> Chrysalis Wallpaper & Dynamic Theme Picker
hl.unbind("SUPER + CTRL + space")
hl.bind("SUPER + CTRL + space", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-wallpaper.sh"))

-- Super + Shift + W -> Random Wallpaper + Instant Dynamic Theme Sync
hl.unbind("SUPER + SHIFT + W")
hl.bind("SUPER + SHIFT + W", hl.dsp.exec_raw("~/.local/bin/theme-sync --random"))

-- Super + L -> Lock Screen (Hyprlock with fallback guard)
hl.unbind("SUPER + L")
hl.bind("SUPER + L", hl.dsp.exec_raw("~/.config/hypr/scripts/chrysalis-lock.sh"))

-- Super + I -> Chrysalis Package Install Mode
hl.unbind("SUPER + I")
hl.bind("SUPER + I", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-launcher.sh Install"))

-- Super + S -> Region Screenshot (copies to clipboard + saves to ~/Pictures/Screenshots)
hl.unbind("SUPER + S")
hl.bind("SUPER + S", hl.dsp.exec_raw("~/.local/bin/chrysalis-screenshot region"))

-- Super + Shift + S -> Fullscreen Screenshot (copies to clipboard + saves)
hl.unbind("SUPER + SHIFT + S")
hl.bind("SUPER + SHIFT + S", hl.dsp.exec_raw("~/.local/bin/chrysalis-screenshot full"))

-- Super + Shift + N -> Iris Control Center (Unified System Settings)
hl.unbind("SUPER + SHIFT + N")
hl.bind("SUPER + SHIFT + N", hl.dsp.exec_raw("~/.local/bin/iris-settings"))

-- Super + Shift + D -> Sclera CLI Music Player
hl.unbind("SUPER + SHIFT + D")
hl.bind("SUPER + SHIFT + D", hl.dsp.exec_raw("kitty --title 'Sclera Music' -e ~/.local/bin/sclera"))

-- Super + / -> Unified Iris Hub (Quick Launch & Live Keybind Cheat-Sheet)
hl.unbind("SUPER + slash")
hl.bind("SUPER + slash", hl.dsp.exec_raw("kitty --title 'Iris Hub' -e ~/.local/bin/iris-hub"))

-- Super + Shift + I -> Retina Notification Center & DND
hl.unbind("SUPER + SHIFT + I")
hl.bind("SUPER + SHIFT + I", hl.dsp.exec_raw("kitty --title 'Retina' -e ~/.local/bin/retina"))

-- Super + Shift + Right / Left -> Move active window between Laptop (eDP-1) and Phone (PHONE-1)
hl.unbind("SUPER + SHIFT + right")
hl.bind("SUPER + SHIFT + right", hl.dsp.window.move({ workspace = 10 }))
hl.unbind("SUPER + SHIFT + left")
hl.bind("SUPER + SHIFT + left", hl.dsp.window.move({ workspace = 1 }))

-- Pin Workspaces 1-9 to laptop (eDP-1) and Workspace 10 (Super+0) to Phone (PHONE-1)
for i = 1, 9 do
	hl.workspace_rule({ workspace = tostring(i), monitor = "eDP-1", default = (i == 1) })
end
hl.workspace_rule({ workspace = "10", monitor = "PHONE-1", default = true })

-- Force Dark Souls PTDE into true edge-to-edge fullscreen on Hyprland
hl.window_rule({
	name = "darksouls-fullscreen",
	match = { class = "^(darksouls\\.exe|DARKSOULS\\.exe)$" },
	fullscreen = true,
})

-- Super + V -> Chrysalis Clipboard History Picker
hl.unbind("SUPER + V")
hl.bind("SUPER + V", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-clipboard.sh"))

-- Super + Escape -> Session / Power Menu
hl.unbind("SUPER + Escape")
hl.bind("SUPER + Escape", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-power.sh"))

-- Super + Ctrl + E -> Emoji Picker using Chrysalis sharp theme
hl.unbind("SUPER + CTRL + E")
hl.bind("SUPER + CTRL + E", hl.dsp.exec_cmd("rofi -show emoji -theme ~/.config/rofi/chrysalis.rasi -modi emoji -emoji-format \"{emoji} {name}\""))

-- Clipboard history daemon & automatic wallpaper theme watcher
hl.on("hyprland.start", function()
    hl.exec_cmd("pgrep -f 'wl-paste --type text' >/dev/null || wl-paste --type text --watch cliphist store")
    hl.exec_cmd("pgrep -f 'wl-paste --type image' >/dev/null || wl-paste --type image --watch cliphist store")
    hl.exec_cmd("~/.local/bin/theme-watcher")
    hl.exec_cmd("~/.local/bin/retina-logger")
end)
