# 🤖 ArcanaProfiler 実装計画書

~ エンジンのボトルネックを自前計測で暴き、最適化を提案するプロファイラ ~

---

## 0. 位置づけ（ArcanaRemoteDev ファミリー）

司令塔 **ArcanaRemoteDev** の下にぶら下がる4ツールの1つ。

```
ArcanaAutoPlayer   … 自動検証
ArcanaProfiler     … 性能計測
ArcanaVirtualPad   … 手動操作
配布ランチャー     … 配布（未実装）
```

| ツール | 役割 |
|---|---|
| **ArcanaProfiler** | CPU/GPUの区間時間を計測 → 最遅区間を特定 → 最適化提案 |

**このファイルの範囲**：ArcanaProfiler本体（C++プロファイラ ＋ profile.log ＋ Python解析 ＋ ImGui表示）。
**第0層（エンジン共通基盤）は `ArcanaAutoPlayer.md` で定義済み・実装済み**。ArcanaProfilerはそれを共用する：
- **ログ基盤（SessionLogger）**：1セッション1フォルダ `Logs/YYYY-MM-DD_HHMMSS/`、カテゴリ別ファイル、6段階レベル。→ ArcanaProfilerは **`Profile` カテゴリ（profile.log）を1つ足すだけ**。
- **レベル制**：profile.log は高頻度なので Debug/ArcanaProfilerビルドでのみ出力（Release は出さない）。

**前提（合意済み）**：C++/Python。リポジトリはpublic。計測は「見るだけ」でゲーム挙動（乱数・dt）に触れないため、**ArcanaAutoPlayerの決定論リプレイと両立**する。

---

## 1. 目的と合格基準

**目的**：エンジンの各処理区間（Update/Draw/各マネージャー/シェーダ等）のCPU時間・GPU時間を継続計測し、ボトルネックを特定。最遅区間を Python/Claude に渡して**具体的な最適化を提案**する（将来は修正→PRまで自動化）。

**合格基準**：プロファイラを有効にして起動すると、毎フレーム各計測区間のCPU/GPU時間が `profile.log` に出る。Pythonが**最遅区間TopN**を抽出し、該当コード（`file:line`）を提示して最適化候補を出せる。ImGuiで区間別時間が**リアルタイム**に見える。

**スコープ**：v1は**計測・可視化・最遅区間抽出まで**。Claude連携の最適化提案は半自動（人が確認）、自動修正→PRは将来拡張。

---

## 2. 全体構成

```
[ゲーム実行(Debug/ArcanaProfilerビルド)]
   │  ARC_PROFILE_SCOPE("名前") / ARC_PROFILE_GPU_SCOPE(...) で区間を囲む
   ▼
Profiler(シングルトン) … CPU=QueryPerformanceCounter / GPU=D3D12タイムスタンプクエリ
   │  フレーム終端で集計
   ├──► profile.log（SessionLogger の Profile カテゴリ）
   └──► ImGui リアルタイム表示（区間別バー/テーブル/フレームグラフ）
            │
            ▼（オフライン）
   Python が profile.log を読み最遅区間TopN抽出 → file:line 提示 → Claudeが最適化提案
```

---

## 3. C++プロファイラ

### 3.1 計測の単位「区間（Section）」
- 1区間 = 名前付きのコード範囲。`__FILE__` / `__LINE__` を一緒に記録し、後で該当箇所へ飛べるようにする。
- **ネスト対応（階層プロファイル）**：区間はスタックで親子関係を持ち、`Update > SceneUpdate > Collision` のように木で集計する。
- 計測対象の自然な境界：`Framework::Update` / `Framework::Draw`、`SceneManager::Update/Draw`、各マネージャー（Sprite/Object3D/Particle/Skybox/Text/Line…）の `Update`/`Draw`、重い処理（Skinning、衝突判定、パーティクル更新など）。

### 3.2 CPU計測（QueryPerformanceCounter）
- `QueryPerformanceFrequency` で tick→ms 変換係数を起動時に1回取得。
- **RAIIスコープ**で計測：
  ```cpp
  { ARC_PROFILE_SCOPE("SceneManager::Update");  /* ... */ }   // ブロックを抜けた瞬間に区間時間確定
  ```
  - マクロ `ARC_PROFILE_SCOPE(name)` は内部で `ProfileScope` 一時オブジェクトを作り、コンストラクタで `QueryPerformanceCounter` 開始・デストラクタで終了し Profiler へ加算。`__FILE__`/`__LINE__` も渡す。
  - **Release では空マクロに展開**してオーバーヘッドゼロ（`#ifdef` ガード）。
