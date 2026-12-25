# SD-Voice

[日本語](README.md) | [English](README.en.md)

音MAD / YTPMV の人力ボーカル（1 音ずつ切って継ぎ接ぎした歌唱音声）およびセリフ合わせのトラック用に、声の聞き取りやすさを整える 64-bit VST3 エフェクトプラグインです。歯擦音と共鳴の刺さりを抑えること、ブレスと破裂音を目立たなくすること、区間ごとの音量差を均すことを目的とします。仕様は SD-Voice 仕様書 v2（`SD-Voice-spec-v2.md`）に基づきます。

- **フォーマット**: VST3 (64-bit)
- **対応 OS**: Windows 10 / Windows 11 (x64)
- **フレームワーク**: JUCE 8.0.6 (C++20)
- **バージョン**: 0.2.2（2026-12-25 リリース）
- **ライセンス**: AGPLv3（`LICENSE` を参照）。JUCE 8 は AGPLv3 / 商用ライセンスの二択です。v0.2.1 は AGPLv3 のまま配布します。商用ライセンスへの変更は今後の検討事項です（「ライセンス」を参照）。

## 主な機能

信号チェーンは次の 8 段で構成されます。区間音量均一化（RMS レベラー）、A/B スロット、エディタも実装済みです。

1. 入力ゲインとモノラル整理
2. 破裂音の抑制
3. ブレス調整
4. ディエッサー
5. 動的共鳴抑制
6. プレゼンス
7. 区間音量の均一化
8. 出力ゲインとミックス

パラメータ一覧（45 個：仕様書 v2 の 31 個＋拡張 14 個）とプリセット一覧（7 個）が定義されています。すべて動作します。A/B スロット（画面上部の A / B ボタンと Copy ボタン）で 2 つの設定を切り替えて比較できます（`Deesser Lookahead`、`Deesser Delta`、`Deesser Listen`、`Resonance Delta` は A/B 切替・プリセット切替で変わりません）。

- **モノラル整理（Mono Low）**
  - `Mono Low Freq`（`40〜200Hz`、初期値 `120Hz`）より下の Side 成分だけを、Linkwitz-Riley 4 次（2 次ハイパス 2 段縦続）で除去します。Mid はそのまま通るため、モノラル素材の音量と音色は変わりません。既定は Off で、Off 時はビット一致で完全バイパスします。ステレオ素材を (L+R)/2 で合算する方式は使っていません。
- **破裂音の抑制（Plosive）**
  - 低域（20〜120Hz）のエネルギー上昇、LF−MF エネルギー比（しきい値 12dB）、LF クレストファクタ（しきい値 8dB）の複合ゲートで破裂音区間を検出し、検出区間だけ動的 RBJ Low-Shelf（120Hz、倍精度）で低域を一時的に下げます。低減量の上限は `Plosive Amount`（`0〜100%`、初期値 `30%`、100% で最大 12dB）で制限します。2.5kHz の成分には影響しません。低減帯域上限は 120Hz であり、150Hz かどうかは聴感で決定します（仕様書 v2 第5.5節）。しきい値は聴感で調整する仮の値です。
- **ブレス調整（Breath）**
  - 非有声（150〜1000Hz 帯のエネルギーが広帯域より 10dB 以上小さい）、高域（4kHz 以上）エネルギー比 0.5 以上、相対レベル（有声ピークより 12dB 以上小さい）、緩やかな立ち上がり（速い RMS と遅い RMS の比が −3〜+5dB）の 4 条件でブレス区間を検出し、広帯域ゲインで最大 −12dB まで下げます（無音にはしません）。検出条件が 45ms 続くと減衰を開始します（2026-12-22 の監査修正で 50ms から短縮。45ms は聴感で確認する仮の値です）。ブレスの減衰はディエッサーのルックアヘッド遅延線の後段にかけるため、ルックアヘッドを使う場合は無処理区間がその分だけ短くなります（Off: 45ms、3ms: 42ms、5ms: 40ms）。500ms の連続検出で自動復帰します。Whisper プリセットでは既定 Off です。
