# HANDOFF（MSN090 Bus）

## 現在地
- 2026-12-21 追記：版は CMakeLists.txt（+0.0.1 済）。VU と GR 針を 300 ms 型に（表示のみ）。 ユーザー承認で commit・push・Release。DAW 実機と Windows 実機は未確認。
- 2026-12-20 追記（Claude）：v0.1.5（+0.0.1 済）。スタンドアローンでマイク入力が効かない問題の対策：CMake に MICROPHONE_PERMISSION_ENABLED/TEXT を追加、build.sh でスタンドアローンを ad-hoc 署名（未署名だと TCC が InvalidCode と判定し許可が出ない。MSN010 で解決を実機確認済み）。Mac ネイティブビルド・auval 合格・導入済み。スタンドアローンの実機入力は未確認。未コミット・push しない。
- 2026-12-18 追記（Claude）：画面を Flat Instrument 化（jpk-lab-core 0.1.18：HelpBubble＝ボタン・スイッチ名にもホバーヘルプ、TIME/TYPE 等のセグメント、LOCKED 表示）。SOURCE に DEMO/TRACK・AUTO（DAW 再生で TRACK へ。processor 側も対応）。バージョン 0.1.4（+0.0.1 済）。Mac ネイティブでビルド・test ALL OK・導入済み（auval 合格（2026-12-18, AU VALIDATION SUCCEEDED））。Ableton 実機（AUTO の再生検知）・Windows・Universal は未確認。コミット・push 未実施。旧エディタは ~/Developer/backups/flat_20261218/MSN090Bus/（processor は変更後のコピー）。パラメーターID・プラグインコードは不変。
- 最終更新：2026-12-18 Claude（Sonnet 5.5）／Flat Instrument 反映（試作）
- バージョン：CMakeLists.txt = 0.1.1（Flat Instrument 画面＋DEMO/TRACK/AUTO で +0.0.1 済み）
- ビルド：Mac ネイティブ（このMacのCPUのみ）で成功・導入済み。Universal／Windows 未確認
- テスト：test/run.sh ALL OK（バス EQ 応答・ロック・5スタイル校正）、画面撮影確認済み
- auval：aufx Ms90 Jpkl PASS
- 実機（DAW）確認：未確認。AUTO（AudioPlayHead の isPlaying 検知）は Ableton で未検証。聴感は未実施。0.1.1 を Mac（ネイティブ）に導入、auval PASS
- コミット・push・リリース：未実施（確認待ち）。jpk-lab-core は 0.1.16 の上（ローカル同期、未 push）

## 済んだこと
- 2026-12-18 画面を Flat Instrument 化（jpk-lab-core 0.1.17 の JpkFlat.h / JpkTokens.h）。SOURCE に DEMO/TRACK・AUTO、パラメーター名・ボタンは英語。スクリーンショット: ~/Developer/_design/out/msn090_*.png
- MSN040 ベースで 8 ノブ、バスEQ 段、4ミッション、BUS EQ 応答表示、ガイドランプ追加。docs/DESIGN.md に設計議論。

## 次にやること
- 9-1 style 0 の校正が境界（best 60）。必要なら許容を見直す
- 聴感確認・EQ 表示の x 軸ラベル（-6 と 20 が近い）の微調整
- パッケージ（packaging は MSN040 から名称置換のみ、未検証）
- 次の製品：MSN100 系（Study Note 初級の次の題材）

## 注意
- test/shots は出力のみ。Macintosh HD フォルダがテストで作られることがある（空なら削除可）
