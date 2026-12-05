#
# ~/.bashrc — Chrysalis Bash Configuration
#

# If not running interactively, don't do anything
[[ $- != *i* ]] && return

# Load ble.sh (Fish-style inline autosuggestions & syntax highlighting) early with --noattach
if [ -f "$HOME/.local/share/blesh/ble.sh" ]; then
    source "$HOME/.local/share/blesh/ble.sh" --noattach
fi

# Clean PATH (no duplicates)
case ":$PATH:" in
    *":$HOME/.local/bin:"*) ;;
    *) export PATH="$HOME/.local/bin:$PATH" ;;
esac

# Richer shell history for better autosuggestions
export HISTSIZE=20000
export HISTFILESIZE=40000
export HISTCONTROL=ignoreboth:erasedups
shopt -s histappend checkwinsize

# Smart bash-completion (subcommands & flags for git, pacman, systemctl, etc.)
if [ -r /usr/share/bash-completion/bash_completion ]; then
    source /usr/share/bash-completion/bash_completion
fi

# Modern CLI helper aliases (guarded so they degrade gracefully)
alias grep='grep --color=auto'
if command -v eza >/dev/null 2>&1; then
    alias ls='eza --icons --group-directories-first'
    alias ll='eza -lh --icons --group-directories-first --git'
    alias la='eza -lah --icons --group-directories-first --git'
    alias lt='eza --tree --level=2 --icons --group-directories-first'
else
    alias ls='ls --color=auto'
    alias ll='ls -lh --color=auto'
    alias la='ls -lah --color=auto'
fi

if command -v bat >/dev/null 2>&1; then
    alias cat='bat --paging=never --style=plain'
    alias catp='bat'
fi

# yt-dlp quick aliases
alias yt='yt-dlp'
alias yta='yt-dlp -x --audio-format mp3 --audio-quality 0 -o "$HOME/Music/%(title).120B.%(ext)s"'
alias yt1080='yt-dlp -f "bestvideo[height<=1080][ext=mp4]+bestaudio[ext=m4a]/best[height<=1080]"'

# Fallback prompt & fastfetch greeting
PS1='[\u@\h \W]\$ '
command -v fastfetch >/dev/null 2>&1 && fastfetch

# Fuzzy history (Ctrl+R), files (Ctrl+T), and dirs (Alt+C)
command -v fzf >/dev/null 2>&1 && eval "$(fzf --bash)"

# Smart directory jumping (z / zi)
command -v zoxide >/dev/null 2>&1 && eval "$(zoxide init bash)"

# Chrysalis Starship prompt
command -v starship >/dev/null 2>&1 && eval "$(starship init bash)"

# Attach ble.sh at the very end so prompt & keybindings integrate cleanly
[[ ! ${BLE_VERSION-} ]] || ble-attach
