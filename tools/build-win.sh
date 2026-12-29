#!/usr/bin/env bash
# WSL から Windows 側の Visual Studio でビルドし、中核と接続部のテスト、validator を走らせる。
# ソースを Windows のローカルディスクへ写してからビルドする。
# 使い方: tools/build-win.sh [Debug|Release]    作業場所は PANNER_WIN_WORK で変えられる
set -euo pipefail
config=${1:-Release}
repo=$(cd "$(dirname "$0")/.." && pwd)

if [ -z "${PANNER_WIN_WORK:-}" ]; then
  profile=$(cd /mnt/c && cmd.exe /c 'echo %USERPROFILE%' 2>/dev/null | tr -d '\r')
  PANNER_WIN_WORK=$(wslpath -u "$profile")/panner-work
fi
work=$PANNER_WIN_WORK
mkdir -p "$work/src"

vswhere="/mnt/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
vs=$(wslpath -u "$("$vswhere" -latest -property installationPath | tr -d '\r')")
cmake="$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"

# 写しは使い捨て。更新時刻を保つので、変えたファイルだけが再ビルドされる
rsync -rt --delete --exclude=/.git --exclude='/build*' "$repo/" "$work/src/"
"$repo/tools/fetch-sdk.sh" "$work/vst3sdk"

cd "$work"
win=$(wslpath -m "$work")
export VSLANG=1033 WSLENV="${WSLENV:-}:VSLANG"
"$cmake" -S "$win/src" -B "$win/build" -G "Visual Studio 17 2022" -A x64 \
  "-DVST3_SDK_DIR=$win/vst3sdk" > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
"$cmake" --build "$win/build" --config "$config" --parallel 4 \
  --target SimplePanner panner_core_tests panner_plugin_tests validator -- /nologo /v:minimal /p:CL_MPCount=2 \
  2>&1 | tee build.log

"$(find build/core -path "*/$config/panner_core_tests.exe")"
"$(find build -path "*/$config/panner_plugin_tests.exe" -print -quit)"
plugin=$(find build -path "*/VST3/$config/SimplePanner.vst3" -type d -print -quit)
validator=$(find build -path "*/$config/validator.exe" -print -quit)
"$validator" "$(wslpath -m "$work/$plugin")" > validator.log 2>&1 || { tail -40 validator.log; exit 1; }
grep 'Result:' validator.log
echo "プラグイン: $work/$plugin"