- **ディエッサー（日本語のサ行 3〜12kHz）**
  - サ行（サ・シ・ス・セ・ソ、シャ・シュ・ショ、チ・ツ）の歯擦音を抑えます。対象帯域は `3〜12kHz` で、検出中心周波数は `Deesser Freq`（`3.0〜12.0kHz`、初期値 `6.5kHz`）で調整します。
  - 検出は絶対レベルではなく、広帯域 RMS に対する高域 RMS の相対比（HF−BB）で行います。入力レベルに対して不変であるため、ささやき声と叫び声が混在する素材でも検出感度が揃います。広帯域 RMS が `-60dBFS` 未満では検出を止め、無音フロアのヒスノイズによる誤爆を防ぎます。
  - 減衰は動的 RBJ Peaking EQ で行います。低減量の上限は `Deesser Max Reduction`（`0.0〜12.0dB`、初期値 `6.0dB`）で制限し、リリースは `Deesser Release`（`20〜200ms`、初期値 `80ms`）で調整します。
- **Delta 試聴**
  - `Deesser Delta` を On にすると、処理信号ではなく除去成分（入力から処理後を引いたもの）を出力し、歯擦音だけが除かれているかを確認できます。`Deesser` が Off のときは無効化され、原音が出力されます。プリセット切替では上書きされません。
- **離散ルックアヘッド**
  - `Deesser Lookahead` は `Off` / `3ms` / `5ms` の離散選択で、自動化はできません。既定値は `Off`（レイテンシ 0 サンプル）です。ルックアヘッドを使う場合だけ、ルックアヘッド分（最大 5ms）のレイテンシが増えます。遅延サンプル数は整数演算で統一します（44.1kHz では 3ms＝132 サンプル、5ms＝220 サンプル。48kHz では 144 / 240 サンプル。96kHz では 288 / 480 サンプル。192kHz では 576 / 960 サンプル）。プリセット切替では上書きされません。
- **動的共鳴抑制（内部5帯：350Hz／800Hz／1.8kHz／4kHz／約11kHz。操作は Low／Mid／High の3グループ）**
  - 各帯の RMS と広帯域 RMS の比による相対検出で、帯域が突出したときだけ直列の動的 RBJ Peaking EQ で下げます。検出はディエッサー出力に対して行い、歯擦音の二重処理を避けます。しきい値は `Resonance Threshold`（`-30.0〜0.0dB`、初期値 `-12.0dB`）、各帯の上限は `Resonance Max Reduction × Amount / 100`（`Max Reduction` は `0.0〜12.0dB`、初期値 `8.0dB`）、リリースは `Resonance Release`（`30〜400ms`、初期値 `150ms`）です。広帯域 RMS が `-60dBFS` 未満では検出を止めます。9kHz 以上帯は Peaking 既定です。中心周波数と Q=1.0 は仮の値であり、聴感で調整します。
  - 帯域突出時の低減量はテストで確認済みです（各帯とも中心で `-8.0dB`）。平坦な入力では GR は `0dB` です。
- **Deesser Mode Shelf**
  - `Deesser Mode` が `Shelf` のとき、ディエッサーの減衰はハイシェルフ特性になります。Peak（動的 RBJ Peaking）では検出中心周波数の周辺だけを下げるのに対し、Shelf では中心周波数より上の帯域全体を下げます。`Deesser Freq` が検出中心とシェルフの折れ点の両方に使われます。
- **Deesser Listen**
  - `Deesser Listen` を On にすると、検出用ハイパスフィルタの出力を直接出力し、ディエッサーが何を検出しているかを確認できます。`Deesser` が Off のときは無効化され、原音が出力されます。プリセット切替・A/B 切替・Custom 判定から除外されます。
- **Resonance Delta**
  - `Resonance Delta` を On にすると、共鳴抑制で除去した成分だけを出力し、共鳴だけが除かれているかを確認できます。`Resonance` が Off のときは無効化され、原音が出力されます。プリセット切替・A/B 切替・Custom 判定から除外されます。
- **Resonance Advanced**
  - トップバーの `RES ADV.` ボタン、`[04] RESONANCE` セクション内の `ADV. (10)` ボタン、またはハニカム下部の `Q` セルから開くパネルで、5 帯ごとの中心周波数移動量（`Freq Shift`、-12〜+12 半音）としきい値微調整（`Threshold Trim`、-12〜+12dB）の 10 個を調整できます。パネルには各帯の実中心周波数と、3 グループ（Low／Mid／High）の帯域とスライダの対応も表示されます。
- **共鳴抑制の 3 グループと 5 帯の対応**
  - 3 つの Amount ノブは Low（350Hz／800Hz 帯）、Mid（1.8kHz 帯）、High（4kHz／11kHz 帯）のグループに対応します。グループ内に 2 帯ある場合、2 帯のうち小さい方（min）の量だけが適用されます。右上の 7 セルハニカムで 5 帯それぞれの GR・最大 GR・Q 値を確認できます。
