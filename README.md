# WinJump

Hotkey-driven app and window switcher for macOS.

## Install

```bash
brew install paulcoding810/tap/winjump
winjump start     # starts now and at login
winjump trust     # optional: Accessibility, needed only for window cycling
```

After `brew upgrade winjump`, run `winjump restart`.

Hotkeys are registered with the system (`RegisterEventHotKey`), so they work without Accessibility or Input Monitoring, and WinJump never sees your other keystrokes.

To run a build from source instead, see [Development](#development).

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
- `modifier` must include at least one of `ctrl`, `option` or `cmd`, and is matched exactly: with `ctrl+option`, Ctrl+Option+Shift+key does nothing. If another app already owns a chord, `status` lists the keys that couldn't be registered.
- `#` starts a comment.
- A binding whose letter is the back key is ignored.

`winjump edit` and `winjump status` list every ignored line with the reason and flag apps that aren't installed.

### Finding bundle IDs

```bash
winjump apps              # running apps
winjump apps --installed  # installed apps
winjump apps chrome       # search installed apps by name or bundle ID
```

## Commands

| Command | |
|---|---|
| `start` | Start now and at login; sets up the launchd agent for this binary |
| `stop` / `restart` | Stop, or restart (after `brew upgrade`) |
| `status [--json]` | Daemon state (or why it isn't running), bindings, hotkey conflicts and config problems; exits 1 on problems |
| `edit` | Edit `~/.winjumprc`, then show any problems |
| `apps [-i] [name]` | List running or installed apps and their bundle IDs |
| `trust` | Open Accessibility settings (needed for window cycling) |
| `uninstall` | Stop and remove the launchd agent (keeps the config) |
| `run` | Run in the foreground |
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
```

To try a build, stop the installed daemon and run yours in the foreground:

```bash
winjump stop
./bin/winjump run         # Ctrl+C to quit
winjump start             # back to the installed one
```

`./bin/winjump start` instead points the launchd agent at your build.

### Keeping Accessibility across rebuilds

macOS ties the Accessibility grant to the binary's code signature. Ad-hoc signatures change with every build, so the grant is lost after each rebuild. To avoid that, create a stable local signing identity once:

```bash
scripts/create-signing-cert.sh   # creates 'winjump-dev' in your login keychain
make clean all && winjump trust
```

From then on, `make` signs with `winjump-dev` (override with `SIGN_ID=...`) and the grant survives rebuilds.

## License

MIT
