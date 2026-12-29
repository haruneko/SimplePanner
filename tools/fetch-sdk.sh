#!/usr/bin/env bash
# sdk.lock のコミットの VST3 SDK を取得する。取得済みで一致していれば何もしない。
# 使い方: tools/fetch-sdk.sh <置き場所>
set -euo pipefail
dest=${1:?置き場所を指定する}
source "$(dirname "$0")/sdk.lock"
modules=(base cmake pluginterfaces public.sdk vstgui4)

if [ -f "$dest/.spn-complete" ] && [ "$(cat "$dest/.spn-complete")" = "$SDK_COMMIT" ]; then
  exit 0
fi
mkdir -p "$dest"
cd "$dest"
[ -d .git ] || git init -q
git config core.fileMode false
git config core.autocrlf false
git fetch -q --depth 1 "$SDK_URL" "$SDK_COMMIT"
git checkout -q --detach "$SDK_COMMIT"
# .gitmodules は相対 URL なので、基準になる origin を置く
git remote get-url origin >/dev/null 2>&1 || git remote add origin "$SDK_URL"
git -c core.autocrlf=false -c core.fileMode=false submodule update -q --init --depth 1 --jobs 5 "${modules[@]}"
[ "$(git rev-parse HEAD)" = "$SDK_COMMIT" ]
echo "$SDK_COMMIT" > .spn-complete
echo "SDK を取得: $SDK_COMMIT"