- **Resonance Sharpness**
  - `Resonance Sharpness`（`1.0〜4.0 Q`、初期値 `1.0 Q`）は共鳴抑制の検出・減衰フィルタの Q です。Q を上げると帯域が狭くなり、隣接帯域への重なりが減ります。
- **プレゼンス（Peaking EQ）**
  - 声の聞き取りやすさを上げる静的な Peaking EQ です。中心周波数は `Presence Freq`（`2.0〜5.0kHz`、初期値 `3.5kHz`）、ゲインは `Presence Gain`（`-6.0〜+6.0dB`、初期値 `+2.0dB`、Q=1.2）です。+4.0dB 時の 7kHz への漏洩は +0.81dB、12kHz への漏洩は +0.15dB であり、仕様の基準（7kHz < +1.5dB、12kHz < +0.5dB）を満たします。
- **区間音量の均一化（RMS レベラー）**
  - プレゼンス後の信号でステレオリンク RMS（(L²+R²)/2）を測り、長期目標 RMS との差に応じてゲインをゆっくり補正します。補正量は `Leveler Max Correction`（`0.0〜6.0dB`、初期値 `4.0dB`）で制限し、±6dB を超えません。`Leveler Mode` は Vocal（RMS 窓 400ms、アタック 350ms、リリース 1.5 秒）と Fast（120ms、75ms、375ms）の 2 種です。`Leveler Spill`（`-60.0〜-18.0dBFS`、初期値 `-42.0dBFS`）未満の区間では目標 RMS の更新を止めて直前のゲインを Hold するため、ポーズ明けで音量が跳ね上がりません。初回アクティブ窓では目標をその窓の RMS に初期化し、補正は 0dB から始まります。アタック／リリースと目標 RMS の時定数（窓長の 10 倍）は聴感で調整する仮の値です。
- **A/B スロット**
  - 画面上部の `A` / `B` ボタンで 2 つの設定スナップショットを切り替え、`Copy` ボタンで現在の設定を相手スロットへ複製できます。スロットはプロセッサ側で保持され、エディタを閉じても残り、プロジェクト保存にも含まれます（状態形式 schemaVersion 2。旧形式の状態も読み込めます）。`Deesser Lookahead`、`Deesser Delta`、`Deesser Listen`、`Resonance Delta` は A/B 切替で変わりません。プリセット切替はスロットを書き換えません。
- **時間領域のみの処理**
  - 処理はすべて時間領域で行い、FFT は使いません。レイテンシ目標は 0 サンプルです（ディエッサーのルックアヘッドのみ最大 5ms）。

## 用語説明

- **ディエッサー (De-esser)**: 歯擦音（サ行などの「ス」「シ」に含まれる高域のノイズ成分）を検出して、その帯域だけを一時的に下げる処理です。
- **歯擦音 (Sibilance)**: 「サ」「シ」「ス」などの発音に含まれる、3kHz 以上の高域に強いエネルギーを持つ子音成分です。
- **Delta 試聴**: 処理で除去された成分だけを出力して、意図した成分だけが除かれているかを確認する機能です。
- **ルックアヘッド (Lookahead)**: 検出を実際の処理より先に行うため、信号を短時間遅延させておく手法です。歯擦音の立ち上がりを逃さず抑えられますが、その分だけレイテンシが増えます。
- **動的共鳴抑制**: 声の帯域に絞った複数の帯域で、突出した共鳴だけをしきい値を超えたときだけ下げる処理です。静的な EQ カットではありません。
- **RMS レベラー**: 入力の RMS レベルを測り、目標レベルとの差に応じてゲインをゆっくり補正し、区間ごとの音量差を均す処理です。コンプレッサーではありません。

## 操作方法