- 同名区間がフレーム内で複数回呼ばれる場合は**回数と合計時間**を集計（例：弾100発の更新）。

### 3.3 GPU計測（D3D12タイムスタンプクエリ）
- `ID3D12QueryHeap`（`D3D12_QUERY_HEAP_TYPE_TIMESTAMP`）と readback 用バッファを `DirectXCore` 側に用意。
- 区間の前後で `commandList->EndQuery(heap, TIMESTAMP, idx)` を積む（begin用/end用の2スロット）。
  ```cpp
  { ARC_PROFILE_GPU_SCOPE(commandList, "Object3D::Draw"); /* Draw コマンド */ }
  ```
- フレーム末に `ResolveQueryData` → readback バッファへコピー。
- **GPUは非同期**なので、その場で待たず **1〜2フレーム遅延でリードバック**（フェンス待ちを避ける）。
- `commandQueue->GetTimestampFrequency()` で tick→ms 変換。
- ⚠️ タイムスタンプは同一キュー内で有効。コピーキュー/コンピュートキューを跨ぐ計測は別管理。

### 3.4 オーバーヘッドと安全性
- QPCは軽量。GPUクエリはリードバック遅延で隠す。計測が**フレーム時間を歪めない**ことを優先。
- Profiler は**メインスレッド前提**（区間スタックの順序保証のため）。
- 計測は乱数・dt・ゲーム状態に一切触れない → **リプレイ決定論に影響しない**。

---

## 4. profile.log（フォーマット）

- SessionLogger の **`Profile` カテゴリ**を新設（`profile.log`）。レベルは高頻度ゆえ `Trace`（Debug/ArcanaProfilerビルドのみ）。
- 1フレーム複数行（区間ごと）。1行1レコード（人間もPythonも読める）。
  ```
  frame=1234 section=SceneManager::Update depth=1 calls=1 cpu_ms=1.234 gpu_ms=0.000 file=SceneManager.cpp line=47
  frame=1234 section=Object3DManager::Draw depth=2 calls=1 cpu_ms=0.210 gpu_ms=2.880 file=Object3DManager.cpp line=88
  ```
- `depth` で階層、`calls` で同名集約回数、`cpu_ms`/`gpu_ms` で内訳。
- フレーム区切りが分かるよう、行頭の `frame=` を必ず付ける（SessionLoggerの時刻prefixも付く）。

---

## 5. Python解析 ＋ 最適化提案

- `profile.log` を読み込み（tail も可）、区間別に **平均 / 最大 / 95%tile / 累積 / 呼び出し回数** を集計。
- **最遅区間TopN**を抽出し、`file:line` 付きで提示。CPU優位／GPU優位を区別。
- フレーム時間予算（例：16.6ms@60fps / 4.16ms@240fps）に対する各区間の割合を出す。
- **Claude連携**：最遅区間のコードを読ませ、`Project/CLAUDE.md` のパフォ指針（描画コール削減・定数バッファまとめ・SRVバッチ化・ヒープ確保削減・SIMD・`std::move`・コンパイル時計算 等）に沿った**最適化候補**を出させる。
  - v1：提案まで（人が採否を判断）。将来：`/prompt` 経由で「修正→ビルド→PR」まで自動化（ArcanaAutoPlayerの自動修正トラックと共通）。

---

## 6. ImGui リアルタイム表示

- `USE_IMGUI` ガード。`ImGuiManager` に ArcanaProfiler ウィンドウを追加。
- 表示内容：
  - 区間別テーブル（名前 / CPU ms / GPU ms / calls / 親子インデント）
  - フレーム時間の折れ線グラフ（直近Nフレーム）
  - CPU/GPU の内訳バー、予算超過区間のハイライト
- ライブ計測なので「今どこが重いか」を即確認 → profile.log と合わせてオフライン解析。

---

## 7. 実装順（依存関係）

```
1. profile.log カテゴリ追加（SessionLogger に Profile を1つ足す）
2. CPUプロファイラ：ProfileScope(RAII) + ARC_PROFILE_SCOPE マクロ + Profiler シングルトン
   → Framework / SceneManager / 主要マネージャーに計装。フレーム末に profile.log へ
3. ネスト/階層集計（区間スタック、depth・calls 集約）
4. GPUタイムスタンプクエリ（QueryHeap + Resolve + 1〜2フレーム遅延リードバック）
5. ImGui リアルタイム表示
6. Python：profile.log → 最遅区間TopN抽出（file:line 提示）
7. Claude連携：最遅区間のコードを読んで最適化提案（将来：修正→PR）
```

各ステップは「ビルド通過」を関門に、小さくコミットして進める。Release で完全無効化（マクロ空展開）を常に確認する。

