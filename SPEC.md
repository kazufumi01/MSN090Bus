# MSN090 Bus 仕様

Mix Study Note 090 Bus。AU/VST3/Standalone。コード Ms90、`com.jpk.msn090`。詳細は docs/DESIGN.md。

- 処理：ステレオ。バスコンプ（Threshold/Ratio/Attack/Release/Makeup、Knee は非表示で 6 dB）→ バスEQ（LOW 80 Hz シェルフ Q0.71、MID 300 Hz ベル Q0.8、HIGH 8 kHz シェルフ Q0.71、各 ±6 dB）。Bypass、Match Level。既定値は無処理（ビット一致）。レイテンシ 0。
- パラメーター：thr, ratio, knee, attack, release, makeup, bypass, matchLvl, eqLow, eqMid, eqHigh（eq* は末尾追加）。
- My Mix：DAW 入力に実処理。役割＋ガイドランプ（GR、圧縮時間、バスEQ動かし量）。「押して処理前を聴く」。
- Lessons：デモループ5スタイル。9-1 GR 2±0.4 dB、9-2 頭の通り 0.25±0.25・戻り 0.25±0.25 dB・GR 2±1、9-3 300 Hz −1.5±0.4 dB（Bypass 聴き比べ）、9-4 高域 +1.5±0.4 dB・低域 0±0.8 dB（Bypass 聴き比べ）。許容は 上級×1／中級×1.6／初級×2.5。固定ツールは音声側で保持。
- UI：1400×740、ヘッダー／左カード 270／中央（GR グラフ＋BUS EQ 応答＋ツール）／右 330（VU・読み取り・判定）。
- 共有部品：jpk-lab-core 0.1.16（Compressor.h, DynMeter.h, EqCore.h ほか）。
