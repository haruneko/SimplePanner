# 設計

上流は CONCEPT.md と REQUIREMENTS.md。

## 1. 構成

| 層 | 役割 | 依存 | 確かめる場所 |
|---|---|---|---|
| 中核 `core/` | 音の計算、値の変換と表示の文字 | C++17 標準ライブラリだけ | Linux の g++、Windows の MSVC |
| 接続部 `plugin/` | VST3 のパラメータ・状態と中核をつなぐ | VST3 SDK | Windows |
| 画面 `plugin/plugineditor.*` | 絵と操作 | VSTGUI | Windows |

```
core/include, core/src
  params.h             番号、範囲、初期値
  parameter_utils.h    正規化値 ↔ 実際の値
  parameter_text.*     値 ↔ 表示の文字
  delay_line.h         遅延
  pan_calculator.h     等パワーのパン
  parameter_smoother.h なめらかな変化
  panner_engine.*      上を組み合わせた、信号の流れ全体
plugin
  plugids.h            プラグイン ID(変えない)
  pluginstate.*        状態の読み書き(プロセッサーとコントローラーで共用)
  pluginprocessor.*    音を処理する側
  plugincontroller.*   パラメータを持つ側
  plugineditor.*       画面
  pluginfactory.cpp    登録情報
```

## 2. 音の計算(PannerEngine)

```
左入力 → [遅延] → [Left Gain]  → [Left Pan]  ┐
                                              ├ 混ぜる → [Master Gain] → 出力
右入力 → [遅延] → [Right Gain] → [Right Pan] ┘
```

- パン: 角度 θ = (pan + 100) / 200 × π/2 として、左へ cos θ、右へ sin θ。両端は計算せず、ちょうど 1 と 0 を返す(float の cos(π/2) は 0 にならず、素通しでなくなるため)。
- 0 dB: 正規化値 10/11 は割り切れないので、±0.0001 dB 以内は 1 倍とみなす。
- なめらかな変化: 時定数 10 ms の 1 次フィルターを正規化値にかける。差が 100 万分の 1 を切ったら目標に合わせる。これが無いと -60 dB が完全な無音にならない。
- パンとゲインは 4 つの係数(左右の入力 → 左右の出力)にまとめ、値が動いている間だけ計算し直す。
- 遅延: 100 ms ぶんの輪のバッファ。読む位置は即座に移る。0 サンプルのときは入力をそのまま返し、書き込みは続ける。
- 確保は `prepare` だけで行い、`process` では行わない。

## 3. 接続部

### 値の受け渡し
- 今の値は atomic の配列に持つ。`setState` は値を書いて印を立て、次の `process` がエンジンに渡す。`setState` は音のスレッドと同時に呼ばれうるため、エンジンを直接触らない。
- `setActive(true)` で、今の値のままエンジンを準備し直す。ホストが曲を開くときは `setState` が先に来るので、ここで反映しないと保存した値が効かない。
- 処理を始めてからまだ音を通していないときに読み込んだ値は、なめらかにつながず、その値から始める。通した後なら、なめらかにつなぐ。オートメーションなど、パラメータの変化として届いた値も同じ。最初のブロックでは、頭(位置 0)の点の値から始めて、最後の点の値へつなぐ。長さ 0 の呼び出しなら、最後の点の値から始める。
- オートメーションは、ブロックの中の最後の値だけを使う。点の位置までは追わない。
- `setProcessing(true)` でも遅延の中身を消す。`setActive` を挟まずに止めて始め直すホストで、前の位置の音が残らないようにするため。
- 入力が無いときは無音を出す。使っていないバスでは音の番地が null のことがある(VST3 の決まり)ので、入力なら無音とみなし、出力なら書かない。

### 保存形式
リトルエンディアン。版(int32、値は 1)に続けて、8 個の正規化値(double)を番号の順に並べる。範囲の外は 0〜1 に収める。