1. 上部のプリセットメニューで基本設定を選択します（モノラル整理、破裂音、ブレス、ディエッサー、共鳴抑制、プレゼンス関連の設定が反映されます。レベラー関連の値もプリセットに含まれ、反映されます）。
2. `Deesser Freq` で歯擦音の検出中心周波数を、`Deesser Sensitivity` で検出感度を調整します。
3. `Deesser Max Reduction` で 1 回の歯擦音での最大低減量を制限します。
4. `Deesser Delta` を On にして、除去成分だけを聴いて調整を確認できます。
5. `Resonance Low / Mid / High Amount` で各帯の抑制量を、`Resonance Threshold` で検出のしきい値を調整します。右上のハニカム（350／800／1.8k／4k／11k）で各帯の GR を確認できます。
6. `Presence Freq` と `Presence Gain` で声の聞き取りやすさを調整します。
7. `Leveler Mode`（Vocal / Fast）と `Leveler Strength`、`Leveler Max Correction`、`Leveler Spill` で区間ごとの音量差を均します。補正量は TONE & LEVEL セクション右端の双極メーター（-6〜0〜+6dB）で確認できます。
8. `A` / `B` ボタンで 2 つの設定を切り替えて比較し、`Copy` ボタンで現在の設定を相手スロットへ複製できます。

### 画面操作

| 操作 | 動作 |
| :--- | :--- |
| ドラッグ | パラメータ値の変更 |
| マウスホイール | パラメータ値の変更（1 ノッチで範囲の 0.15 だけ変化） |
| ダブルクリック | パラメータを初期値へ戻す |
| ノブ下の値ボックスへの数値入力 | パラメータ値のキーボード入力 |
| `A` / `B` ボタン | 2 つの設定スナップショットを切り替えて比較（ホストへのオートメーション通知なし） |
| ウィンドウ右下隅のドラッグ | アスペクト比（`800:520`）を保持したリサイズ（`720×468` 〜 `1600×1040`） |

## パラメータ一覧

すべてのパラメータは DAW のオートメーションおよびプロジェクト保存に対応しています。ただし `Deesser Lookahead` は自動化できません。`Deesser Lookahead`、`Deesser Delta`、`Deesser Listen`、`Resonance Delta` はプリセット切替で上書きされません。Resonance Advanced の 10 個（36〜45）はトップバーの `RES ADV.`、`[04] RESONANCE` の `ADV. (10)`、またはハニカム下部の `Q` セルから開くパネルで調整します。

