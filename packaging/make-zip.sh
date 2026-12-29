#!/usr/bin/env bash
# 配布用の zip を作り、そのパスを表示する(DESIGN §6.5)。
# 使い方: packaging/make-zip.sh <SimplePanner.vst3 フォルダー> <出力先>
set -euo pipefail
bundle=${1:?.vst3 フォルダーを指定する}
out=${2:?出力先を指定する}
here=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$here")
name=SimplePanner
version=$(bash "$here/version.sh")

if [ ! -f "$bundle/Contents/x86_64-win/$name.vst3" ]; then
  echo "プラグイン本体が無い: $bundle" >&2
  exit 1
fi
# SDK の既定では VST ロゴの ico が付く。ロゴを配らないための確認
if ! cmp -s "$bundle/PlugIn.ico" "$repo/plugin/resource/plugin.ico"; then
  echo "PlugIn.ico が自前のアイコンではない(SMTG_PACKAGE_ICON_PATH を確かめる): $bundle" >&2
  exit 1
fi

stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp -r "$bundle" "$stage/$name.vst3"
cp "$repo/LICENSE" "$stage/LICENSE.txt"
cp "$repo/THIRD-PARTY-NOTICES.txt" "$stage/"
sed "s/@VERSION@/$version/g" "$here/README.txt" > "$stage/README.txt"

mkdir -p "$out"
out=$(cd "$out" && pwd)
zip=$out/$name-$version-win64.zip
rm -f "$zip"
# zip コマンドは Windows の Git Bash に無いので、cmake で作る
(cd "$stage" && cmake -E tar cf "$name.zip" --format=zip \
  "$name.vst3" README.txt LICENSE.txt THIRD-PARTY-NOTICES.txt)
mv "$stage/$name.zip" "$zip"
echo "$zip"
