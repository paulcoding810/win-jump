# WinJump

Hotkey-driven app and window switcher for macOS.

## Install

```bash
make install      # copies bin/winjump to ~/.local/bin (override with PREFIX=...)
winjump install   # writes a launchd agent that runs this binary
winjump trust     # grant Accessibility (repeat after every binary update)
winjump start
```

`winjump install` records the path of the binary you run it with. Install a copy rather than a symlink to `bin/winjump`, or every rebuild will replace the daemon's binary and silently revoke its Accessibility permission. Make sure `~/.local/bin` is on your `PATH`.

<!-- Or via Homebrew (after tap setup):
```bash
brew install yourusername/winjump/winjump
``` -->

## Usage

- `ctrl+option+key` - switch to the app bound to `key`
  - if the app isn't running, it is launched
  - if it's already frontmost, pressing again cycles through its windows
- `ctrl+option+back` - switch to the previous app (back key defaults to `-`)

## Config

Edit `~/.winjumprc` (or run `winjump edit`, which reloads it afterwards):

```
back = -                 # previous-app key: a-z or -
modifier = ctrl+option   # trigger chord: ctrl, option, cmd, shift joined by +
debug = false            # true logs every hotkey press

[keymap]
a = com.apple.Safari
c = "com.google.Chrome"  # quotes are optional
k = Calculator           # an installed app's name works too
```

- Keys in `[keymap]` are single letters, case-insensitive. Each key can be bound once.
- `modifier` must include at least one of `ctrl`, `option` or `cmd`, and is matched exactly: with `ctrl+option`, Ctrl+Option+Shift+key does nothing.
- `#` starts a comment.
- A binding whose letter is the back key is ignored.

Run `winjump check` after editing. It lists every ignored line with the reason and flags apps that aren't installed.

### Finding bundle IDs

```bash
winjump apps              # running apps
winjump apps --installed  # installed apps
winjump apps chrome       # search installed apps by name or bundle ID
```

## Commands

| Command | |
|---|---|
| `install` / `uninstall` | Add or remove the launchd agent |
| `start` / `stop` | Start or stop the daemon via launchd |
| `reload` | Reload `~/.winjumprc` in place (keeps previous-app history) |
| `status` | Show bindings, or explain why the daemon isn't running |
| `check` | Check permissions, config and daemon; exits 1 on problems |
| `trust` | Open Accessibility settings to re-grant permission |
| `edit` | Edit `~/.winjumprc` |
| `apps [-i] [name]` | List running or installed apps and their bundle IDs |
| `daemon` | Run in the foreground (what launchd runs) |
| `version`, `help` | |

## Logs

- `~/Library/Application Support/winjump/winjump.log` holds daemon events and errors. It is readable only by you and rotates to `winjump.log.1` at 1 MB. Keystrokes are never logged.
- `~/Library/Application Support/winjump/launchd.log` holds the daemon's stdout and stderr.

## Build

```bash
make                # build bin/winjump
make install        # build and copy to ~/.local/bin (PREFIX=/usr/local to change)
```

## License

MIT
