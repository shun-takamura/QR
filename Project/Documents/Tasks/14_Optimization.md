# 14. 最適化

> **目的: 最適化の余地を 1 か所に集める。** 各設計書で見つかった「重い所」と「軽くする候補」をここに書き、実施したら前後の実測を残す。
> 評価は動画＋ソース審査なので、**「自作プロファイラで測る → 原因を特定 → 直す → 測り直す」の記録そのものが語れる材料**になる。

最終更新: 2026-10-10

---

## 1. 書き方の決まり

- **1 件 = 1 節**。見出しは「対象（どの区間・どの場面）」。
- 必ず書く項目：

  | 項目 | 内容 |
  |---|---|
  | 状態 | 未着手 / 実施中 / 実施済み / 却下 |
  | 実測 | ArcanaProfiler の区間名と ms（ビルド構成・解像度・場面・日付）。未計測なら「未計測」と書く |
  | 原因 | 何が重いのか（推定なら推定と書く） |
  | 候補 | 軽くする案を、効果が大きく手間が小さい順に。見た目が変わるかも書く |
  | 元 | 見つけた設計書と節（例：9番 実測） |

- **実施したら**：前後の実測を同じ条件で取り、§5「実施済み」へ移す。却下した案も理由を残す（同じ案を二度検討しないため）。
- **計測は Development で取る。** Debug は D3D12 のデバッグ層が有効で、シェーダも最適化なし（`-Od`）の実行時コンパイルなので GPU 時間が過大に出る。
- 元の設計書には元の記述を残し、候補の追加・更新はここで行う。
- **未着手の候補は [Backlog.md](Backlog.md) §1 に置く**（2026-12-19 から）。着手したらここへ戻して「実施中」にする。

---

## 2. 計測の道具

| 道具 | 使い方 | 出るもの |
|---|---|---|
| ArcanaProfiler（`ARC_PROFILE_SCOPE` / `ARC_PROFILE_GPU_SCOPE`） | 区間に 1 行入れる | `profile.log` に CPU / GPU の区間時間（1 秒ごと） |
| `ARC_PROFILE_GPU_STATS_SCOPE` | 半透明・塗りの重い区間に入れる（入れ子不可） | カウンタ「区間名.PSInv」＝描いた画素数×重なり。画面の画素数で割ると重なり枚数 |
| ArcanaProfiler の ImGui ウィンドウ（Debug） | 実行中に見る | 直近 1 秒の区間表とフレーム時間のグラフ |
| `/arcana-profiler` スキル | `profile.log` を渡す | 最遅区間 TopN と、該当コードを読んだ上での改善案 |
| 起動引数 | `--start-scene <名前>` / `--bench-hold <秒>`（その秒でレールを止める）/ `--scene-json <パス>` / `--no-raymarch-clouds` / `--no-clouds` / `--exit-after <秒>` | 同じ画面で条件を揃えて測る |
| `tools/Python/run_cloud_bench.py` | `--preset title / stage-planes / stage-raymarch`、`--mode "名前=引数"` で任意比較 | モードごとの区間の GPU 平均（中央値）の表 |
| `tools/Python/run_load_bench.py` | テクスチャロードの比較 | `Documents/load_bench_result.md` |
| `tools/Python/preview_cloud_raymarch.py` | 雲の式の CPU 版（見た目の確認用） | PNG。重さは測れない |

- 注意：GPU は負荷が軽いとクロックを下げるので、**軽い側の区間ほど遅めに出る**（9番 §4.2）。差を取る時は両方を同じ回数・交互に測る（`run_cloud_bench.py` はそうなっている）。

---

## 3. 場面ごとの現状（60fps＝16.7ms が予算。VSync あり）

| 場面 | 主な GPU 区間（Development、1600×900） | フレーム | 測った日 |
|---|---|---|---|
| 高高度（0 秒、雲海の上） | `CloudRaymarcher::March` 0.31 / `Skybox::Draw` 1.42 / `Scene::DrawDynamicObjects` 0.73 | 16.69ms（余裕あり） | 2026-10-10 |
| 雲抜け・入口（53 秒、ふたの中） | `CloudRaymarcher::March` **5.71** / `Scene::DrawDynamicObjects` 4.69 | **17.49ms（60fps 割れ）** | 2026-10-10 |
| 雲抜け・縦穴〜出口（60 秒） | `CloudRaymarcher::March` **5.21** / `Scene::DrawDynamicObjects` 2.74 | 16.68ms | 2026-10-10 |
| 降下〜低空（地形が画面を埋める） | `Scene::DrawDynamicObjects` 5〜8.7（地形込み） | 59〜61fps（VSync 律速） | 2026-10-08（Debug ログ） |
| 谷（122〜124 秒、障害物が近くにない所） | `Scene::DrawDynamicObjects` 4.7〜5.1 / `Game::ShadowPass` 2.3 | 60〜61fps | 2026-10-29 |
| 谷（134〜139・146〜149 秒、岩柱・梁のそばを通る所） | `Scene::DrawDynamicObjects` **12〜14.4** / `Game::ShadowPass` 1.1〜1.3 | **49〜55fps** | 2026-10-29 |
| ボス戦 | 未計測 | — | — |