| # | パラメータ ID | 表示名 | 範囲 / 選択肢 | 初期値 | 説明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | `input_gain` | Input Gain | `-24.0 〜 +24.0 dB` | `0.0 dB` | 入力ゲイン |
| 2 | `mono_low` | Mono Low | `Off` / `On` | `Off` | `Mono Low Freq` より下の Side 成分を除去 |
| 3 | `mono_low_freq` | Mono Low Freq | `40 〜 200 Hz` | `120 Hz` | Mono Low の分割周波数 |
| 4 | `plosive` | Plosive | `Off` / `On` | `On` | 破裂音抑制の有効・無効 |
| 5 | `plosive_amount` | Plosive Amount | `0.0 〜 100.0 %` | `30.0 %` | 破裂音の低減量 |
| 6 | `breath` | Breath | `Off` / `On` | `On` | ブレス調整の有効・無効 |
| 7 | `breath_amount` | Breath Amount | `0.0 〜 100.0 %` | `20.0 %` | ブレスの低減量。100% で最大 -12dB |
| 8 | `deesser` | Deesser | `Off` / `On` | `On` | ディエッサーの有効・無効 |
| 9 | `deesser_freq` | Deesser Freq | `3.0 〜 12.0 kHz` | `6.5 kHz` | 歯擦音の検出中心周波数 |
| 10 | `deesser_sensitivity` | Deesser Sensitivity | `0.0 〜 100.0 %` | `40.0 %` | 相対比（HF−BB）検出の感度 |
| 11 | `deesser_max_reduction` | Deesser Max Reduction | `0.0 〜 12.0 dB` | `6.0 dB` | 1 回の歯擦音での最大低減量 |
| 12 | `deesser_release` | Deesser Release | `20 〜 200 ms` | `80 ms` | ディエッサーのリリース時間 |
| 13 | `deesser_lookahead` | Deesser Lookahead | `Off` / `3ms` / `5ms` | `Off` | 離散ルックアヘッド。自動化不可。プリセットで上書きしない |
| 14 | `deesser_mode` | Deesser Mode | `Peak` / `Shelf` | `Peak` | ディエッサーの減衰特性（Peak: 動的 RBJ Peaking、Shelf: ハイシェルフ） |
| 15 | `deesser_delta` | Deesser Delta | `Off` / `On` | `Off` | 除去成分だけを出力する試聴用。プリセットで上書きしない |
| 16 | `deesser_listen` | Deesser Listen | `Off` / `On` | `Off` | 検出 HPF 出力を直接試聴する。プリセット・A/B・Custom 判定から除外 |
| 17 | `resonance` | Resonance | `Off` / `On` | `On` | 動的共鳴抑制の有効・無効 |
| 18 | `resonance_low_amount` | Resonance Low Amount | `0.0 〜 100.0 %` | `30.0 %` | 200〜600Hz 帯の抑制量。中心目安 350Hz |
| 19 | `resonance_mid_amount` | Resonance Mid Amount | `0.0 〜 100.0 %` | `30.0 %` | 1〜3kHz 帯の抑制量。中心目安 1.8kHz |
| 20 | `resonance_high_amount` | Resonance High Amount | `0.0 〜 100.0 %` | `30.0 %` | 9kHz 以上帯の抑制量。中心目安 11kHz 前後 |
| 21 | `resonance_sharpness` | Resonance Sharpness | `1.0 〜 4.0 Q` | `1.0 Q` | 検出・減衰フィルタの Q |
| 22 | `resonance_threshold` | Resonance Threshold | `-30.0 〜 0.0 dB` | `-12.0 dB` | 各帯 RMS 対広帯域 RMS の相対しきい値 |
| 23 | `resonance_max_reduction` | Resonance Max Reduction | `0.0 〜 12.0 dB` | `8.0 dB` | 各帯の最大低減量 |
| 24 | `resonance_release` | Resonance Release | `30 〜 400 ms` | `150 ms` | 共鳴抑制のリリース時間 |
| 25 | `resonance_delta` | Resonance Delta | `Off` / `On` | `Off` | 除去した共鳴成分だけを試聴する。プリセット・A/B・Custom 判定から除外 |
| 26 | `presence` | Presence | `Off` / `On` | `On` | プレゼンスの有効・無効 |
| 27 | `presence_freq` | Presence Freq | `2.0 〜 5.0 kHz` | `3.5 kHz` | Peaking EQ の中心周波数 |
| 28 | `presence_gain` | Presence Gain | `-6.0 〜 +6.0 dB` | `+2.0 dB` | Peaking EQ のゲイン。Q=1.2 |
| 29 | `leveler` | Leveler | `Off` / `On` | `On` | 区間音量均一化の有効・無効 |
| 30 | `leveler_mode` | Leveler Mode | `Vocal` / `Fast` | `Vocal` | Vocal は 400ms 窓、Fast は 120ms 窓 |
| 31 | `leveler_strength` | Leveler Strength | `0.0 〜 100.0 %` | `30.0 %` | 均一化の強さ |
| 32 | `leveler_max_correction` | Leveler Max Correction | `0.0 〜 6.0 dB` | `4.0 dB` | 補正量の上限。±6dB を超えない |
| 33 | `leveler_spill` | Leveler Spill | `-60.0 〜 -18.0 dBFS` | `-42.0 dBFS` | 活動しきい値。未満では目標 RMS の更新を止め、直前ゲインを Hold する |
| 34 | `mix` | Mix | `0.0 〜 100.0 %` | `100.0 %` | Dry / Wet ミックス。0% は原音だけになる |
| 35 | `output_gain` | Output Gain | `-24.0 〜 +12.0 dB` | `0.0 dB` | 出力トリム |
| 36 | `resonance_band1_freq_semitones` | Res Band 1 Freq Shift | `-12.0 〜 +12.0 st` | `0.0 st` | 350Hz 帯の中心周波数の移動量（半音単位） |
| 37 | `resonance_band1_threshold_trim` | Res Band 1 Threshold Trim | `-12.0 〜 +12.0 dB` | `0.0 dB` | 350Hz 帯のしきい値の微調整 |
| 38 | `resonance_band2_freq_semitones` | Res Band 2 Freq Shift | `-12.0 〜 +12.0 st` | `0.0 st` | 800Hz 帯の中心周波数の移動量（半音単位） |
| 39 | `resonance_band2_threshold_trim` | Res Band 2 Threshold Trim | `-12.0 〜 +12.0 dB` | `0.0 dB` | 800Hz 帯のしきい値の微調整 |
| 40 | `resonance_band3_freq_semitones` | Res Band 3 Freq Shift | `-12.0 〜 +12.0 st` | `0.0 st` | 1800Hz 帯の中心周波数の移動量（半音単位） |
| 41 | `resonance_band3_threshold_trim` | Res Band 3 Threshold Trim | `-12.0 〜 +12.0 dB` | `0.0 dB` | 1800Hz 帯のしきい値の微調整 |
| 42 | `resonance_band4_freq_semitones` | Res Band 4 Freq Shift | `-12.0 〜 +12.0 st` | `0.0 st` | 4000Hz 帯の中心周波数の移動量（半音単位） |
| 43 | `resonance_band4_threshold_trim` | Res Band 4 Threshold Trim | `-12.0 〜 +12.0 dB` | `0.0 dB` | 4000Hz 帯のしきい値の微調整 |
| 44 | `resonance_band5_freq_semitones` | Res Band 5 Freq Shift | `-12.0 〜 +12.0 st` | `0.0 st` | 11000Hz 帯の中心周波数の移動量（半音単位） |
| 45 | `resonance_band5_threshold_trim` | Res Band 5 Threshold Trim | `-12.0 〜 +12.0 dB` | `0.0 dB` | 11000Hz 帯のしきい値の微調整 |

