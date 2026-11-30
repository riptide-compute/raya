#!/bin/sh
# Raya installer for macOS and Linux:  curl -fsSL https://riptidecompute.com/raya/install.sh | sh
# Installs the latest release (or RAYA_VERSION) into ~/.raya and adds ~/.raya/bin to your PATH.
set -eu
repo="riptide-compute/raya"
dest="${RAYA_HOME:-$HOME/.raya}"
os=$(uname -s | tr '[:upper:]' '[:lower:]'); arch=$(uname -m)
case "$os" in darwin) os=macos ;; linux) ;; *) echo "raya: no build for $os yet (Windows: see https://riptidecompute.com/raya)" >&2; exit 1 ;; esac
case "$arch" in arm64|aarch64) arch=arm64 ;; x86_64|amd64) arch=x64 ;; *) echo "raya: no build for $arch yet" >&2; exit 1 ;; esac
# Release tags are v<version> (raya-<version> before 0.4.0); the zips are raya-<version>-<os>-<arch>.zip either way.
api="https://api.github.com/repos/$repo/releases"
if [ -n "${RAYA_VERSION:-}" ]; then
  ver=${RAYA_VERSION#v}; ver=${ver#raya-}; tag=""
  for t in "v$ver" "raya-$ver"; do curl -fsSL -o /dev/null "$api/tags/$t" 2>/dev/null && { tag=$t; break; }; done
else
  tag=$(curl -fsSL "$api/latest" | sed -n 's/.*"tag_name": *"\([^"]*\)".*/\1/p' | head -n1)
  ver=${tag#v}; ver=${ver#raya-}
fi
[ -n "$tag" ] || { echo "raya: couldn't find a release${RAYA_VERSION:+ $RAYA_VERSION}" >&2; exit 1; }
asset="raya-$ver-$os-$arch.zip"; base="https://github.com/$repo/releases/download/$tag"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
echo "Downloading $asset"
curl -fSL --progress-bar "$base/$asset" -o "$tmp/$asset" || { echo "raya: no $os-$arch build in $tag yet" >&2; exit 1; }
curl -fsSL "$base/SHA256SUMS" -o "$tmp/SHA256SUMS"
want=$(grep " $asset\$" "$tmp/SHA256SUMS" | cut -d' ' -f1)
got=$( (command -v sha256sum >/dev/null && sha256sum "$tmp/$asset" || shasum -a 256 "$tmp/$asset") | cut -d' ' -f1)
[ -n "$want" ] && [ "$want" = "$got" ] || { echo "raya: checksum mismatch for $asset" >&2; exit 1; }
rm -rf "$dest.new" && mkdir -p "$dest.new" && (cd "$dest.new" && unzip -q "$tmp/$asset")
# the SDK folder in the zip: raya-sdk (0.4.0 on); older releases used another name
sdkdir=$(cd "$dest.new" && ls -d */ | head -n1); sdkdir=${sdkdir%/}
[ -n "$sdkdir" ] && [ -x "$dest.new/$sdkdir/bin/raya" ] || { echo "raya: unexpected layout in $asset" >&2; exit 1; }
rm -rf "$dest" && mv "$dest.new/$sdkdir" "$dest" && rm -rf "$dest.new"
"$dest/bin/raya" --version
case ":$PATH:" in *":$dest/bin:"*) ;; *)
  for rc in "$HOME/.zshrc" "$HOME/.bashrc"; do
    [ -f "$rc" ] || [ "$rc" = "$HOME/.zshrc" ] || continue
    grep -q '.raya/bin' "$rc" 2>/dev/null || printf '\nexport PATH="%s/bin:$PATH"\n' "$dest" >> "$rc"
  done
  echo "Added $dest/bin to your PATH. Open a new terminal, or run: export PATH=\"$dest/bin:\$PATH\"" ;;
esac
echo "Raya is installed. Try: raya create hello && cd hello && raya run"
