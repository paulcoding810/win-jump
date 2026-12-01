#!/bin/sh
# Prints the Homebrew formula for a released version.
# usage: scripts/homebrew-formula.sh <version> <sha256>
set -eu

version="${1:-}"
sha256="${2:-}"
echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || {
  echo "bad version: $version" >&2
  exit 1
}
echo "$sha256" | grep -Eq '^[0-9a-f]{64}$' || {
  echo "bad sha256: $sha256" >&2
  exit 1
}

cat <<RUBY
class Winjump < Formula
  desc "Jump to macOS apps and cycle their windows with a hotkey"
  homepage "https://github.com/paulcoding810/win-jump"
  url "https://github.com/paulcoding810/win-jump/releases/download/v${version}/winjump-${version}-macos.tar.gz"
  sha256 "${sha256}"
  license "MIT"

  depends_on :macos

  def install
    bin.install "winjump"
  end

  def caveats
    <<~EOS
      Start the daemon at login:
        winjump install && winjump start

      After 'brew upgrade winjump', restart it:
        winjump stop && winjump start
      Window cycling needs Accessibility; re-grant it after upgrades with
        winjump trust
    EOS
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/winjump version")
  end
end
RUBY
