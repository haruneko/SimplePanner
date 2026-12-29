#!/usr/bin/env bash
# CMakeLists.txt の版を表示する。タグを渡すと v<版> と一致するか確かめ、違えば失敗する。
# 使い方: packaging/version.sh [タグ]
set -euo pipefail
repo=${PANNER_REPO:-$(cd "$(dirname "$0")/.." && pwd)}
version=$(sed -nE 's/^project\(.*[[:space:]]VERSION[[:space:]]+([0-9]+(\.[0-9]+)*).*/\1/p' "$repo/CMakeLists.txt")
if [ -z "$version" ]; then
  echo "CMakeLists.txt に版が見つからない" >&2
  exit 1
fi
if [ $# -gt 0 ] && [ "$1" != "v$version" ]; then
  echo "タグ $1 が CMake の版 $version と一致しない" >&2
  exit 1
fi
echo "$version"
