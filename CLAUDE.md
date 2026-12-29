# SimplePanner

作業の前に docs/CONCEPT.md を読む。

## 進め方
- docs の層は CONCEPT → REQUIREMENTS → DESIGN → 実装。修正は上流から(SDD / TDD)。
- 違和感やバグは、まずどの層の誤りかを特定してから直す。
- プラグイン ID、パラメータの番号・範囲、保存形式は変えない(REQUIREMENTS「配布」)。
- 確認: 中核は `ctest`、プラグインは `tools/build-win.sh`(README「ビルド」)。
