SimplePanner @VERSION@

左右それぞれの音量、定位、ショートディレイを決められる、シンプルな VSTfx です。
片方の Delay を回すだけで、ハース効果で音を左右に広げられます。


■ 動作環境

- 64bit の Windows
- VST3 に対応した 64bit の DAW


■ v1.0.0 を入れている方へ

名前は同じですが、中身は作り直した別のプラグインです。
同じ場所に入れると v1.0.0 のファイルが置き換わり、
v1.0.0 を使った曲はこの版では開けません。


■ 入れ方

1. DAW を終了する。
2. 中の SimplePanner.vst3 を「フォルダーごと」次の場所へコピーする。
     C:\Program Files\Common Files\VST3\
   管理者の許可を求められたら「続行」を選ぶ。
3. DAW を起動する。一覧に出ないときは、DAW でプラグインを再検索する。

前の版(v1.0.0 も)が入っているときは、古い SimplePanner.vst3 を
削除してからコピーしてください。


■ 外し方

DAW を終了し、次のフォルダーを削除する。
  C:\Program Files\Common Files\VST3\SimplePanner.vst3


■ 使い方

上の段が左の音、下の段が右の音です。
モノラルのトラックでは、上下の段に同じ音が入ります。

- ドラッグ、ホイール: 値を変える(Shift を押しながらだと細かく動く)
- ダブルクリック: 初期値に戻す
- 右クリック: 数値を入力する(Enter で確定、Esc で取り消し)


■ 不具合について

このソフトウェアは As-Is で提供されるものです。不具合などがあったら言ってくれたら直すかもしれませんが、
Claude などの AI を買ってソースコードからお直しいただいた方が確実かと思われます。


■ ライセンス

本体は MIT ライセンスです(LICENSE.txt)。
使っているライブラリのライセンスは THIRD-PARTY-NOTICES.txt にあります。

ソースコード: https://github.com/haruneko/SimplePanner

VST は Steinberg Media Technologies GmbH の商標です。


------------------------------------------------------------
English
------------------------------------------------------------

A simple VST3 effect that sets the volume, pan and short delay of the
left and right channels separately. Turn up one Delay to widen the
sound with the Haas effect.

Requirements: 64-bit Windows and a 64-bit DAW that supports VST3.

If you have v1.0.0: this is a different plug-in, rebuilt from scratch
under the same name. Installing it to the same place replaces v1.0.0, and
songs that use v1.0.0 cannot be opened with this version.

Install:
1. Close your DAW.
2. If an older SimplePanner.vst3 is installed, delete it.
3. Copy the whole SimplePanner.vst3 folder to
     C:\Program Files\Common Files\VST3\
4. Start your DAW. If the plug-in is not listed, rescan your plug-ins.
To uninstall, delete the folder.

Use: the upper row is the left channel, the lower row is the right.
On a mono track, both rows receive the same sound.
- Drag or wheel: change a value (hold Shift for fine steps)
- Double-click: reset to default
- Right-click: type a value (Enter to accept, Esc to cancel)

The software is provided as-is. If you find a bug, tell me and I might
fix it, but getting an AI such as Claude and having it fix the source
code is probably the surer way.

License: MIT (LICENSE.txt).
Third-party licenses: THIRD-PARTY-NOTICES.txt
Source code: https://github.com/haruneko/SimplePanner

VST is a trademark of Steinberg Media Technologies GmbH.