---

## 8. 共通設計メモ

- **第0層共用**：ログ基盤（SessionLogger / レベル制 / 1セッション1フォルダ）をそのまま使う。profile.log は他カテゴリ（state/event/input…）と同じセッションフォルダに並ぶので、ArcanaAutoPlayerの異常ログと**時刻で突き合わせ**できる（「カクついた瞬間に何が重かったか」）。
- **既存KPIログとの関係**：`Framework` の起動時KPI（loadTime/VRAM/RAM/CPU、1回出力）は"起動時スナップショット"。ArcanaProfilerは"毎フレーム継続計測"で役割が違う。両立。
- **ビルド構成**：Debug/Development では計測ON、Release ではマクロ空展開で完全OFF。必要なら専用の `ArcanaProfiler` 構成 or `USE_ARC_PROFILER` マクロを切る。
- **決定論との両立**：計測はゲーム状態に触れないので、ArcanaAutoPlayerの記録/リプレイと同時に走らせても再現性を壊さない。
- **他ツールとの関係**：profile.log とログ基盤は 配布ランチャー（クラッシュ報告）/ ArcanaAutoPlayer（異常検知）と同じ土台。最適化提案の自動化はArcanaAutoPlayerの自動修正トラックと共通の `/prompt` 経路を使う。

---

## 9. 実装着手メモ（2026-06-14 設計確定 / 2026-06-16 並行制約を解除）

当初は別PCの「エフェクトエディタのゲームからの独立」と並行する前提で衝突回避（ImGui後回し等）を組んでいたが、**エフェクトエディタ側のAIエフェクト生成が困難でその作業を進めない判断となり、並行制約は解除**（2026-06-16）。よって **計画書 §7 の通常順（ImGuiを含む 1→7）でそのまま実装してよい**。ImGuiManager / ParticleManager のmerge衝突懸念も気にしなくてよい。

> 調査で判明した恒久的な事実（並行と無関係に有効）: エンジンのライブラリ化リファクタで **エンジン汎用コードは `EngineCore.vcxproj` に集約済み**。SessionLogger / RandomGenerator / CrashHandler / ReplaySystem / DirectXCore / 各Manager / Effect系すべて EngineCore 所属。**ArcanaProfiler の新規ファイルも `EngineCore.vcxproj`（と `.filters`）に追加する**（`CG2_0_1.vcxproj` ではない）。`Framework` は Effect系を一切含まず、`Game/Scene/SceneManager` も EffectManager 非参照＝ArcanaProfiler計装はクリーン。

### 確定事項
- **ブランチ**: master から `Engine_ARC_PROFILE_00` を新規に切る。
- **有効化**: 専用マクロ **`USE_ARC_PROFILER`**。**Debug / Development 構成のみ** `PreprocessorDefinitions` に `USE_ARC_PROFILER` を追加、**Release には入れない**。`ARC_PROFILE_SCOPE`/`ARC_PROFILE_GPU_SCOPE` は `#ifdef USE_ARC_PROFILER` で本体、未定義時は `((void)0)` に空展開（オーバーヘッドゼロ）。ArcanaAutoPlayer の `_DEBUG` とは独立に制御。
- **配置**: 新規フォルダ **`GameEngine/Profiling/`** に `Profiler.{h,cpp}` ＋ マクロヘッダ（`ARC_PROFILE_SCOPE`/`ARC_PROFILE_GPU_SCOPE` 定義。`__FILE__`/`__LINE__` をトークン連結で一意名に）。**`EngineCore.vcxproj` と `EngineCore.vcxproj.filters`** に `<ClCompile>`/`<ClInclude>` 追記（→ユーザーへ報告）。
- **SessionLogger 連携**: `SessionLogger::Category` に **`Profile`** を1個追加（`Session` の後、`kCount` の前）→ `profile.log`。レベルは `Trace`（高頻度。`USE_ARC_PROFILER` ビルドでのみ書き出し）。`SessionLogger.h` の enum へ1行＋`SessionLogger.cpp` のファイル名テーブルへ1行。
- **計装対象（v1）**: `Framework::Update/Draw` → `SceneManager::Update/Draw` → 主要マネージャー（Sprite / Object3D / Particle / Skybox / Text / Line）の `Update/Draw`。各所は `ARC_PROFILE_SCOPE("名前")` を関数先頭に1行入れるだけ。Effect系（EffectManager等）の計装はv1スコープ外＝必要になれば後で追加。

