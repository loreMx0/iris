package main

import (
	"fmt"
	"os"
	"strings"
	"time"

	"github.com/vyrx-dev/tarang"
	"github.com/vyrx-dev/tarang/effects"
)

func main() {
	mode := "splash"
	if len(os.Args) > 1 {
		mode = os.Args[1]
	}

	switch mode {
	case "splash":
		banner := strings.Join([]string{
			"╔═══════════════════════════════════════════════════════╗",
			"║   ███████╗ ██████╗██╗     ███████╗██████╗  █████╗     ║",
			"║   ██╔════╝██╔════╝██║     ██╔════╝██╔══██╗██╔══██╗    ║",
			"║   ███████╗██║     ██║     █████╗  ██████╔╝███████║    ║",
			"║   ╚════██║██║     ██║     ██╔══╝  ██╔══██╗██╔══██║    ║",
			"║   ███████║╚██████╗███████╗███████╗██║  ██║██║  ██║    ║",
			"║   ╚══════╝ ╚═════╝╚══════╝╚══════╝╚═╝  ╚═╝╚═╝  ╚═╝    ║",
			"║          AD-FREE YT MUSIC · WALLPAPER SYNC            ║",
			"╚═══════════════════════════════════════════════════════╝",
		}, "\n")
		runAnim(banner, effects.Beams(), 24, 550*time.Millisecond)

	default:
		text := strings.Join(os.Args[1:], " ")
		runInline(text, effects.Sweep(), 24, 400*time.Millisecond)
	}
}

func runAnim(text string, fx tarang.Effect, fps int, maxDur time.Duration) {
	step := time.Second / time.Duration(fps)
	p := tarang.New(text, fx, tarang.FromEnv())
	start := time.Now()
	fmt.Print("\033[?25l\033[2J\033[H")
	defer fmt.Print("\033[?25h")

	for !p.Done() && time.Since(start) < maxDur {
		fmt.Printf("\033[3;5H%s", strings.ReplaceAll(p.View(), "\n", "\n\033[4C"))
		time.Sleep(step)
		p.Advance(step)
	}
	time.Sleep(100 * time.Millisecond)
}

func runInline(text string, fx tarang.Effect, fps int, maxDur time.Duration) {
	step := time.Second / time.Duration(fps)
	p := tarang.New(text, fx, tarang.FromEnv())
	start := time.Now()
	for !p.Done() && time.Since(start) < maxDur {
		fmt.Printf("\r%s", p.View())
		time.Sleep(step)
		p.Advance(step)
	}
	fmt.Println()
}