## プリセット一覧

| # | プリセット名 | 狙い | 主な値 |
| :---: | :--- | :---: | :--- |
| 1 | `Default` | 人力ボーカルの標準。軽く整えるだけ | Deesser Freq 6.5kHz、Sensitivity 40%、Max Reduction 6dB、Release 80ms、Resonance 各 30%、Release 150ms、Presence Freq 3.5kHz、Gain +2dB、Leveler Mode Vocal、Strength 30%、Max Correction 4dB、Spill -42dBFS、Breath Amount 20%、Plosive Amount 30% |
| 2 | `Sibilance Strong` | 歯擦音が強い素材用。サ行を強く抑える | Deesser Freq 6.5kHz、Sensitivity 70%、Max Reduction 10dB、Release 70ms、Resonance High Amount 50%、Low・Mid 30%、Presence Freq 3.5kHz、Gain +1dB |
| 3 | `Breath Heavy` | ブレスが多い素材用。ブレスを多めに下げる。セリフ合わせの土台にも使う | Breath Amount 60%、Deesser Freq 6.5kHz、Sensitivity 40%、Release 80ms、Leveler Mode Vocal、Strength 30%、Presence Freq 3.5kHz、Gain +2dB |
| 4 | `Whisper` | ささやき声用。ブレスに近い声のため、ブレス調整は既定で Off にし、聞き取りやすさを上げる | Breath Off（必要時は On / Amount 10%）、Deesser Freq 6.0kHz、Sensitivity 35%、Resonance Low Amount 20%、Mid 20%、High 30%、Presence Freq 3.5kHz、Gain +4dB、Leveler Mode Vocal、Strength 50%、Spill -54dBFS |
| 5 | `Shout` | 叫び声用。共鳴と破裂音を強く抑え、区間音量差を多めに均す | Resonance 各 50%、Threshold -14dB、Max Reduction 10dB、Release 120ms、Plosive Amount 60%、Deesser Freq 7.0kHz、Sensitivity 60%、Max Reduction 8dB、Release 70ms、Presence Freq 3.0kHz、Gain +1dB、Leveler Mode Vocal、Strength 60%、Max Correction 6dB、Spill -36dBFS |
| 6 | `YTPMV Fast` | YTPMV の高速な切り貼り用。短い素材でも破綻しないよう、検出を速めにし、レベラーを強めにする | Deesser Freq 6.5kHz、Sensitivity 50%、Release 45ms、Resonance 各 40%、Release 80ms、Leveler Mode Fast（120ms）、Strength 50%、Max Correction 5dB、Spill -40dBFS、Plosive Amount 40%、Breath Amount 30%（単音切り出し済みなら Off 推奨） |
| 7 | `Dialogue Clean` | セリフ合わせ用。言葉の聞き取りやすさを優先し、破裂音バーストの手がかりを損なわない | Leveler Mode Fast、Deesser Freq 5.5kHz、Sensitivity 40%、Max Reduction 6dB、Release 80ms、Plosive Amount 50%、Presence Freq 3.0kHz、Gain +1.5dB、Breath Amount 40%、Resonance 各 30%、Release 150ms、Leveler Strength 40%、Max Correction 4dB、Spill -42dBFS |

表にないパラメータは初期値のままとします。`Deesser Lookahead`、`Deesser Delta`、`Deesser Listen`、`Resonance Delta` はプリセット切替で上書きしません。プリセットの値は出発点であり、実装後に聴感で調整します。全段の値が反映されます。