### 実装順（計画書 §7 通常順）
1. `profile.log` カテゴリ追加（SessionLogger に `Profile`）
2. CPUプロファイラ（`ProfileScope` RAII ＋ `ARC_PROFILE_SCOPE` マクロ ＋ `Profiler` シングルトン）→ Framework/SceneManager/主要マネージャーに計装、フレーム末に profile.log へ
3. ネスト/階層集計（区間スタック、`depth`・`calls` 集約）
4. GPUタイムスタンプクエリ（`DirectXCore` に QueryHeap ＋ Resolve ＋ 1〜2フレーム遅延リードバック）
5. ImGui リアルタイム表示（`ImGuiManager` に ArcanaProfiler ウィンドウ追加。`USE_IMGUI` ガード）
6. Python：profile.log → 最遅区間TopN抽出（`file:line` 提示）。`tools/Python/` に新規（vcxproj不要）
7. Claude連携（最遅区間のコードを読んで最適化提案。将来：修正→PR）

各ステップ「ビルド通過」を関門に小さくコミット。Release で空展開＝完全OFFを毎回確認。

### 新規チャットでの始め方
1. このPCで master を最新化 → `Engine_ARC_PROFILE_00` を切る。
2. ステップ1（SessionLogger に `Profile` カテゴリ）から着手。新規 `Profiler.{h,cpp}` 作成時は配置・命名を最終確認のうえ **`EngineCore.vcxproj`/`.filters`** 追記を報告（Project/CLAUDE.md ルール）。

---

## 10. Live/Net モード拡張（ArcanaVirtualPad 連携・2026-07-14 確定）

**背景**: ArcanaVirtualPad（スマホ遠隔操作）の遅延計測を、別ツールにせず **ArcanaProfiler の拡張**として実装する。既存の区間プロファイラ（CPU=QPC / GPU=D3D12 タイムスタンプ）に、**入力到達→表示までの input-to-photon 遅延**という新しい計測軸を足す。詳細設計は `ArcanaVirtualPad.md` を参照。

### 10.1 位置づけ
- 既存 ArcanaProfiler（§1-9）= エンジン内の**区間別 CPU/GPU 時間**プロファイラ。純粋に「どの処理が重いか」。
- 本拡張 = **1つの入力が受信されてから画面に出るまで**の遅延を分解。フレーム境界（受信 t2 / 表示 t3）にタイムスタンプを刻む。
- 両者は同じ `Profiler` シングルトンと同じ GPU タイムスタンプ resolve を共有する（二重に GPU クエリを積まない）。

### 10.2 計測項目
- `engine_ms = t3 − t2`（受信→表示。**PC 単一 QPC**。クロック跨ぎ減算はしない ＝ `ArcanaVirtualPad.md §6`）。
- そのフレームの `cpu_ms` / `gpu_ms`（既存の区間集計から流用）。
- 配信負荷（fps / encode_ms / skipped_pct / bitrate）は **OBS WebSocket `GetStats` をサーバ側で取得**（エンジンでは測らない。`live_control.py` の `obsws_python` 統合を再利用）。

### 10.3 エンジン側の追加
- **`SessionLogger` に `Net` カテゴリ**を追加（`Profile` の隣）→ `net.log`。1行1レコードで `seq=.. t2_ns=.. t3_ns=.. cpu_ms=.. gpu_ms=..` を出力。
  - profile.log / state.log / net.log が**同一セッションフォルダ**に並ぶので、「カクついた瞬間（profile.log の重い区間）と入力遅延（net.log）」を時刻で突合できる。ArcanaAutoPlayer の異常ログとも突合可能。
- **t3 の確定点**: `Framework::Run` の Draw→Present 直後（`ARC_PROFILE_END_FRAME` 付近）。既存 GPU タイムスタンプの 1〜2 フレーム遅延リードバックに相乗りして gpu_ms を得る。
- **ガード**: 遅延計測は ArcanaVirtualPad の `USE_VIRTUAL_PAD` 側に属する（Net 入力口とセット）。ArcanaProfiler 本体の `USE_ARC_PROFILER` とは独立に切れる。GPU タイムスタンプ基盤だけを共有する。

### 10.4 ImGui 表示（ArcProfilerWindow 拡張）
- 既存の区間テーブル/フレームグラフに、**input-to-photon の折れ線（engine_ms）**タブを追加。
- ライブ操作中に「今の入力遅延」が見える → net.log と合わせてオフライン解析。

### 10.5 決定論との両立
- §8 と同じ原則: 計測は乱数・dt・ゲーム状態に触れない。ただし **ライブ遠隔操作中は `ReplaySystem` の Record と排他**（ネットワーク入力を注入するため。ArcanaVirtualPad 側で制御）。純粋な計測のみなら従来通り決定論を壊さない。

関連: `ArcanaVirtualPad.md`（本拡張を使う側の全体設計）
