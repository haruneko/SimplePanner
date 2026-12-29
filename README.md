# SimplePanner

[English](#english)

左右それぞれの音量、定位、ショートディレイを決められる、シンプルな VSTfx です。
左右のハース効果とかを含めて、簡単に操作する方法がないので作りました。

![SimplePanner の画面](docs/images/screen.png)

**説明書: https://shurabap.channel/w/simplepanner/**

このソフトウェアは As-Is で提供されるものです。不具合などがあったら言ってくれたら直すかもしれませんが、
Claude などの AI を買ってソースコードからお直しいただいた方が確実かと思われます。

AI に直してもらうときは、先に [docs/CONCEPT.md](docs/CONCEPT.md) と [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) を読ませてください。話が早いです。

## English

SimplePanner is a free, open source (MIT) VST3 effect for 64-bit Windows. It sets the volume, pan and short delay of the left and right channels separately, so you can create the Haas effect by turning a single knob.

- **If you have v1.0.0:** this is a different plug-in, rebuilt from scratch under the same name. Installing it to the same place replaces v1.0.0, and projects that use v1.0.0 will not work with this version.
- **Install:** download the zip from [Releases](https://github.com/haruneko/SimplePanner/releases) and extract it, close your DAW, delete any older `SimplePanner.vst3`, and copy the whole `SimplePanner.vst3` folder to `C:\Program Files\Common Files\VST3\`.
- **Settings:** for each channel, Gain (silence to +6 dB), Pan (L100 to R100) and Delay (0 to 50 ms). With the default settings the sound is unchanged.
- **Controls:** drag or use the mouse wheel to change a value (hold Shift for fine adjustment), double-click to reset, right-click to type a value.
- **Mono tracks:** the upper row (left channel) and the lower row (right channel) receive the same sound.
- **Tested in:** ABILITY 6.

The software is provided as-is. If you find a bug, tell me and I might fix it, but getting an AI such as Claude and having it fix the source code is probably the surer way.

## 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW(ABILITY 6 で動作を確認しています)

## v1.0.0 を入れている方へ

名前は同じですが、中身は作り直した別のプラグインです。同じ場所に入れると v1.0.0 のファイルが置き換わり、v1.0.0 を使った曲はこの版では開けません。

## 入れ方

1. [Releases](https://github.com/haruneko/SimplePanner/releases) から `SimplePanner-<版>-win64.zip` を取って展開します。
2. DAW を終了し、古い `SimplePanner.vst3` があれば削除します。
3. 中の `SimplePanner.vst3` を**フォルダーごと** `C:\Program Files\Common Files\VST3\` へコピーします。
4. DAW を起動します。一覧に出ないときは、DAW でプラグインを再検索してください。

外すときは、コピーしたフォルダーを削除します。

## 使い方

上の段が左の音、下の段が右の音です。段ごとに 3 つを決めます。初期状態では音は変わりません。

| 部品 | 決めること | 範囲 |
|---|---|---|
| Gain | 音量 | -60(無音)〜 +6 dB |
| Pan | 定位 | L100 〜 C 〜 R100 |
| Delay | ショートディレイ | 0 〜 50 ms |

- ハース効果は、初期状態から片方の Delay を回すだけです。
- モノラルのトラックでは、上下の段に同じ音が入ります。
- 左右に同じ音が入っている時に両方の Pan を中央に置くと、音が約 3 dB 大きくなります。気になる時は Gain で下げてください。
- Delay を動かしている間は、テープの速さを変えた時のように音程が少し動きます。止めれば戻ります。

| 操作 | 動き |
|---|---|
| ドラッグ、ホイール | 値を変える。Shift を押しながらだと細かく動く |
| ダブルクリック | 初期値に戻す |
| 右クリック | 数値を入力する。Enter で確定、Esc で取り消し |

## ビルド

### 音の中核とテスト(Linux / WSL)

C++17 のコンパイラと CMake 3.25 以上が必要です。VST3 SDK は要りません。

```sh
cmake -S . -B build -DSPN_SANITIZE=ON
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
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVST3_SDK_DIR="$(cygpath -m "$PWD/../vst3sdk")"
cmake --build build --config Release --parallel --target SimplePanner spn_core_tests spn_plugin_tests validator
```

プラグインは `build/VST3/Release/SimplePanner.vst3` にできます。

### 公開の手順

`CMakeLists.txt` の版を上げてコミットし、同じ版のタグ(例: 版が `2.0.0` なら `v2.0.0`)を push すると、GitHub Actions が zip を作って Releases に載せます。

## ライセンス

[MIT](LICENSE)。使っているライブラリのライセンスは [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) にあります。

VST は Steinberg Media Technologies GmbH の商標です。