---

## 4. 候補（優先順）

### 4.1 雲のレイマーチ：降下中（入口〜出口の約 10 秒）

→ [Backlog.md §1](Backlog.md#1-最適化14-番から移した未着手) へ移した（2026-12-19）。

### 4.1b 雲のレイマーチ：雲海の上（ハイトマップ誘導のボリューム雲）

- **状態**：却下（2026-10-22、ユーザー判断で旧方式に戻した。`hvEnabled` 既定 false で比較用に残す）
- **実測**：`CloudRaymarcher::March` 旧方式（高さ場＋法線）**0.313ms** → 新方式 **2.690ms**（0 秒・雲海の上、`run_cloud_bench.py --preset stage-raymarch --holds 0 --seconds 20`、Development・RT 1/2、2026-10-22）。60fps は保てている（フレーム 16.71ms）
- **原因**：綿の層 24 歩 ×（濃さ 1 回＋太陽側 4 回）。濃さ 1 回ごとに上面の高さ 2 回（ずらしの判定と本番）＋3D 勾配ノイズ 4 回（ずらし 2・崩し 2）。勾配ノイズは 1 回で 8 回ハッシュ
- **候補**：① 3D ノイズを 3D テクスチャに（計算 → 読み込み 1 回）② 太陽側 4→2 点 ③ ずらしの判定に使う上面の高さを使い回す ④ 歩き方の揺らし＋TAA で歩数 24→8〜12 ⑤ 遠いほど歩数を減らす
- **元**：9 番 17〜19 回目

### 4.1c 雲のレイマーチ：雲海の上（ボリューム＋時間方向の積み重ね、採用候補）

- **状態**：実装済み（2026-10-23、`volumeSea` 既定オン）。ユーザー確認待ち
- **実測**：`CloudRaymarcher::March` **0.75ms**（0 秒）／**0.94ms**（25 秒）／0.78ms（45 秒）、`::Temporal` 0.02ms、`::Composite` 0.03ms（`run_cloud_bench.py --preset stage-raymarch --holds 0 25 45 --seconds 12`、Development・RT 1/2）。歩数 64 で 1.53ms、32 で 0.65ms（25 秒）＝ほぼ歩数に比例
- **やったこと**：4.1b の候補 ①（3D テクスチャ）④（揺らし＋積み重ねで歩数を減らす）。上面の高さは光側の近い 2 点で使い回し、マスクは画素ごとに 1 回（効果は小さかった：1.28→1.24ms）
- **さらに削るなら**：① チェッカーボード（毎フレーム半分の画素だけ歩き、残りは積み重ねから）でほぼ半分 ② 遠いほど歩数を減らす ③ 太陽側の遠い 2 点（大きな塊の影）を 1 点に
- **元**：9 番 27 回目

### 4.2 地形の描画（ピクセルシェーダの塗り）

→ [Backlog.md §1](Backlog.md#1-最適化14-番から移した未着手) へ移した（2026-12-19）。

### 4.3 遠景の雲（Skybox の中の `CloudSky`）

→ [Backlog.md §1](Backlog.md#1-最適化14-番から移した未着手) へ移した（2026-12-19）。

### 4.4 川の水面の反射に峡谷の地形が入る

→ [Backlog.md §1](Backlog.md#1-最適化14-番から移した未着手) へ移した（2026-12-19）。

### 4.5 スキニング・アニメーション（分身カウンター）

→ [Backlog.md §1](Backlog.md#1-最適化14-番から移した未着手) へ移した（2026-12-19）。

### 4.6 谷：岩柱・梁のそばを通る所

- **状態**：実施中（2026-10-29 案 1 をコードまで・ビルド・実機未確認。`RailStagePart` の退避トリガーで、enemy_type "Obstacle" と地形に置いた `Static`（砲台）は `retreat_sec` に消す。`gen_canyon_wave.py` が通過の 3 秒後を `retreat_sec` に書く。崩れた根元は残る）
- **案 1 の実測**（Development `Logs/2026-10-29_172911`、前の回 `163056` と同じ通し）：`Scene::DrawDynamicObjects` の山は 134〜139 秒 12〜13 → 9.7〜11ms、146〜150 秒 11.7〜14.4 → 8.8〜12.5ms。fps は 49〜55 → 50〜59（148〜151 秒はまだ 50〜56）。ただし谷に入る前（104〜121 秒）も 1ms ほど低く出ているので、回ごとのぶれが 1ms ほどある。残りは近くの岩と奥の壁の塗り（案 2・3）
- **実測**：Development `Logs/2026-10-29_163056`（雲の上から通し）。`Scene::DrawDynamicObjects` は障害物の無い 122〜124 秒で 4.7〜5.1ms、岩柱・梁のそばを通る 134〜139 秒・146〜149 秒で 12〜14.4ms（49〜55fps）。126 秒に低空の地形を消した後は `Game::ShadowPass` が 2.0 → 1.1ms に下がった
- **原因**（推定）：カメラが岩の 1〜2m そばを通るので、岩（PBR）が画面の大部分を塗る＋その奥の峡谷の壁（地形 PS、4.2）の重ね塗り。通り過ぎた障害物は壊されるまで残る（`ObstacleCommand` は退場しない）ので、後ろの岩も描いている可能性。岩ごとの区間はまだ測っていない
- **候補**：
  1. 通り過ぎた障害物を消す（カメラの後ろ数十 m で `retreat` 相当。見た目は変わらない）。効果は描く数次第・手間小
  2. 4.2 の地形 PS の軽量化（重みが 0 の層を飛ばす等。見た目は不変）
  3. 岩の PBR を軽い材質にする／近い岩だけ LOD（見た目が少し変わる）
- **元**：11番 §6 S5、4番 §11

### 4.7 ステージ全体：1 フレームだけ 15〜50ms 止まる（CPU）

- **状態**：実施中（2026-10-29 候補 1〜4 をコードまで・**ビルド・実機未確認**。⑤⑥は手を付けていない）
- **実測**：Development `Logs/2026-10-29_184514`（雲の上からボス戦まで通し）。止まった秒の `SceneManager::Update` の下に出た区間：
  | 止まり | 区間 | 大きさ | いつ |
  |---|---|---|---|
  | ① 弾・敵を出す | `InstantiatePrefab::AddPrimitive`（エンジン `Scene::AddDynamicPrimitive` → `PrimitiveInstance::Initialize`） | 1 個 0.5〜2ms。ボス戦で敵弾を 1 秒に 20〜40 個出すと **37〜49ms** | ステージ全体（26・62・84・108 秒…、ボス戦 186〜196 秒） |
  | ② 名前を一意にする | `InstantiatePrefab::UniqueName`（＋エンジンの `AddDynamicPrimitive` の中にも同じループ） | 物の数の 2 乗。板 103 個で 10ms | 弾が多い時 |
  | ③ 初めて出るモデル | `InstantiatePrefab::AddObject3D` | 46ms（1 回） | 11 秒（最初の敵） |
  | ④ エフェクトの更新 | `EffectManager::UpdateInstances` | 13〜26ms。動いているエフェクトは 4 個だけ | **約 30 秒おき**（1・30・61・90・151・180 秒） |
  | ⑤ エフェクトの片付け | `EffectManager::PendingDelete` | 8ms | 199 秒 |
  | ⑥ 区間の空の差し替え | `StageEnvironment::Update`（谷の区間の夜の cubemap `rogland_clear_night_4k.dds` を同期で読む） | 39ms | 谷の区間に入る所（`Logs/2026-10-29_182803` の 125 秒） |
- **原因**：
  - ① 弾 1 発ごとに `PrimitiveGenerator::CreateSphere` で形を作り直し、`mesh_.Initialize` で頂点・インデックスのバッファを新しく作っている（同じ形を毎回作る）
  - ② 同じ名前が無くなるまで全部の物と比べ直す（`name (1)`, `name (2)` … と毎回 1 から数える）
  - ③ Wave で出るプレハブのモデルを開始時に読んでいない（谷の分だけは `StageStreaming` の `prefabs` で読むようにした＝11番 §6 S5）
  - ④ 4 個は自機のスラスター（`PlayerThruster_*`／`Thruster_*`、`loop: true`・`totalDuration: 30`）。ループのたびに `EffectInstance::ResetForLoop` がプリミティブのレンダラ（円柱 2＋板 1）を捨て、次のフレームで 4×3＝12 個ぶん形と GPU バッファを作り直していた（コードを読んで特定。秒も合う）
  - ① 補足：敵弾 `EnemyBullet` は板（Plane）なので形の計算はほぼ 0。重いのは `PrimitiveMesh::Initialize` が 1 個につき作る GPU バッファ 7 本（頂点・インデックス・変換・プレビュー用変換・反射用変換・マテリアル・歪み用マテリアル）
- **対応**（2026-10-29、コードまで）：
  1. 名前：`Scene::MakeUniqueDynamicName`（`Scene.h` のテンプレート）。基本の名前ごとに次の番号を覚え、照合は 1 回。番号は戻さない。`GameScene::InstantiatePrefab` の 3 か所と `Scene::AddDynamicPrimitive` を置き換え
  2. 弾（案 B を採用。プールは手間と危険が大きいので見送り）：
     - `PrimitiveMesh::InitializeShared(key, make)`：パラメータの無い形（Plane/Box/Sphere/Hemisphere）は頂点・インデックスを全インスタンスで共有（`PrimitiveInstance::Initialize` と `EffectPrimitiveRenderer::Initialize` から）。共有したメッシュは `UpdateVertices` 不可。終了時は `PrimitivePipeline::Finalize` で `ReleaseSharedGeometry`
     - プレビュー・反射・歪みの CB は初めて使う時に作る（`EnsurePreviewTransform`／`EnsureReflectionTransform`／`EnsureDistortionMaterial`）
     - 弾 1 発のバッファ作成は 7 本 → 2 本（変換・マテリアル）。Ring/Cylinder/Helix は今まで通り（Primitive のプレハブで使っている物は無い）
  3. Wave のモデル：`RailStagePart::CollectWavePrefabs`（prefab と child_prefab）→ `StagePlayScene` の降下中の初期化に段 `StagePlay/WavePrefabs`（1 フレーム 1 プレハブ）。`GameScene::PreloadPrefabModels` は弾のプレハブ（`bulletPrefabs`）も 1 段たどる。谷の障害物もここで読まれる（`StageStreaming` の先読みは読み込み済みで素通り）
  4. エフェクト：ループの 2 周目からはレンダラを使い回す（`ResetForLoop` で捨てない。向き・材質だけ設定し直す）。見た目の違いはループの境目で UV スクロールが 0 に戻らなくなることだけ。レンダラを作る所に `ARC_PROFILE_SCOPE("EffectInstance::CreatePrimitive")`
  - エンジン側の変更（ArcanaEngine へ同期が要る）：`Scene.h/.cpp`、`PrimitiveMesh.h/.cpp`、`PrimitiveInstance.cpp`、`PrimitivePipeline.cpp`、`EffectPrimitiveRenderer.cpp`、`EffectInstance.cpp`
  - **確認すること**：Development で雲の上からボス戦まで通し、`SceneManager::Update` の山が 16ms を超えないか。`InstantiatePrefab::AddPrimitive`／`UniqueName` の大きさ、11 秒の `AddObject3D`、30 秒おきの `UpdateInstances`（`EffectInstance::CreatePrimitive` が 2 周目から出ないこと）、降下中の `deferred_step name=StagePlay/WavePrefabs` の 1 フレームの長さ。見た目では敵弾・ボスの弾・スラスター・エフェクトの歪み／水面への映り込み
- **候補**：
  1. ② 実行時に出す物は連番のカウンタで名前を付ける（または名前を付けない）。手間小・見た目は不変
  2. ① 形ごとにメッシュを共有する（型＋パラメータでキャッシュ）、または弾をプールして使い回す。効果大・エンジンの変更（ArcanaEngine 同期）
  3. ③ ステージの開始時（HUB の降下の先読み）に Wave の全プレハブのモデルを読む
  4. ④ `EffectInstance::Update` を分けて測り、どのエフェクトかを特定する（エンジン）
  5. ⑥ 谷の区間の空をほかの区間と同じ青空にする（読み込みが無くなる。背景は青空＋雲の方針。L5 の値）
- **元**：11番 §6 S5（谷の担当の計測）

---

## 5. 実施済み

### 5.1 テクスチャロード：DirectStorage＋GDeflate＋pack 化

- **結果**（Development、全 .dds 94 枚・解凍後 108.8MB、各 5 回の中央値、ウォーム）：

  | 方式 | 実時間 | CPU サイクル |
  |---|---:|---:|
  | FS（個別ファイル） | 217.9ms | 434.4M |
  | Pack＋CPU 解凍 | 135.9ms | 274.9M |
  | **Pack＋DirectStorage（GPU 解凍）** | **83.5ms（2.61 倍速）** | **102.2M（24%）** |

- 詳細：`Documents/load_bench_result.md`

### 5.2 雲：板の雲とレイマーチの比較（判断の記録）

- 板の雲（smoke_00 の Plane）は**重なり画面 1 枚分 ≈ 0.04ms でほぼ線形**（100 枚 0.08ms → 800 枚 0.77ms）。高高度の雲海を埋めるなら 200〜400 枚で 0.2〜0.4ms、雲に近づくと 1〜2ms 以上に跳ねる見込み。
- レイマーチ（ゼノブレ式の面）は雲海の上で 0.31ms。**同じ桁で、近づいても量を増やしても一定**、雲を抜けられる → レイマーチを採用。
- 元：9番「実測」
