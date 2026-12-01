#!/bin/sh
# Prints the newest released version in CHANGELOG.md, or its notes.
# usage: scripts/changelog.sh version|notes [file]
set -eu

command="${1:-}"
file="${2:-CHANGELOG.md}"

case "$command" in
version | notes) ;;
*)
  echo "usage: scripts/changelog.sh version|notes [file]" >&2
  exit 2
  ;;
esac

awk -v command="$command" '
  /^## \[[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?\]( - [0-9]{4}-[0-9]{2}-[0-9]{2})?[[:space:]]*$/ {
    if (found) exit
    found = 1
    if (command == "version") {
      sub(/^## \[/, ""); sub(/\].*/, ""); print; exit
    }
    next
  }
  /^## \[/ { if (found) exit; next }
  found && command == "notes" { lines[++n] = $0 }
  END {
    if (!found) { print "no released version found" > "/dev/stderr"; exit 1 }
    first = 1; while (first <= n && lines[first] ~ /^[[:space:]]*$/) first++
    last = n;  while (last >= first && lines[last] ~ /^[[:space:]]*$/) last--
    for (i = first; i <= last; i++) print lines[i]
  }
' "$file"
