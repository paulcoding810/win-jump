# Changelog

All notable changes to this project are documented here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

A release is made by adding a section for the new version below and pushing to `main`. The newest version here is the version the binary reports.

## [Unreleased]

## [0.2.1] - 2026-12-02

### Changed

- `winjump start` now sets up the launchd agent itself, so `winjump install` is no longer needed. If the agent points at another binary (say, after switching to Homebrew), `start` repoints it and says so.
- `winjump status` now covers what `check` did: why the daemon isn't running, each binding's app lookup, hotkeys another app owns, and config problems. It exits 1 on problems.
- `winjump edit` shows config problems after you save.
- Running `winjump` with no command prints help instead of starting a foreground daemon; use `winjump run`.
- Building from source no longer has `make install`; install with Homebrew, or run `./bin/winjump start`.

### Added

- `winjump restart`, for use after `brew upgrade winjump`.

### Removed

- `winjump reload`: the config reloads automatically when saved.
- `winjump check` and `winjump install` still work for now but are no longer listed; use `status` and `start`.

## [0.2.0] - 2026-12-02

### Security

- Keystrokes are no longer logged. Earlier versions wrote every key press to `~/Library/Application Support/winjump/winjump.log`, readable by other users. Delete it after upgrading: `rm ~/Library/Application\ Support/winjump/winjump.log*`.
- The log is now readable only by you, timestamped, and rotated at 1 MB. `debug = true` logs hotkey presses.

### Added

- Install with Homebrew: `brew install paulcoding810/tap/winjump`.
- `modifier = ...` sets the trigger chord (any of ctrl, option, cmd, shift). The chord is matched exactly.
- Bind an app by name (`k = Calculator`) as well as by bundle ID.
- `winjump apps --installed` and `winjump apps <name>` find bundle IDs of apps that aren't running.
- `winjump status --json`.
- The config reloads automatically when saved. `reload` no longer restarts the daemon, so the previous-app history survives.

### Changed

- Hotkeys are registered with the system instead of an event tap. They work without Accessibility or Input Monitoring, follow the keyboard layout (AZERTY, Dvorak), and WinJump never sees other keystrokes. Accessibility is needed only for cycling an app's windows.
- The daemon no longer polls; it uses no CPU when idle.
- `winjump install` records the binary it runs from (Homebrew's stable `opt` path when installed by Homebrew), and `make install` copies to `~/.local/bin` without `sudo`.

### Fixed

- `winjump check` reports every ignored or broken config line with the reason, apps that aren't installed, and hotkeys another app already owns. It exits 1 on problems.
- `start`, `stop`, `reload` and `status` report launchd failures and explain why the daemon isn't running, instead of printing success.
- A `back` value the keyboard can't send (`"-"`, `;`, `1`) is rejected instead of silently disabling "previous app", and a letter used as the back key no longer hides that letter's app binding without a warning.
- `[keymap]` is matched case-insensitively, and duplicate keys are reported.
- `winjump version` reports the released version.
- Long `status` output is no longer cut off.

## [0.1.0] - 2026-05-07

- Initial version, not published as a release: jump to apps with Ctrl+Option+key, cycle windows, switch to the previous app, launchd agent.