## インストールとビルド

次の手順で導入できます。

### インストール

#### インストーラー版（推奨）

1. GitHub の Releases ページから `SD-Voice-v0.2.2-win64-setup.exe` をダウンロードして実行します。
2. インストーラーが `SD-Voice.vst3` を次のディレクトリに配置します。
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Voice.vst3
   ```
   Windows SmartScreen の警告が表示された場合は、「詳細情報」を選択してから「実行」を選択します。
3. DAW を起動し、VST3 プラグインの再スキャンを実行します。

#### ZIP 版（手動配置）

1. GitHub の Releases ページから `SD-Voice-v0.2.2-win64-vst3.zip` をダウンロードします。
2. zip を展開し、`SD-Voice.vst3` フォルダを次のディレクトリに配置します。
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Voice.vst3
   ```
3. DAW を起動し、VST3 プラグインの再スキャンを実行します。

### ビルド手順

必要環境: CMake 3.22 以上、Visual Studio 2022（C++ デスクトップ開発ワークロード）または C++20 対応コンパイラ。JUCE 8.0.6 は CMake `FetchContent` で取得します。

#### Windows (Visual Studio 2022)

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

#### Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

JUCE の `FetchContent` はネットワーク取得のため、初回は時間がかかります。ローカル JUCE を使う場合は `-DFETCHCONTENT_SOURCE_DIR_JUCE=<JUCE のパス>` を指定します。

Linux で JUCE のビルドに必要な依存パッケージは次のとおりです。

```sh
sudo apt-get install -y libasound2-dev libfontconfig1-dev libfreetype6-dev libgl1-mesa-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev
```

### テスト

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## 仕様上の補足

### ディレクトリ構成

```text
SD-Voice/
├── .github/
│   └── workflows/
│       └── ci.yml           # Linux / Windows ビルド・テスト、ASan/UBSan、pluginval、タグ時リリース
├── CHANGELOG.md
├── CMakeLists.txt
├── installer/
│   └── SD-Voice.iss         # Windows インストーラー (Inno Setup)
├── LICENSE                  # AGPLv3
├── README.md                # 日本語
├── README.en.md             # 英語
├── Resources/
│   └── Fonts/               # Audiowide / ShareTechMono（OFL）とライセンス文
├── Source/
│   ├── VoiceEngine.h        # DSP コア（全8段）
│   ├── PluginEditor.*       # GUI エディタ
│   ├── PluginProcessor.*    # オーディオプロセッサ・APVTS
│   └── ui/
│       ├── SDBgaUI.h        # SD-Voice BGA UI 描画ヘルパー
│       └── SDCommonUI.h     # SD シリーズ共通 UI マスター（SD-Voice では未使用・同期用保持）
└── Tests/
    ├── VoiceEngineTest.cpp
    ├── VoicePerfTest.cpp    # CPU 測定（48kHz / 512、VM 計測）
    └── ProcessorTest.cpp
```

## 注意事項

- v0.2.0 では、ブレス調整の無処理区間が 50ms から 45ms になります（ルックアヘッド 3ms 時は 42ms、5ms 時は 40ms）。パラメータは 45 個になりますが、追加した Advanced 10 個の初期値は無変更のため、既存プリセットと保存状態の音は変わりません。フォント（Audiowide／Share Tech Mono）と共鳴抑制のメーター表示が変わります。
- 本プラグインは生成 AI のサポートを受けて作成されました。個別の環境依存の不具合や機能追加要望には対応できない場合があります。不具合修正等のプルリクエストは受け付けています。
- 本ソフトウェアの使用によって生じた損害や障害について、作成者は責任を負いません。

## ライセンス

- **本体ソースコード**: [GNU Affero General Public License v3.0](https://www.gnu.org/licenses/agpl-3.0.html)（Copyright (c) 2026 🈂️行、`LICENSE` を参照）
- **JUCE 8**: [JUCE ライセンス条項](https://juce.com/legal/juce-8-licence/)に準拠します。JUCE 8 は AGPLv3 / 商用ライセンスの二択です。v0.2.1 は AGPLv3 のまま配布します。

現行シリーズの表記は「自作コード MIT、JUCE 8 でビルドした VST3 バイナリは GPLv3」ですが、JUCE 8 のバイナリについては AGPLv3 が正確です。商用ライセンスへの変更は今後の検討事項です。
