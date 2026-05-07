# WinJump

Hotkey-driven window switcher for macOS.

## Install

```bash
make && sudo cp bin/winjump /usr/local/bin/
winjump install
winjump start
```

<!-- Or via Homebrew (after tap setup):
```bash
brew install yourusername/winjump/winjump
``` -->

## Config

Edit `~/.winjumprc`:

```
a = com.apple.Safari
c = com.google.Chrome
t = com.apple.Terminal
```

## Usage

- `ctrl+option+key` - Switch to app
- `ctrl+option+-` - Switch to previous app
- `winjump help` - Show usage

## Build

```bash
make
```

## License

MIT
