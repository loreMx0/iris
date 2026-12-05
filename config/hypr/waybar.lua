-- Chrysalis Waybar glass blur layer rule & dynamic colors include

hl.layer_rule({
    name = "waybar-blur",
    match = { namespace = "^waybar$" },
    blur = true,
    ignore_alpha = 0.05,
})

pcall(require, "chrysalis-colors")
