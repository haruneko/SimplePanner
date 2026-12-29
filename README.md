# SimplePanner

[English](#english)

ステレオイメージとハース効果を精密にコントロールするVST3プラグイン

![SimplePanner の画面](docs/images/screen.png)

SimplePannerは、ステレオ入力信号の各チャンネル(L/R)を独立して制御できるVST3オーディオプラグインです。パンニング、ゲイン調整、遅延を組み合わせることで、ステレオイメージの精密なコントロールとハース効果による定位調整を実現します。

このソフトウェアは As-Is で提供されるものです。不具合などがあったら言ってくれたら直すかもしれませんが、
Claude などの AI を買ってソースコードからお直しいただいた方が確実かと思われます。

AI に直してもらうときは、先に [docs/CONCEPT.md](docs/CONCEPT.md) と [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を読ませてください。話が早いです。

## English

SimplePanner is a free, open source (MIT) VST3 effect for 64-bit Windows. It gives you precise control over the stereo image and the Haas effect by treating the left and right inputs as two separate sounds, each with its own pan, gain and delay.

- **Install:** download the zip from [Releases](https://github.com/haruneko/SimplePanner/releases), close your DAW, and copy the whole `SimplePanner.vst3` folder to `C:\Program Files\Common Files\VST3\`. Use it on a stereo track.
- **Settings:** for each input, pan (equal power, -3 dB at the center), gain (-60 dB, which is silence, to +6 dB) and delay (0 to 100 ms); plus master gain and a link switch for the two gains.
- **By default** the sound passes through unchanged. The delay is an intended effect, so it is not reported to the host as latency.
- **Tested in:** an earlier build worked in ABILITY. This version has not been tested in a DAW yet, but it passes its automated tests and the VST3 SDK validator.

The software is provided as-is. If you find a bug, tell me and I might fix it, but getting an AI such as Claude and having it fix the source code is probably the surer way.

## 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW(整備前の版は ABILITY で動作を確認しています。この版の DAW での確認はまだですが、自動テストと VST3 SDK の validator には合格しています)

## 入れ方

1. [Releases](https://github.com/haruneko/SimplePanner/releases) から `SimplePanner-<版>-win64.zip` を取って展開します。
2. DAW を終了し、中の `SimplePanner.vst3` を**フォルダーごと** `C:\Program Files\Common Files\VST3\` へコピーします。
3. DAW を起動します。一覧に出ないときは、DAW でプラグインを再検索してください。

外すときは、コピーしたフォルダーを削除します。

## 使い方

ステレオのトラックに挿します。初期状態では入力信号がそのまま出力されます。

| 名前 | 範囲 | 働き |
|---|---|---|
| Left / Right Pan | L100 〜 C 〜 R100 | 左右それぞれの入力をどこに置くか。等パワーで、中央は -3 dB |
| Left / Right Gain | -60 dB(無音)〜 +6 dB | 左右それぞれの入力の音量 |
| Left / Right Delay | 0 〜 100 ms | 左右それぞれの入力の遅延 |
| Master Gain | -60 dB(無音)〜 +6 dB | 全体の音量 |
| Link L/R Gain | ON / OFF | ON の間、画面で片方のゲインを動かすと両方が同じ値になる |

- **ワイドなステレオイメージ**: 左入力を L100、右入力を R100 に配置(初期状態)
- **LRスワップ**: 左入力を R100、右入力を L100 に配置
- **ハース効果**: 片方のチャンネルを 10〜30 ms 遅延させて定位を調整
- **モノラル化**: 両チャンネルを C に配置

つまみは円を描くようにドラッグします。Shift を押しながらつかむと細かく動かせ(つまみは縦横のドラッグになります)、ダブルクリックか Ctrl + クリックで初期値に戻ります。ホイールでも動かせます(Shift を押しながらなら細かく)。左右の区画の丸いつまみは、左がゲイン、右が遅延です。

- Link は画面での操作だけに効きます。オートメーションは、書いた側だけが動きます。
- 遅延は狙った効果なので、プラグインの遅れとしては DAW に報告しません。
- 鳴っている間に遅延を動かすと、プチッということがあります。

## ビルド

### 音の中核とテスト(Linux / WSL)

C++17 のコンパイラと CMake 3.25 以上が必要です。VST3 SDK は要りません(GoogleTest は CMake が取ってきます)。

```sh
cmake -S . -B build -DPANNER_SANITIZE=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### プラグイン(WSL から)

Windows 側に Visual Studio 2022(C++ によるデスクトップ開発)が必要です。

```sh
tools/build-win.sh
```

SDK の取得、ビルド、中核と接続部のテスト、validator までを行い、最後にプラグインの場所を表示します。

### プラグイン(Windows の Git Bash から)

こちらも Visual Studio 2022(C++ によるデスクトップ開発)が必要です。同梱の CMake は PATH に入らないので、最初の行で通します(Community 版の標準の場所。別の版や場所なら読み替えてください)。

```sh
export PATH="$PATH:/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"
tools/fetch-sdk.sh ../vst3sdk
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 \
  -DVST3_SDK_DIR="$(cygpath -m "$PWD/../vst3sdk")" -DCMAKE_DISABLE_FIND_PACKAGE_EXPAT=ON
cmake --build build --config Release --parallel --target SimplePanner panner_core_tests validator
```

プラグインは `build/VST3/Release/SimplePanner.vst3` にできます。

### 公開の手順

`CMakeLists.txt` の版を上げてコミットし、同じ版のタグ(例: 版が `1.0.0` なら `v1.0.0`)を push すると、GitHub Actions が zip を作って Releases に載せます。

## ライセンス

[MIT](LICENSE)。使っているライブラリのライセンスは [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) にあります。

VST は Steinberg Media Technologies GmbH の商標です。
