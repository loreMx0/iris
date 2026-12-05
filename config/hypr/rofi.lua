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
            enabled = false,
        },
        blur = {
            enabled = false,
        },
    },
    animations = {
        enabled = true,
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
hl.animation({ leaf = "layers", enabled = true, speed = 2.0, bezier = "fastOut", style = "fade" })
hl.animation({ leaf = "layersIn", enabled = true, speed = 2.0, bezier = "fastOut", style = "fade" })
hl.animation({ leaf = "layersOut", enabled = true, speed = 1.5, bezier = "fastOut", style = "fade" })
hl.animation({ leaf = "workspaces", enabled = true, speed = 2.8, bezier = "snappy", style = "slide" })
hl.animation({ leaf = "specialWorkspace", enabled = true, speed = 2.6, bezier = "snappy", style = "fade" })

-- Layer blur disabled for Intel Celeron N3350 HD 500 performance

-- Super + Space -> Chrysalis Main Launcher (with butterfly.png hero)
hl.unbind("SUPER + space")
hl.bind("SUPER + space", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-launcher.sh drun"))

-- Super + Alt + Space -> Window Switcher
hl.unbind("SUPER + ALT + space")
hl.bind("SUPER + ALT + space", hl.dsp.exec_raw("~/.config/rofi/scripts/chrysalis-launcher.sh window"))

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
end)
