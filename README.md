# WinJump

Hotkey-driven app and window switcher for macOS.

## Install

With Homebrew:

```bash
brew install paulcoding810/tap/winjump
winjump install && winjump start
```

After `brew upgrade winjump`, run `winjump stop && winjump start`.

From source:

```bash
make install      # copies bin/winjump to ~/.local/bin (override with PREFIX=...)
winjump install   # writes a launchd agent that runs this binary
winjump start
winjump trust     # optional: grant Accessibility, needed only for window cycling
```

Hotkeys are registered with the system (`RegisterEventHotKey`), so they work without Accessibility or Input Monitoring, and WinJump never sees your other keystrokes.

`winjump install` records the path of the binary you run it with. Install a copy rather than a symlink to `bin/winjump`, or every rebuild will replace the daemon's binary and silently revoke its Accessibility permission. Make sure `~/.local/bin` is on your `PATH`.

## Usage

- `ctrl+option+key` - switch to the app bound to `key`
  - if the app isn't running, it is launched
  - if it's already frontmost, pressing again cycles through its windows (needs Accessibility)
- `ctrl+option+back` - switch to the previous app (back key defaults to `-`)

Keys follow your keyboard layout: on AZERTY, `a` is the key labelled A. Switching layouts re-registers the hotkeys.

## Config

Edit `~/.winjumprc` (or run `winjump edit`). The daemon reloads it whenever it's saved:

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
- `modifier` must include at least one of `ctrl`, `option` or `cmd`, and is matched exactly: with `ctrl+option`, Ctrl+Option+Shift+key does nothing. If another app already owns a chord, `status` and `check` list the keys that couldn't be registered.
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
| `reload` | Reload `~/.winjumprc` now (saving it also reloads) |
| `status [--json]` | Show bindings, or explain why the daemon isn't running |
| `check` | Check permissions, config and daemon; exits 1 on problems |
| `trust` | Open Accessibility settings (needed for window cycling) |
| `edit` | Edit `~/.winjumprc` |
| `apps [-i] [name]` | List running or installed apps and their bundle IDs |
| `daemon` | Run in the foreground (what launchd runs) |
| `version`, `help` | |

## Logs

- `~/Library/Application Support/winjump/winjump.log` holds daemon events and errors. It is readable only by you and rotates to `winjump.log.1` at 1 MB. Keystrokes are never logged.
- `~/Library/Application Support/winjump/launchd.log` holds the daemon's stdout and stderr.

## Development

```bash
make                 # build bin/winjump (incremental)
make test            # config parser tests
make debug           # clean -O0 -g build with ASan + UBSan (SANITIZE=undefined for UBSan only)
make compdb          # compile_commands.json for clangd
make universal       # arm64 + x86_64 release binary
make WERROR=1        # warnings as errors, as CI does
make install         # copy to ~/.local/bin (PREFIX=/usr/local to change)
```

### Keeping Accessibility across rebuilds

macOS ties the Accessibility grant to the binary's code signature. Ad-hoc signatures change with every build, so the grant is lost after each `make install`. To avoid that, create a stable local signing identity once:

```bash
scripts/create-signing-cert.sh   # creates 'winjump-dev' in your login keychain
make clean install && winjump trust
```

From then on, `make` signs with `winjump-dev` (override with `SIGN_ID=...`) and the grant survives rebuilds.

## License

MIT