### 画面との同期
- ホストからの変化は `SimplePannerController::setParamNormalized` に来る。ここから、開いている画面全部の `updateParameter` を呼ぶ。
- 画面の操作は `controlBeginEdit` → `valueChanged` → `controlEndEdit`。VSTGUI は同じ通知を CFrame からも送るので、そちら(`beginEdit` / `endEdit`)は空にして二重に伝えない。
- つまみは `FineKnob`。VSTGUI の CKnob は円を描くドラッグで Shift を無視するので、Shift があれば直線のドラッグに切り替える。
- パンは `WheelSlider`。VSTGUI の横のスライダーは横のホイールにしか反応しないので、縦の回転を横に読み替える。横の回転は、VSTGUI が左右を逆に扱うので向きを直す。つまみの上の横の回転は、値が動かないのに操作の始まりと終わりだけがホストに伝わるので、`FineKnob` で無視する。ホイールの 1 目盛りの量(`setWheelInc`)は、VSTGUI の既定(範囲の 10%)では粗いので部品ごとに決める。
- VSTGUI の部品は、クリックされるとキー入力を受けて矢印や Enter で値を変える。どの部品も `setWantsFocus(false)` で受けないようにする。
- Link は画面だけが扱う。つかんだ時に動かす相手を決め(`Gesture`)、離すまで変えない。ホイールの操作は最後に回してから 500 ms 続くので、同じパラメータを動かす操作が重なりうる。ホストには、最初の操作で始まりを、最後の操作で終わりを伝える。閉じるときに途中の操作があれば終わりを伝える。

## 4. ビルド

- SDK は `tools/sdk.lock` のコミットで固定し、`tools/fetch-sdk.sh` で取る。リポジトリには入れない。
- `tools/build-win.sh` は、ソースを Windows 側の作業場所(ユーザーフォルダー下の `panner-work`。`PANNER_WIN_WORK` で変えられる)に写してからビルドする。`\\wsl.localhost` の上では MSBuild が依存を追えないため。
- CRT は静的リンク。利用者に VC++ 再頒布パッケージを求めない。
- テストの枠組みは GoogleTest。版とハッシュを固定して CMake が取る。
- アイコンは `plugin/resource/gen_icon.py` で作る。SDK の既定は VST のロゴで、使用規定の対象なので使わない。

### 第三者のコード
Release のリンク結果(`SimplePanner.map`)で確かめた。入るのは VST3 SDK、VSTGUI、VSTGUI 同梱の stb_textedit。Expat、RapidJSON、miniz は uidesc を使わないので入らない。リンクするものを変えたら、同じ方法で `THIRD-PARTY-NOTICES.txt` を見直す。

### CI
push とプルリクエストで、core(Linux、サニタイザー付き)と plugin(Windows、テスト、validator、zip)を走らせる。`v*` のタグでは、版の一致を確かめてから zip を Releases に載せる。

## 5. テスト

| 場所 | 見ること |
|---|---|
| `core/tests` | 計算、素通し、遅延の正確さ、ブロックの区切りによらないこと、表示の文字 |
| `plugin/tests/test_processor_*` | ホストの呼ぶ順番、状態、オートメーション、配線 |
| `plugin/tests/test_gui_*` | 実際に窓を開いての操作、Link、追従、できあがったバンドルの読み込み |
| `packaging/test_packaging.sh` | 版と zip の中身 |

README の画面写真は、`PANNER_GUI_SHOTS` にフォルダーを渡して `panner_plugin_tests` を走らせると作れる(DAW ではなくテストの中で描いたもの)。

### DAW で確かめること(未実施)
1. 一覧に出て、読み込め、画面が開く。
2. 挿しただけでは音が変わらない(元の音と逆相で混ぜると消える)。
3. 各つまみの操作がオートメーションに記録され、再生で画面と音が動く。
4. Link を ON にして片方のゲインを動かすと、両方の音が変わる。
5. 遅延を入れて保存し、開き直して、つまみに触らず再生しても遅延が効いている。
6. 表示倍率を 100% 以外にしたときの画面の大きさ。

## 6. 既知の限界
- 遅延を鳴っている間に動かすと、プチッということがある。
- 表示倍率をホストから受け取る仕組みは無い。高解像度の画面で小さく見えるか、ぼやけるかはホスト次第。
- パンやゲインのオートメーションは、ブロックの長さによって始まりがわずかに前後する。
