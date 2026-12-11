#!/bin/zsh -f
set -eu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
fail() { print -u2 -- "$1"; exit 1; }
[[ $(sysctl -n hw.optional.arm64) == 1 ]] || fail '需要 Apple Silicon。'
app='/Applications/Microsoft Edge.app'
bundle="$app/Contents/Frameworks/Microsoft Edge Framework.framework/Versions/Current/Helpers/EdgeUpdater.app"
launcher="$bundle/Contents/Helpers/launcher"
source_bin="${0:A:h}/EdgeUpdater"
[[ -x "$launcher" ]] || fail '未找到已安装的 Edge 内置启动器，请先安装 Edge 稳定版。'
ver=$(plutil -extract CFBundleShortVersionString raw "$bundle/Contents/Info.plist")
base="$HOME/Library/Application Support/Microsoft"
root="$base/EdgeUpdater"
rel=EdgeUpdater.app/Contents
umask 022
: "${HOME:?}"
mkdir -p "$base"
stage=$(mktemp -d "$base/.mini-stage.XXXXXXXX")
mkdir -p "$stage/$ver/$rel/"{MacOS,Helpers}
install -m 755 "$source_bin" "$stage/$ver/$rel/MacOS/EdgeUpdater"
ln -s "$launcher" "$stage/$ver/$rel/Helpers/launcher"
ln -s "$ver" "$stage/Current"
printf '%s\n' '{"active_version":"999.0.0.0"}' > "$stage/prefs.json"
if [[ -e "$root" || -L "$root" ]]; then find -P "$root" -xdev -depth -delete; fi
mv "$stage" "$root"
print '已部署 999.0.0.0，现在可以打开 Edge。'
