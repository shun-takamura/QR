# コーディング規約（詳細）

`Project/CLAUDE.md` の「コーディング規約」を補う、テーマごとの詳しい決まり。コードを書く・直す前に、関係する章を読む。

## 章の足し方

- 1 テーマ = 1 章（`## N. 題名`）。番号は続きから振り、下の目次に 1 行足す。
- 各章は「決まり」→「やり方」→「このプロジェクトでの例」→「対象外」の順に書く。
- 例はファイル名と表の名前で示す（行番号は変わるので書かない）。

## 目次

1. [データ駆動](#1-データ駆動)
2. [調整データの外部ファイル化](#2-調整データの外部ファイル化)
3. [関数化](#3-関数化)
4. [引数の const 参照](#4-引数の-const-参照)
5. [new/delete 禁止](#5-newdelete-禁止)
6. [マジックナンバー撲滅](#6-マジックナンバー撲滅)
7. [エンジンnamespace](#7-エンジンnamespace)
8. [命名規則](#8-命名規則)
9. [警告ゼロ](#9-警告ゼロ)

---

## 1. データ駆動

### 決まり

- **処理が同じでデータだけが違う if/else・switch は書かない。** データを構造体にまとめて表にし、添字か名前で引く。
- **呼ぶ側で分岐しない。** 「種類 → 値」を引く関数か表を 1 か所に置き、呼ぶ側はそれを使うだけにする。
- **調整値・組み合わせはできるだけファイル（JSON）に出す。** コードを直さずに変えられるようにする。
- 種類ごとに**処理そのもの**が違う時は、表ではなくインターフェース（仮想関数）で分ける。呼ぶ側は種類を見ない。
- 関数の切り出しと組み合わせる。表を引く所・JSON を読む所はそれぞれ小さな関数にする。

### なぜ

- 分岐が増えるほど読みにくく、直す時に全部の枝を見る必要がある。
- 同じ処理の写しが増え、片方だけ直して食い違う（実際に、TimeGroup の名前の一覧が 4 か所にあり 1 か所だけ `Effect` が抜けていた）。
- 種類を足すたびに分岐を全部探して足すことになり、足し忘れが起きる。
- 表になっていれば、値だけを並べて確かめられる。

### やり方

1. **enum ⇔ 名前**
   - enum の並びと同じ順の `const char*` 配列を、enum の隣に置く。
   - 名前への変換・名前からの変換は、`GameEngine/Utility/EnumNameTable.h` の `EnumNameTable::ToName` / `FromName` を通す。
   - ImGui のコンボにも同じ配列を渡す。名前の一覧を別に書かない。
2. **表と enum の数をそろえる**
   - 添字で引く表には `static_assert(std::size(表) == static_cast<std::size_t>(Enum::Count), "...")` を付ける。
   - enum を足して表を足し忘れたら、コンパイルで止まる。
3. **種類 → 値の表**
   - 値の組を構造体にして配列に並べる。
   - 構造体のメンバを選ぶ時は、メンバへのポインタ（`float T::*`）を使う。
4. **名前 → 作り方の表**
   - `{ 名前, 作る関数 }` の配列にして、前から探す。
   - 作る関数には、キャプチャなしのラムダか関数を入れる。
5. **JSON に出す調整値**
   - 置き場・読み書きの関数・保存の決まりは、第 2 章「[調整データの外部ファイル化](#2-調整データの外部ファイル化)」に従う。

### このプロジェクトでの例

- **enum ⇔ 名前**
  - `TimeGroup.h`、`BillboardMode.h`、`EntityTag.h`（`kEntityTagInfos`：名前と色）、`GameActions.h`、`Prefab.h`、`Collider.h`、`LoadoutState.h`
  - 本体の変換は、どれも `EnumNameTable` を通している。
- **敵の行動**
  - `Resources/Json/Tuning/EnemyBehavior.json` に、`enemyType` と `movement` の組から積むコマンド列を決めるルールを書く。
  - `EnemyCommandFactory.cpp` の `kCommandTable` で、コマンド名から作り方を引く。
- **ボスの攻撃の選び方**
  - `Resources/Json/Tuning/BossAttack.json` に、クールタイムなどの値と、攻撃の重み・予兆・弾数を書く。
  - `BossIdleState.cpp` の `kAttackTable` で、攻撃名から作り方を引く。
- **レアリティの色**：`Resources/Json/Tuning/Loot.json` の `rarityColors` を、`LootCatalog::GetRarityColor` で引く。
- **段階の長さ**：`BossGravityOrb.cpp` の `kPhaseDurations`（メンバへのポインタの表）。
- **シーンの生成**：`SceneFactory.cpp` の `kSceneEntries`（シーン名と作り方の表）。
- **種類ごとに処理が違う例**
  - `Game/Scene/Hub/LoadoutTab.h` に、装備画面のタブ（メイン武器・盾・飛行ユニット）を `LoadoutTab` として作った。
  - `LoadoutScreen` はタブの種類で分岐しない。

### 対象外

- **状態遷移の switch**（`phase_`・`state_` で処理そのものが変わるもの）。これは表にしない。
  - 大きくなったらステートパターンなどで分ける（例：ボスの `IBossState`）。
- **条件が 1〜2 個で、データの違いではない分岐**（範囲チェック、null チェックなど）。
- **ImGui のスライダーの最小・最大・刻み。**

---

## 2. 調整データの外部ファイル化

### 決まり

- **ゲームの手触りを決める値はコードに埋めない。** 速さ・時間・距離・ダメージ・確率・色・カメラ・UI の配置は JSON に出し、コードを直さずに変えられるようにする。
- **置き場は `Resources/Json/Tuning/`。** 持ち主のクラスが決まっている値は、その持ち主の JSON（または持ち主の欄）に入れ、同じ値を 2 か所に書かない。
- **読み書きは `GameEngine/Utility/Json/JsonTuningIO.h` の `JsonTuning` だけを使う。** ファイルを読む・保存する・キーを読む関数を、クラスごとに書かない。
- **キーと変数の組は 1 か所（Visit）にだけ書く。** 同じ一覧を読みと書きの両方に通し、読みと書きでキーがずれないようにする。
- **ImGui で変えられる値は、必ず保存できるようにする。** Save ボタンを付けるか、StagePlay の自動保存（`changed`）に乗せる。閉じたら消える調整 UI は作らない。
- **キーが無い・型が違う時は、コードの初期値のまま。** エラーにしない。コードの初期値と JSON の値は同じにしておく。
- JSON の読み書きは自作の `JsonValue` / `JsonParser` / `JsonWriter` だけで行う（外部ライブラリは使わない）。バイナリにはしない。
- 読むのは起動時かオブジェクトを作る時（と ImGui の Load ボタン）だけで、毎フレームは読まない。
- パスは組み立てず、フルパスの文字列を定数で書く。

### なぜ

- プランナーがコードを読まずに、ファイルとツールだけで値を変えて保存できる。
- 同じ「読む・保存する」の写しが 17 か所以上にあり、字下げや例外の扱いがそろっていなかった。
- ImGui で詰めた値がゲームを閉じると消え、コードに写し直す手間と写し間違いが起きていた。

### やり方

1. **ファイルを読む・書く**
   - `JsonTuning::LoadFile(パス, 読み込み先)`：ファイルが無い・読めない時は false。
   - 読んだ値は必ず `const JsonValue&` で引く。const でない `operator[]` は、無いキーを足してしまう。
     ```cpp
     JsonValue loaded;
     if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
         return;
     }
     const JsonValue& root = loaded;
     ```
   - `JsonTuning::SaveFile(パス, 値)`：フォルダが無ければ作り、字下げ 2 で書く。今のファイルの `_comment` は引き継ぐ（保存で説明が消えない）。
2. **キーと変数の一覧（Visit）**
   - 構造体にまとまっている値は、構造体にメンバ関数 `template <class Visitor> void Visit(Visitor& v)` を書き、`v("キー", メンバ);` を並べる。
     - 読む：`JsonTuning::Load(json, 構造体)`。書く：`json = JsonTuning::Save(構造体)`。
     - GPU の定数バッファの構造体に足してもよい（メンバ関数はメモリの並びを変えない）。実行中に決まる値（位置など）は並べない。
   - クラスのメンバのままの値は、`template <class Self, class Visitor> static void VisitTuning(Self& self, const Visitor& visitor)` を書く。
     - 読む：`VisitTuning(*this, JsonTuning::Reader(json))`。書く：`VisitTuning(*this, JsonTuning::Writer(json))`。
   - 型は float・int・bool・std::string・Vector2/3/4。色は Vector4（`[r, g, b, a]`）で書く。
   - 1 つだけ読む時は `JsonTuning::ReadFloat` / `ReadInt` / `ReadBool` / `ReadString` / `GetFloat`、書く時は `WriteFloat` / `WriteInt`。
3. **部品の欄**
   - シーンの JSON に部品の欄を作る時は、部品に `LoadTuning(const JsonValue&)` / `SaveTuning(JsonValue&) const` を持たせ、シーンが `root["欄の名前"]` を渡す。
   - シーンの調整値を読んだ後に作る部品（後回しの初期化など）は、作った直後に自分の欄を読む。
4. **ImGui からの保存**
   - StagePlay の部品は `OnImGui(bool& changed)` にし、値を確定した所で `changed |= ImGui::IsItemDeactivatedAfterEdit();` とする。`changed` が立つと StagePlay.json に自動で保存される。
   - それ以外は「Save」「Load」のボタンを付ける。
5. **ファイル単位の UI の配置**
   - 定数がまとまっている UI のファイルは、無名名前空間に配置の構造体（Visit 付き）と、その変数を 1 つ置く。
   - 定数を参照していた所は、その変数のメンバに置き換える。読むのはシーン・部品の初期化か LoadTuning。
6. **新しい JSON を作る時**
   - 中身はコードの初期値と同じにする。数が多い・入れ子が深いものは、手で書かずにゲームの Save ボタンで書き出す。
   - `_comment` に各キーの意味と単位を書く（各キーの意味がコードの構造体に書いてある時は、構造体の名前を書けばよい）。

### このプロジェクトでの例

- **共通の関数**：`GameEngine/Utility/Json/JsonTuningIO.h` の `JsonTuning`（`LoadFile`・`SaveFile`・`Reader`・`Writer`・`Load`・`Save`）。
- **構造体の Visit**
  - `AttractMode.h` の `Settings` → `Resources/Json/Tuning/AttractMode.json`。
  - `WaterSurface.h`・`CloudLayer.h` の `Params`（タイトル・ボス戦の床の水・雲海で使う）。
  - `IBossState.h` の `BossMeleeParams` など行動ごとの構造体 → `BossAttack.json` の `actions` 欄（攻撃・接近・飛び越え・咆哮・ひるみ）。
- **クラスの VisitTuning**
  - `TitleScene.cpp` → `Title.json`。
  - `BossClearSequence.cpp`・`StageClearBanner.cpp`・`BossLockOnMarker.cpp`・`StripeTransition.cpp`。
  - `StagePlayScene.cpp` の `VisitBossHpBarTuning` → `StagePlay.json` の `bossHpBar` 欄。
- **部品の欄**：`StagePlay.json` の `clearSequence`・`bossLockOnMarker`・`bossWater`（`bossWater` と `bossLockOnMarker` は後から作るので、作った直後に自分の欄を読む）。
- **UI の配置**：`ResultScene.cpp` の `ResultLayout` → `Result.json`、`LoadoutScreen.cpp` の `LoadoutLayout` → `Hub.json` の `loadoutScreen.layout`、`CockpitConsole.cpp` の `ConsoleLayout`、`LaunchControlBoard.cpp` の `LaunchBoardLayout`。

### 対象外

- **計算のための定数**：イプシロン・0 割りよけの下限・成分の数・配列の大きさ・ビット演算・単位の換算（秒 ⇔ 分など）・数学の定数。
- **メッシュや点の分割数**（ループの回数で、見た目の調整ではないもの）。
- **JSON にキーが無い時の既定値**（`kDefault…`・`kFallback…`）。既定値そのものはコードに残す。
- **ImGui のスライダーの最小・最大・刻み、メンバの初期値、添字。**
- **アニメーションの代わりのポーズの形**（ボスの腕の構えの角度と寄る時間など）。モーションのデータとして扱う。
- **文字列**（画面の文言・エフェクト名・サウンド名）。
- **開発用のシーン**（DemoScene）と、シーンと一緒に保存される値（カメラのキー・スプライン・プレハブ）。

---

## 3. 関数化

### 決まり

- **同じ処理を 2 か所に書かない（OAOO：Once And Only Once）。** 3 行以上の同じ並びがもう 1 か所にあったら、関数にまとめて両方から呼ぶ。
- **置き場は「使う範囲がいちばん狭い所」にする。**
  - 1 つの関数の中だけで繰り返す → ラムダ。
  - 1 つのファイルの中だけ → 無名名前空間の関数。
  - 1 つのクラスの中だけ → private のメンバ関数。
  - 派生クラスどうしで同じ → 基底クラスの protected のメンバ関数。
  - いくつものクラス・ファイルで同じ → 共通の関数（名前空間の関数・static 関数）。ゲームに依存しない物はエンジン（`GameEngine/`）へ置く。
- **型だけが違う写しはテンプレートにする。** Vector2 / Vector3 / Vector4 版を別々に書かない。
- **数学の関数は `GameEngine/Math/` に集める。** 補間・イージング・クランプ・ベクトル演算・曲線を、各ファイルの無名名前空間に書かない。使う前に `MathUtility.h`・`Easing.h`・`Quaternion.h` に同じ物が無いか探す。
- **まとめる時は振る舞いを変えない。** 写しの間に小さな違いがあったら、引数にして残す（違いを消さない）。消せない違いがある物は、まとめない（下の「対象外」）。
- **1 つの関数は 150 行までにする。** 超えたら、処理のまとまり（段取りの 1 段・ImGui の 1 欄）ごとに関数へ分ける。分けた後の元の関数は「何を・どの順で」だけが読める長さにする。
  - 分けた関数の置き場も上と同じ。メンバを触る物は private のメンバ関数、触らない物は無名名前空間の関数にする。
  - いくつもの値を受け渡す時は、小さな構造体にまとめる（引数を 5 個も 6 個も並べない）。
  - Debug だけの UI は、分けた関数の定義も同じ `#ifdef`（`_DEBUG`・`USE_IMGUI`）で囲む。
- **新しいファイルにまとめる時は、プロジェクトに登録する。** `GameEngine/` 配下は `ArcanaEngine.vcxproj`、`Game/` 配下は `CG2_0_1.vcxproj` と、それぞれの `.filters` に足す。

### なぜ

- 写しは片方だけ直されて食い違う。読み込みの手順・GPU の作り方・JSON のキーの写しは、食い違うと見つけにくい不具合になる。
- 同じ並びを何度も読ませると、違う所（本当に大事な所）が埋もれる。
- 共通の関数にしておけば、直す・速くする・ログを足す時に 1 か所で済む。
- 何百行もある関数は、どこで何をしているかを追うだけで時間がかかる。関数の名前が目次になれば、直す所へすぐ行ける。

### やり方

1. **写しを探す**
   - 似た名前の関数（`ReadNode`・`CreateRootSignature`・`LoadXxx`）を grep し、中身を見比べる。
   - 長い関数の中で、変数名だけ違う同じ並び（カメラの動かし始め、モデルの読み込みの後始末など）を探す。
2. **関数内の繰り返し → ラムダ**
   - キャプチャは使う物だけにする（`[&]` で全部取らない時は、名前を並べる）。
   - ラムダが長くなる・ほかの関数でも使うようになったら、メンバ関数に上げる。
3. **クラス内・ファイル内の写し → private のメンバ関数・無名名前空間の関数**
   - ヘッダに宣言を足す時は `/// <summary>` と `<param>`・`<returns>` を付ける。
   - メンバを読むだけの物は `const` にする。メンバを触らない物は無名名前空間に出す。
4. **型違いの写し → テンプレート**
   - 成分ごとの計算は `MathDetail::ComponentWise` で書き、Vector2/3/4 を 1 本で扱う。
   - テンプレートを .cpp の中でしか使わない時は、定義を .cpp に置いてよい（ヘッダを重くしない）。
5. **いくつものクラスの写し → 共通の関数**
   - 状態を持たない物は名前空間の関数、デバイスなど持ち主のある物は持ち主のクラスの static 関数にする。
   - 失敗時の扱い（ログ・assert）がそろっていなかったら、いちばん丁寧な物（null チェックのある物）に合わせる。
6. **定数・文字列の写し**
   - 同じパス・同じ定数を何か所にも書かない。共通のヘッダに `inline constexpr` で 1 つ置く。
7. **JSON のキーの写し**
   - 読みと書きで同じキーを並べない。第 2 章の Visit（`VisitTuning`・`Visit`）を使う。部品の構造体は `Part(キー, 構造体)` で入れ子にする。
8. **長い関数を分ける**
   - 見出し（`// ----`・`SeparatorText`・`CollapsingHeader`）や空行で区切られたまとまりを、そのまま 1 つの関数にする。名前はまとまりの見出しから付ける。
   - まとまりの外で作った変数を中で使う時は、引数で渡す。中で作って外で使う物は、戻り値（いくつもあれば構造体）で返す。
   - `changed` のような「書き換えたら true」は `bool&` で渡すか、`bool` を返して呼ぶ側で `|=` する。
   - 早く戻る（`return`）所は、分けた関数の戻り値か、呼ぶ側の条件にして、元と同じ所で止まるようにする。
   - 分けるだけにとどめ、並びや計算は変えない。ついでに直した所（括弧の無い `if` など）は、振る舞いが変わらない物だけにする。

### このプロジェクトでの例

- **数学（テンプレート）**：`GameEngine/Math/MathUtility.h` の `Add`・`Subtract`・`Scale`・`Dot`・`Lerp`・`CatmullRom`・`CubicBezier`（Vector2/3/4 を 1 本で扱う）、`Easing.h` の `Clamp01`・`SmoothStep01`・`Progress01`・`SpanProgress01`。各ファイルにあった補間・イージングの写しはここへ移した。
- **モデルの読み込み**
  - `GameEngine/Graphics/Object3D/MeshAssetReader.h`：.mesh のヘッダ・submesh・.mat のテクスチャのパスを読む、DirectStorage のバッファを作る。`ModelInstance`・`AnimatedModelInstance`・`AnimatedMeshCache` で共通。
  - `GameEngine/Graphics/Object3D/AssimpModelReader.h`：assimp の頂点・インデックス・拡散テクスチャ・ノード階層を読む。`ModelInstance`・`AnimatedModelInstance` で共通（スキニングの重みはアニメ側だけに残す）。
  - `TextureManager` の `LoadTextureOrWhite`・`LoadLinearTextureOrClear`（テクスチャが無い時は白・空にする）。
- **描画のパイプライン**
  - `DirectXCore::CreateRootSignature`：ルートシグネチャのシリアライズと作成（30 か所以上の写しをまとめた）。
  - `GameEngine/Graphics/BlendModeDesc.h`：ブレンドモード別の設定。`Object3DManager`・`SpriteManager`・`ParticleManager`・`GPUParticleManager`・`PrimitivePipeline` の各 `BlendMode` は並びをそろえ、`static_assert` で確かめる。
  - `GameEngine/Graphics/Primitive/GlowRibbon.h`：光る帯のメッシュの作り方と頂点の書き方（エーテルの柱・エーテルの糸・カタパルトの雷で共通）。
  - `GameEngine/Graphics/DefaultTextures.h` の `kWhite`（白の 1×1 テクスチャのパス）。
- **基底クラスへ上げた例**：`GameScene` の `SetSceneViewport`・`BindSceneTarget`・`DrawSkybox`・`BeginSceneObjects`（StagePlay / Title / Hub / Demo の描画の準備）。
- **クラス内のメンバ関数**
  - `ModelInstance::DrawAllIndices`、`AnimatedModelInstance::DrawSubmeshes`・`DrawAllIndices`（通常・スキニング・ID・影のパスで共通）。
  - `GameScene::MakeBulletRuntime`・`RegisterBullet`（自機の弾と敵の弾）、`RailStagePart::SpawnWaveAtPositions`・`AttachWaveControllers`。
  - `SoundManager` の `Start2DSound`・`CreateVoiceWithBuffer`、`BaseTransition::BeginCover`、`BossStagePart::ComputeAwayFromAttacker`。
- **ラムダ**：`ShatterlinePart.cpp` の `beginCamMove`、`StripeTransition.cpp` の `refreshStripes`、`GameScene.cpp` の `finishModel`・`applyModelDesc`。
- **長い関数を分けた例**
  - 段取り：`StagePlayScene::Initialize`（パーツを作る・カメラと空・後回しの初期化・スタート演出）、`StagePlayScene::UpdatePlayerDamageAndUI`（当たりを探す・ガード・受ける を `IncomingHit` で受け渡す）、`StagePlayScene::Update`、`SkinCluster` の作成（無名名前空間の関数）、`TextureManager` のテクスチャ読み込み。
  - ImGui：`EffectComponentEditable::OnImGuiInspector`（部品の種類ごと）、`StagePlayScene::OnImGuiTuning`、`SceneEditorWindow::OnDraw`（アセットの欄ごと）、`RailStagePart::DrawWaveEditorUI`（一覧で押されたボタンを `WaveListOps` で受け渡す）、`Gizmo::Draw`（判定・描画・ドラッグ）。
- **ゲーム側の共通**：`Game/Score/CatalogFile.h`（装備のカタログの読み書き）、`Cockpit/CockpitScreenBoard` の static 関数（表示板のテクスチャとモデルを作る。HUB の `HatchSign` でも使う）、`ImGUIManager/ImGuiInputString.h`（std::string を ImGui で編集）。

### 対象外

- **読み方が違う JSON**：`WaveDef`（古いキーも読む）、`PrefabManager` の本体の読み書き（保存の時に既定値を省く）。読みと書きを 1 本にすると、出力が変わる。
- **まとめるとタイミングが変わる物**：`BossAttackRanged` の連射（まとめると 1 フレームずれる）。
- **ホストのインターフェースが違う数行の写し**：ボス戦とレールの `GetLootCollectPoint`（6 行ほど。まとめるとインターフェースが増える）。
- **失敗時に止まらずに戻る物**：`FracturedMeshRenderer` のルートシグネチャ（失敗したら描かずに戻る）。共通の関数は assert で止めるので使わない。
- **PSO の残りの設定**（入力レイアウト・ラスタライザ・深度）。描く物ごとに値が違い、まとめても引数が増えるだけになる。
- **include の並び、ImGui の static な入力バッファ**、ImGui のウィジェットを並べる所。
- **開発用のシーン**（DemoScene）の中だけの繰り返しと、`DemoScene::Update` の長さ。
- **150 行を超えても分けない関数**
  - `StagePlayScene::VisitTuning`：JSON のキーと変数の一覧。1 か所に並んでいることに意味がある（第 2 章）。分けると、キーを探す所が増える。
  - `Inverse`・`MakeAffineMatrix`（`MathUtility.cpp`）：行列の成分を展開して書いた式。分けると式が追いにくくなるだけで、何も読みやすくならない。
  - `PostEffect::CreateRootSignatures`・`Object3DManager::CreateRootSignature`：ルートシグネチャのレジスタを並べた表。並びそのものが仕様なので、1 か所で見られる方がよい。

---

## 4. 引数の const 参照

### 決まり

- **8 バイト（64bit）を超える型の引数は、読むだけなら `const T&` で受ける。** `std::string`・`std::vector`・`Vector3`・`Vector4`・`Matrix4x4`・`Quaternion`・`Transform`・中身の大きい自作の構造体が対象。
- **8 バイト以下の型は値で受ける。** 参照は中ではポインタ（x64 では 8 バイト）なので、8 バイト以下を const 参照にしても軽くならず、値を読むたびに参照先を見に行く分だけ遅くなる。
  - 組み込みの型（`bool`・`char`・`short`・`int`・`float`・`double`・`uint32_t`・`size_t` など）、enum、ポインタ、整数の別名（`EffectHandle` など）。
  - **8 バイトまでの小さな構造体**：`Vector2`・`ImVec2`・`PhysicalBinding`・`JsonWriter::Options`（bool と int）・`PlayerInvincibility`（bool が 4 つ）など。
- **書き換えない参照の引数には必ず `const` を付ける。** `const` の無い参照は「この関数は引数を書き換える」という意味になる。書き換えて返す引数は `T&`（`out…` の名前）、null を許すならポインタにする。
- **受け取って持つ引数は、値で受けて `std::move` する。** メンバやコンテナにしまう引数を `const T&` にすると、コピーが 1 回増える。値で受けたら、最後に使う所で必ず `std::move` する。
- **コピーに処理が付く型は、8 バイトでも const 参照で受ける。** `Microsoft::WRL::ComPtr` は 8 バイトだが、コピーのたびに参照カウントを増やして減らす（`AddRef` / `Release`）。持たずに使うだけなら `const Microsoft::WRL::ComPtr<T>&` で受ける。
- **戻り値も同じ考え方にする。** 8 バイト以下のメンバは値で返す（`const float&` を返さない）。ローカル変数への参照は返さない（関数を抜けると消えるので、消えた場所を指す）。
- **宣言（.h）と定義（.cpp）の両方をそろえる。** 既定の引数（`= {}` など）は、値でも `const T&` でもそのまま使える。

### なぜ

- 値で受けると、呼ぶたびにコピーが作られる。`Matrix4x4` は 64 バイトあり、`Multiply` のように毎フレーム何度も呼ぶ関数ではそのまま負担になる。`std::string` や `std::vector` はコピーのたびにヒープを確保する。
- 反対に、8 バイト以下の型を const 参照にしても得をしない。型の大きさを考えずに const 参照を付けていると、分かって使っていないように読まれる。
- `const` の有無で「書き換えるかどうか」が宣言だけで分かる。呼ぶ側が中身を読まずに済む。

### 型の大きさの目安

| 型 | 大きさ | 渡し方 |
|---|---|---|
| `bool`・`int`・`float`・enum・ポインタ | 1〜8 バイト | 値 |
| `Vector2`・`ImVec2` | 8 バイト | 値 |
| `PhysicalBinding`（enum 1 バイト＋uint32_t） | 8 バイト | 値 |
| `D3D12_CPU_DESCRIPTOR_HANDLE`・`D3D12_GPU_DESCRIPTOR_HANDLE` | 8 バイト | 値 |
| `std::string_view` | 16 バイト | 値（標準の決まりで値渡し用の型） |
| `Microsoft::WRL::ComPtr<T>` | 8 バイト | `const` 参照（コピーで参照カウントが動く） |
| `Vector3` | 12 バイト | `const` 参照 |
| `Vector4`・`Quaternion` | 16 バイト | `const` 参照 |
| `Matrix4x4` | 64 バイト | `const` 参照 |
| `std::string`・`std::vector`・`std::function` | 24 バイト以上 | `const` 参照（持つなら値＋move） |

大きさが分からない自作の構造体は、メンバを足して確かめる（並びの詰め物も入る）。迷ったら `static_assert(sizeof(T) <= 8)` で確かめる。

### やり方

1. **大きい型の値渡しを探す**
   - 引数の並びの中で、`const` も `&` も `*` も付いていない型名を grep する（`Matrix4x4 \w+\s*[,)]` のように型ごとに探す）。
   - 引数が何行かに分かれている時は、前の行が `(` か `,` で終わる行も見る。
2. **小さい型の const 参照を探す**
   - `const (Vector2|ImVec2|float|bool|int)\s*&` を引数の位置で grep する。自作の構造体は、メンバが 1〜2 個の物の名前で探す。
   - 範囲 for（`for (const Vector2& p : list)`）と、配列の要素を指すローカルの `const Vector2& a = poly[k];` は引数ではないので対象外。
3. **読むだけか、持つか、書き換えるかを見分ける**
   - 中で `std::move(引数)` してメンバ・コンテナにしまっている → 値渡し（受け取って持つ）。
   - 中で引数そのものを書き換えて使う → 値渡し（写しを書き換える関数）。
   - 呼び出し元へ書き戻す → `const` の無い参照（またはポインタ）。
   - それ以外 → 大きさで決める（8 バイトを超えたら `const T&`、以下なら値）。
4. **値で受けているのにコピーで渡していないか見る**
   - 値で受けた `std::function` などを別の関数へ渡す時、最後に使う所なら `std::move` を付ける（例：`TransitionManager::StartTransition`）。
5. **書き換える**
   - 宣言と定義をそろえて直す。同じ名前の関数に「値」と「`const` の無い参照」の 2 つの版があると、呼び出しがあいまいになるので先に調べる。
   - 一度にたくさん直す時は Python で書き換え、改行（CRLF/LF）と BOM を元のまま残す（Git Bash の `sed -i` は改行を LF にしてしまう）。

### このプロジェクトでの例

- **const 参照にした（8 バイトを超える）**
  - `GameEngine/Math/MathUtility.h` の `Multiply`・`Inverse`（`Matrix4x4`）、`MakeScaleMatrix`・`MakeTranslateMatrix`（`Transform`）、`MakeRotateMatrix`・`MakeRotateXMatrix`・`MakeRotateYMatrix`・`MakeRotateZMatrix`（`Vector3`）。
  - `RetreatCommand` のコンストラクタ（`const Vector3&` に既定の値）。
- **値にした（8 バイト以下）**
  - `Vector2`・`ImVec2`・`PhysicalBinding` の引数すべて（`SpriteInstance` の setter、`Gizmo`・`SpriteGizmo`、`InputActionMap::Bind`、`JsonTuning::Writer` など）。
  - `Camera` の `SetFovY` など・`SpriteInstance` の `SetIsFlipX` など（`const float&` / `const bool&` だった）。
  - `JsonWriter` の `Options`、`BossAttackRanged` の `BossRangedParams`（float 1 つ）、`StagePlayScene` の `PlayerInvincibility`、`VoronoiFracture.cpp` の `Point2`、`EffectEditorWindow` の `PendingRemoval`。
  - 戻り値：`SpriteInstance::GetRotation`・`GetIsFlipX`・`GetIsFlipY`（`const float&` / `const bool&` を返していた）。
- **ComPtr を使うだけ（const 参照）**：`DirectXCore::CreateDescriptorHeap`、`SpriteManager::CreateTextureResource`・`UploadTextureData`。
- **受け取って持つ（値で受けて move）**：`HubCameraTrack::SetKeys`・`VerticalMenu::SetItems`（`std::vector`）、`IImGuiEditable::SetHooks`・`ImGuiManager::AddCallbackWindow`・`BaseTransition::Start`（`std::function`）、`AnimatedMeshCache::Insert`（`std::shared_ptr`）、`DirectXCore::TrackIntermediateResource`（`ComPtr`）、`JsonValue` のコンストラクタと `Push`。

### 対象外

- **`std::unique_ptr`**：コピーできないので、所有権を渡す時は値で受ける（`Scene::AdoptDynamicObject`・`ImGuiManager::AddWindow` など）。
- **写しを書き換えて使う関数**：`EffectManager::SaveDef`（名前を付け直して `defs_` へ move する）、`LoadoutTab.cpp` の `ReplaceAll`（受けた文字列を置き換えて返す）。
- **別スレッドに渡す引数**：`MoviePlayer::ThreadFunc` の `std::wstring`。参照にすると、呼んだ側の文字列が先に消えた時に壊れる。
- **テンプレートの関数オブジェクト**（`MathUtility.h` の `ComponentWise` の `Op`）と関数ポインタ（`EffectInstance.cpp` の `MeshNeedsRebuildFn`）。標準ライブラリと同じく値で受ける。
- **型を決めないテンプレートの引数**（`MathUtility.h` の `Add`・`Lerp` などの `const T&`）。Vector2 でも Vector4 でも使うので、大きい方に合わせて const 参照のままにする。
- **書き換えない `const` の無い参照のうち、残す物**
  - 仮想関数の引数（`IBossState::OnEnter` の `BossStateContext&` など）。派生クラスで書き換えるので、基底の署名に合わせる。
  - 中身がまだ無い関数（`SpringBone::Update`・`VerletSolver::Step`）。中を作る時に書き換える引数。
  - `Visit` / `VisitTuning` の `Visitor&`・`Self&`。読む時は書き込み先になる。

---

## 5. new/delete 禁止

### 決まり

- **自分のコードに `new` / `delete`（`new[]` / `delete[]` も）を書かない。** メモリの持ち主はスマートポインタかコンテナにして、解放は持ち主が消える時に自動で行う。
- **持ち主が 1 人なら `std::unique_ptr`、作る時は `std::make_unique`。** `std::unique_ptr<T>(new T)` や `reset(new T)` は書かない。
- **何個も持つなら `std::vector`（`std::vector<std::unique_ptr<T>>`）。** 配列を `new[]` しない。
- **`std::shared_ptr` は、持ち主が本当に何人もいる時だけ使う。** `unique_ptr` で足りる所を `shared_ptr` にしない。
- **借りる側は生ポインタ（`get()` で取り出した物）か参照で受け、絶対に解放しない。** 生ポインタは「借りているだけ」という意味にする。
- **所有権を渡す時は `std::move`。** `release()` で生ポインタにしてから別のスマートポインタへ入れ直さない（その間は持ち主がいない）。
- **COM（DirectX・DXC・DirectInput など）は `Microsoft::WRL::ComPtr` で持つ。** `->Release()` を手で呼ばない。
- **解放の順番に意味がある物は、`Finalize`・デストラクタで `reset()` / `Reset()` を並べて順番を書く。** メンバの並びの逆順に頼らない。

### なぜ

- 人は `delete` を忘れる。早く `return` する道・失敗した時の道が増えるほど、どこかで漏れる（実際に、`CompileShader` のエラーの blob は解放されていなかった）。
- 生ポインタのメンバは、コピーされると 2 回 `delete` される。`unique_ptr` ならコピーがコンパイルで止まる。
- 型を見れば持ち主が分かる。`unique_ptr` は持ち主、生ポインタは借りているだけ、`shared_ptr` は何人かで持つ。
- `shared_ptr` は参照カウントを足し引きする分だけ遅く、持ち主もあいまいになる。

### やり方

1. **探す**
   - `\bnew\b` と `\bdelete\b` を grep する（`= delete` は除く）。`externals/` と、提出用に書き出した写し（`tools/PortfolioPipeline/Generated/`）は見ない。
   - 手で呼んでいる `->Release()` も探す（自作クラスの `Release()` 関数は別物なので除く）。
2. **メンバの `new` → `unique_ptr`**
   - `T* x_ = nullptr;` を `std::unique_ptr<T> x_;` にし、`new T(...)` を `std::make_unique<T>(...)` にする。
   - Getter は `x_.get()` を返す。呼ぶ側は生ポインタのまま変えなくてよい。
   - `delete x_; x_ = nullptr;` は `x_.reset();` にする。`if (x_)` の確かめは要らない。
3. **前方宣言の型・pImpl**
   - 中身の見えない型を `unique_ptr` で持つクラスは、コンストラクタとデストラクタを .h で宣言だけして、.cpp に `= default` で定義する。
   - .h で `= default` にすると、そのクラスを作る・壊す .cpp のすべてで中身が要り、`can't delete an incomplete type` になる（コンストラクタも、例外で巻き戻す時に壊すので同じ）。
4. **持ち主を変える**
   - `unique_ptr` から `shared_ptr` へは `std::shared_ptr<T>(std::move(p))`。コンテナの要素なら `std::move(*it)`。
   - 引数で受け取って持つ時は、`std::unique_ptr<T>` を値で受けて `std::move` でメンバにしまう（第 4 章）。
5. **COM**
   - ローカル変数も `ComPtr<T> x;` にし、作る関数には `&x`（または `IID_PPV_ARGS(&x)`）を渡す。最後の `->Release()` は消す。
   - 呼び出し側へ返す時は `ComPtr<T>` で返し、受け取った側が `std::move` でしまう。`Attach` / `Detach` で生ポインタを渡し合わない。
   - 共有している COM を受け取った時は、`ComPtr` に入れれば参照が 1 つ増え、解放で 1 つ減る。「自分で作ったか」の旗で解放を分けなくてよい。
6. **解放の順番を残す**
   - DirectX の終了処理や、ほかの物を借りている物は、`Finalize` で `reset()` を並べて順番を書く。並べ替えない。

### このプロジェクトでの例

- **メンバを `unique_ptr` に**：`InputManager` の `keyboard_`・`mouse_`・`controller_`・`actionMap_`。`Finalize` で「アクション層（デバイスを借りる）→ コントローラー → マウス → キーボード → DirectInput」の順に `reset()` する。
- **pImpl**：`FontAtlas` の `fontInfo_`（stb_truetype の型を .h に出さない）。コンストラクタとデストラクタは `FontAtlas.cpp` で `= default`。
- **前方宣言の型**：`Framework` の `unique_ptr<AbstractSceneFactory>`（コンストラクタとデストラクタは `Framework.cpp`）。
- **`release()` をやめて `move`**：`Scene::DeferDelete` と `Remove…` 系（`deferredDeletes_` へ `std::shared_ptr<T>(std::move(*it))` で移す）。
- **COM を `ComPtr` に**：`MouseInput` の `directInput_`・`mouse_`（`ownsDirectInput_` の旗を廃止）、`DirectXCore::CompileShader` / `LoadShaderBlobUncached`（`ComPtr<IDxcBlob>` で返し、`LoadShaderBlob` のキャッシュが `std::move` で持つ）。
- **正当な `shared_ptr`**：`AnimatedMeshCache`（キャッシュと各モデルで同じメッシュを持つ）、`ScenePreloader`（別スレッドと受け渡す）、`SurfaceSnap`（別スレッドで作る三角形の格子）、`Scene::deferredDeletes_`（`shared_ptr<void>` で型を消して後回しに壊す）。

### 対象外

- **標準ライブラリの中**：`std::make_unique` / `std::make_shared` が中で `new` / `delete` するのはよい（自分のコードではない）。
- **自作のメモリアロケーターの中身**（作る時は、その中だけ `new` / `delete` を使ってよい）。
- **`get()` で生ポインタを取り出して貸すこと。** 借りた側は解放しない。
- **外部の API が解放のしかたを決めている物**：`CommandLineToArgvW` の `LocalFree`（`Framework.cpp`・`Game.cpp`・`StagePlayScene.cpp`）、Media Foundation の `CoTaskMemFree`（`CameraCapture.cpp`・`SoundManager.cpp`）。`MFEnumDeviceSources` が返す `IMFActivate*` の配列も、決まりどおり要素を 1 つずつ `Release` してから配列を `CoTaskMemFree` する（`CameraCapture.cpp`）。
- **`externals/` の外部ライブラリ**（DirectXTex・ImGui・DXC など）の中。
- **永続マッピング**：`ID3D12Resource` を `Map` したまま `Unmap` しないのは、D3D12 で認められたやり方なので直さない。
- **自作クラスの `Release()` という名前の関数**（`JustDodgeCameraPart::Release`・`SpriteManager::Release` など）。COM の `Release` ではない。

## 6. マジックナンバー撲滅

### 決まり

- **意味の分からない数値をコードに直書きしない。** 許すのは `0`・`1`・`-1`・`2`・`0.5`・`100`（百分率）だけで、それ以外は名前を付ける。許す数も、意味がある時（「未選択の -1」「軸の数の 3」など）は名前を付ける。
- **ゲームの手触りを決める値は JSON に出す**（第 2 章）。速さ・時間・色・UI の配置などは、名前付きの定数ではなく JSON の欄にする。
- **変わらない、意味のある値は `constexpr` の `kName` にする。** 置き場は使う範囲がいちばん狭い所にする（関数の中だけ → 関数の中、1 つの .cpp → 無名名前空間、クラス → `static constexpr`、いくつものファイル → 共通のヘッダ）。
- **いくつもの所で使う値は 1 か所にまとめる。** C++ は `GameEngine/Math/MathUtility.h`（`kPi`・`kAxisCount`・`kTriangleVertexCount`・`kMatrixSize` など）、シェーダーは `Resources/Shaders/Common/ShaderMath.hlsli`。同じ値をファイルごとに定義しない。
- **シェーダーではファイル（.hlsli ならインクルードガードの中）の頭に `static const` で置く。** 円周率・明るさの重み・ハッシュの係数・0 で割らないための小さな値（`kEpsilon` など）は `ShaderMath.hlsli` のものを使う。
- **ほかの値から決まる数は、その値から出す。** 配列の要素の数は `std::size`、行の番号は列挙子から、引き算で決まる量は定数どうしの式で書く。
- **C++ と同じ意味の番号は、C++ と同じ名前にする**（`Material.h` の `kDissolveRise` とシェーダーの `kDissolveRise` など）。
- 名前は `k` で始め、値の単位（[秒]・[m]・[px] など）と意味をコメントで添える（`// ` の日本語）。

### なぜ

- `0.85f` と書いてあるだけでは、それが何なのか読む人に分からない。名前があれば式が文章として読める。
- 同じ値の写しがあると、1 か所だけ直して値がずれる（実際に `kPi` が 4 か所、`kTriangleVertexCount` が 3 か所、Gizmo の軸の色が 2 か所に別々に書かれていた）。
- 調整したくなった時に、探す場所が名前の 1 か所で済む。

### やり方

1. **探す**
   - 直書きの数値を grep する。`1e-4f` のような指数表記、`0.001` のような `f` の付かない数、`u` の付く整数も忘れない。
   - `externals/` と、提出用に書き出した写し（`tools/PortfolioPipeline/Generated/`）は見ない。
2. **分ける**
   - 手触りの値 → JSON（第 2 章のやり方で、構造体に欄を足して Visit と JSON に同じ値を書く）。
   - 意味のある固定値 → いちばん狭い範囲に `constexpr` / `static const`。
   - いくつもの所で使う値 → 共通のヘッダへ移し、ファイルごとの定義を消す。
3. **置き換える**
   - 値を変えない。置き換えの前後で結果が同じになるようにする（`0.6f` を `1.0f - 2.0f * 0.2f` のような式にすると、浮動小数の丸めで値が変わることがある。別の定数にする）。
   - `const` のローカル変数で値が決まっている物（色・向きなど）は `constexpr` にし、名前を `k` 始まりにする。
4. **確かめる**
   - C++ は Visual Studio でビルドする（警告はエラー扱い。符号付きと符号なしの比較 C4018 に気を付けて型をそろえる）。
   - シェーダーは dxc で書き換えの前後を逆アセンブル（`-Fc`）して見比べる。名前を付けただけなら命令は変わらない（宣言の並びだけ変わることはある）。

### このプロジェクトでの例

- **共通の定数**：`MathUtility.h` の `kAxisCount`・`kTriangleVertexCount`・`kMatrixSize`（`CollisionManager`・`AssimpModelReader`・`SurfaceSnap`・`ShatterlinePart`・`CollisionGeometry`・`VoronoiFracture` などでファイルごとに持っていた写しを消した）。
- **シェーダーの共通ファイル**：`ShaderMath.hlsli`（`kPi`・`kTwoPi`・`kLuminanceWeights`・`kSchlickPower`・ハッシュの係数・`kEpsilon` など・`SmoothCurve01`）。`PBRCommon.hlsli` の `PI`、`Shadow.hlsli` の `TWO_PI`、`Monochrome.PS` の `kLuminanceWeight` などを消した。
- **JSON へ出した値**：`ResultScene` の `ResultLayout`（`sellButtonW`・`earnedValueScale`・`soldPopupScale`・`slotCountScale`・`hintScale`、`Resources/Json/Tuning/Result.json`）。
- **ほかの値から出す**：`LaunchControlBoard` の行の番号（`LaunchChecklist::Item` から）、`StageStartPart` のコンボの項目の数（`std::size(kDebugStartNames)`）、`Reticle` の外側パーツの数（クラスの `static constexpr` にして `std::array` の大きさにも使う）。
- **確認用の番号に名前**：`CloudRaymarch.hlsli`・`WaterSurface.PS` の `kDebugView…`、`Dissolve.hlsli` の `kDissolve…`。
- **写しを関数の呼び出しに**：smoothstep の写しを `Easing::SmoothStep01`（C++）・`SmoothCurve01`（シェーダー）に。

### 対象外

- **ImGui のスライダーの最小・最大・刻み**（調整 UI の範囲で、値そのものではない）。
- **メンバ・構造体の初期値**（名前の付いた欄に入っていて、JSON の既定値を兼ねる）。
- **添字**（行列の成分 `m[3][2]` など）と **表の行**（カーネルの重み、全画面の三角形の頂点など、並びで意味が分かる物）。
- **関数の既定の引数**、**printf の書式**の桁。
- **ビット演算・UTF-8 などの決まった値**（`>> 2`・`& 3`・`0x80`、PCG のシフト量など）。
- **`DemoScene`**（消さない・触らない約束のシーン）。
- **`externals/` の外部ライブラリ**の中。

---

## 7. エンジンnamespace

### 決まり

- **エンジンのコードは全部 `namespace ArcanaEngine` の中に書く。** `ArcanaEngine.vcxproj` に入っている自作のコード（`GameEngine/`・`Debug/`・`ImGUIManager/`）が対象。新しいファイルも囲む。
- **段は増やさない。** `ArcanaEngine::Graphics` のような入れ子は作らない。機能ごとのまとまり（`Easing`・`JsonTuning`・`CollisionGeometry` など）は、`ArcanaEngine::Easing` のように `ArcanaEngine` の中に置く。
- **.h はクラスの定義を、.cpp はメンバ関数の定義を囲む。** `#include` は namespace の前（外）に置く。namespace の分の字下げは付けず、閉じる所に `} // namespace ArcanaEngine` と書く。
- **外部の物は namespace の外に置く。** 外部ライブラリの型の前方宣言（`struct ID3D12Device;`・`struct aiScene;`・`struct HWND__;`）と、外部の関数の宣言（`ImGui_ImplWin32_WndProcHandler`・quirc の `extern "C"`）。中に書くと、`ArcanaEngine::ID3D12Device` という別の型の宣言になる。
- **ヘッダーに `using namespace` を書かない。** ゲーム側のヘッダーでは `ArcanaEngine::Vector3` のように省略せずに書く。エンジンの型の前方宣言は `namespace ArcanaEngine { class DirectXCore; }` の形にする。
- **ゲーム側の .cpp は、`#include` の後に `using namespace ArcanaEngine;` を 1 行だけ書く。** ほかの所（関数の中・ヘッダー）には書かない。
- **マクロの中の名前は `::ArcanaEngine::` から書く。** マクロは使う側のファイルで展開されるので、ヘッダーの中でも、ゲーム側の namespace の中でも通るようにする（`ARC_PROFILE_SCOPE`・`LOAD_PHASE`）。
- **エンジンの中で「メンバではなく namespace の関数」と言いたい時は `ArcanaEngine::名前` と書く。** `::名前` はグローバルを指すので、もう見つからない。
- **ゲーム側に、エンジンと同じ名前の物をグローバルに作らない。** `using namespace ArcanaEngine;` のある .cpp で、どちらか分からなくなる（あいまい）。同じ名前にしたい時は、クラスの中に入れる。
- HLSL と同じ並びの構造体（定数バッファ）も `ArcanaEngine` の中に置く。namespace はメモリの並びを変えないので、HLSL 側は何も変えない。

### なぜ

- エンジンには `Vector3`・`Camera`・`Scene`・`Log` のような、どこにでもありそうな名前が多い。ゲームや外部ライブラリに同じ名前が出てくると、ぶつかってビルドが通らない。`ArcanaEngine::Camera` にしておけば、ゲーム側の `Camera` と並べて使える。
- 型を見ただけで、エンジンの物かゲームの物かが分かる。エンジンを別のリポジトリ（チーム制作）で使う時の境目にもなる。
- ヘッダーに `using namespace` を書くと、そのヘッダーを include したファイル全部で名前が省略される（名前空間の汚染）。include しただけで、ぶつかる名前が使えなくなる。

### やり方

1. **エンジンに新しいファイルを足す**
   ```cpp
   #pragma once
   #include <vector>
   #include "Vector3.h"

   struct ID3D12Resource; // 外部の型は外

   namespace ArcanaEngine {

   class DirectXCore; // エンジンの型は中

   class Foo {
   public:
       void Bar(const Vector3& v);
   };

   } // namespace ArcanaEngine
   ```
   - .cpp も同じ形で、include の後から最後までを囲む。無名名前空間は `ArcanaEngine` の中に置いてよい。
   - `#ifdef USE_IMGUI` で囲んだ include は、namespace より前に置く（後ろにあると、その include の中身まで `ArcanaEngine` に入る）。
2. **ゲーム側のヘッダー**
   - エンジンの名前には全部 `ArcanaEngine::` を付ける（型・`kPi` のような定数・`Easing::` のような namespace・引数が float だけの関数）。
   - 前方宣言はまとめて 1 つの `namespace ArcanaEngine { ... } // namespace ArcanaEngine` に入れる。ゲーム側の前方宣言はその外に残す。
   - 引数の中で `class InputActionMap* actions` のように `class` / `struct` を付けて宣言を兼ねる書き方はしない。`class ArcanaEngine::InputActionMap*` は先に宣言が無いと通らない（C2039）。`class` を外して `ArcanaEngine::InputActionMap*` と書き、前方宣言を頭のまとまりに足す。
   - エンジンの中でも同じ。namespace の中で `struct ID3D12GraphicsCommandList*` と書くと、`ArcanaEngine::ID3D12GraphicsCommandList` という別の型を宣言してしまう。外部の型は namespace の外で前方宣言してから使う（`Scene.h`）。
3. **ゲーム側の .cpp**
   - `#include` の後に `using namespace ArcanaEngine;` を書けば、中は今までどおり `Vector3` と書ける。
   - エンジンのヘッダーを 1 つも（間接的にも）include していない .cpp には書かない。`ArcanaEngine` がまだ無いので C2871 になる（`Game/Score/` の `GameSession.cpp`・`ScoreManager.cpp` など）。
4. **一度にたくさん直す時**
   - Python で書き換え、改行（CRLF/LF）と BOM を元のまま残す。コメント・文字列（`R"(...)"` の生文字列も）・`#` の行は書き換えない。
   - enum の列挙子に同じ名前がある（`EntityTag::Skybox`・`JdPresentation::Camera`）ので、enum の `{ }` の中は書き換えない。
5. **確かめる**
   - 書き換えをもう一度流して、新しく付ける所が出ないこと（前方宣言のまとまりの中を除く）。
   - `::名前`（グローバルの修飾）でエンジンの名前を呼んでいる所が無いこと。
   - Visual Studio でビルドする（エンジンだけ先に通しても、ゲーム側が直っていなければ通らないので、両方をまとめて直してからビルドする）。

### このプロジェクトでの例

- **外に出した前方宣言**：`GpuProfiler.h`（`ID3D12Device` など）、`MemoryProbe.h`（`IDXGIAdapter3`）、`AssimpModelReader.h`（`aiNode`・`aiMesh`・`aiScene`）、`MeshAssetReader.h`（`ID3D12Resource`）、`ImGuiManager.h`（`HWND__` と `typedef HWND__* HWND`）。
- **外に残した宣言**：`WindowsApplication.cpp` の `ImGui_ImplWin32_WndProcHandler`、`QRCodeReader.cpp` の `extern "C"`（quirc）。
- **include の並びを直した**：`EffectManager.cpp` は無名名前空間の後に `#ifdef USE_IMGUI` の include があったので、include の並びの最後へ上げた。`ImGuiInputString.h` は全体が `#ifdef USE_IMGUI` の中なので、その中で囲んだ。
- **マクロ**：`ArcProfileMacros.h` の `ARC_PROFILE_*`、`LoadProfiler.h` の `LOAD_PHASE`。
- **`::` から直した**：`AnimatedObject3DInstance.cpp` の `ArcanaEngine::SetDissolveSphere` など（同じ名前のメンバ関数と分けるため、`::SetDissolveSphere` と書いていた）。
- **ゲーム側**：`Game.h` の `class Game : public ArcanaEngine::Framework`、`CollisionManager.h` の `namespace ArcanaEngine { namespace CollisionGeometry { struct WorldData; } }`、`ControlGuide.h` の `enum class InputDeviceKind : uint8_t;`（列挙型の前方宣言も `ArcanaEngine` の中）。
- **同じ名前をクラスの中に置いている例**：`FeatherRenderer::CameraForGPU`、`CraftingCatalog` の `Material`。ゲーム側の `SphereCollider`（`Game/Components/SphereCollider.h` の `using SphereCollider = ArcanaEngine::Collider;`）は、エンジンの `ArcanaEngine::SphereCollider`（`VerletSolver.h`）とは別物。

### 対象外

- **ゲーム側のコード**（`Game/`・`main.cpp`）。ゲームを namespace で囲むのは、この章の範囲ではない。`WinMain` はグローバルのまま。
- **`externals/` の外部ライブラリ**（DirectXTex・ImGui・quirc・stb など）。`GameEngine/External/stb_truetype_impl.cpp` も中身は stb の実装なので囲まない。
- **HLSL**（`Resources/Shaders/`）。
- **マクロだけのヘッダー**（`ArcProfileMacros.h`。中の名前だけ `::ArcanaEngine::` から書く）。
- **ImGui の `ImGui::` 名前空間**と、Windows・DirectX の型。

---

## 8. 命名規則

### 決まり

学校の資料「教材テキスト用C++命名規則」に合わせる。

| 種類 | 書き方 | 例 |
|---|---|---|
| ファイル名・フォルダ名 | CamelCase（.h と .cpp は同じ名前） | `LikeThis.h` / `LikeThis.cpp` |
| クラス・構造体・enum | CamelCase（enum は `enum class` を使う） | `class LikeThis` |
| 関数 | CamelCase | `void LikeThis();` |
| クラスのメンバ変数 | lowerCamel + `_` | `int32_t likeThis_;` |
| 構造体のメンバ変数・引数・ローカル変数 | lowerCamel（`_` は付けない） | `int32_t likeThis;` |
| static 変数（関数の中・クラスの static メンバ） | `s` + CamelCase | `static int32_t sLikeThis;` |
| グローバル変数（無名名前空間の変数も） | `g` + CamelCase（なるべく使わない） | `int32_t gLikeThis;` |
| 定数・列挙子 | `k` + CamelCase | `constexpr int32_t kLikeThis = 10;`・`enum class Sample { kLikeThis };` |
| namespace | CamelCase（このプロジェクトの例外。下を見る） | `namespace ArcanaEngine {}` |

- **「クラス」か「構造体」かは `class` / `struct` のキーワードで決める。** `class` で書いた物のメンバは、public でも `_` を付ける（`PostEffect` の `bloom_`、`CameraRotKey` の `t_`）。`struct` のメンバには付けない。
- **定数とは、値が変わらない物。** `constexpr` と、`static const` の物は `k` にする。`const char* kName`（指す先が const の文字列の表）も定数として `k` にする。
  - 実行中に計算した値を入れて変えないだけの `const` のローカル変数（`const float t = ...;`）は、ふつうのローカル変数として lowerCamel にする。
  - 変えられる static は、定数のように使っていても `s` にする（`static InputActionMap sNoInput;`）。
- **略語は大文字のかたまりのまま 1 語として扱う。** `GPUParticleManager`・`SRVManager`・`DDSHeader`・`QRCodeReader`・`HP`、`kFourCCDXT1`、`sGPUParticleManager`、`outGPUMaterial`。`Gpu` のように頭だけ大文字にはしない。
- **名前に `_` を入れない**（クラスのメンバの末尾の `_` だけ）。snake_case（`tex_left`）・`m_`・`s_`・`g_`・先頭の `_`（`_padding`）・定数の途中の `_`（`kFourCC_DXT1`）は使わない。
- **1 文字の大文字や数式の記号をローカル変数にしない。** `T`・`N`・`B`・`R` は、`tangentDir`・`normalDir`・`binormalDir`・`rotAB` のように意味の分かる lowerCamel にする。ラムダを入れる変数も lowerCamel（`at`・`finishModel`）。
- **マクロは資料に無いので、UPPER_SNAKE_CASE にする**（`ARC_PROFILE_SCOPE`・`LOAD_PHASE`・`DIRECTINPUT_VERSION`）。ほかの名前とぶつからないようにするため。
- **namespace は資料と違い、PascalCase のままにする（このプロジェクトの例外）。** `ArcanaEngine`・`Easing`・`JsonTuning`・`CollisionGeometry` など。Windows・DirectX（`Microsoft::WRL`・`DirectX`）・Unreal Engine の書き方に合わせた。提出して直すように言われたら、資料どおり camelCase（`arcanaEngine`）に直す（第7章も一緒に直す）。
- **名前を変えても、文字列は変えない。** JSON のキー・`EnumNameTable` の名前の表・ImGui のラベル・エフェクト名・プレハブ名は、コードの識別子とは別の物としてそのまま残す（変えるとデータが読めなくなる）。

### なぜ

- 名前の形を見ただけで、それが何か（型・関数・メンバ・ローカル・static・定数）が分かる。`kIdle` なら列挙子か定数、`sInstance` なら関数を抜けても残る static、`bloom_` ならクラスの持ち物。
- 書き方が人によって違うと、読む人が名前ごとに「これは何か」を調べ直す手間がかかる。実際に、列挙子は 747 個のうち 227 個だけに `k` が付いていて、同じファイルの中でも `kIdle` と `Idle` が混ざっていた。
- `_` の付け方がそろっていれば、メンバへの代入とローカル変数への代入を取り違えない。

### やり方

1. **探す**
   - 列挙子：`enum` の `{ }` の中で `k` で始まらない物。
   - static・グローバル：関数の中の `static`（`static const` を除く）、クラスの `static` メンバ、無名名前空間・ファイルの頭の変数。
   - メンバ：`class` の中で `_` で終わらない変数、`struct` の中で `_` の付いた変数・大文字で始まる変数（`WVP`）。
   - snake_case：`[a-z]+_[a-z]` の形の識別子（`static_cast`・`push_back` のような標準ライブラリと、`sprintf_s` のような C の関数は除く）。
   - `externals/` と、提出用に書き出した写し（`tools/PortfolioPipeline/Generated/`）は見ない。
2. **置き換える範囲を決める（別の名前を巻き込まない）**
   - スコープ付き enum の列挙子：`Enum::Idle` のように enum の名前が付いた所だけ置き換える。`Left`・`Player`・`Object3D` のように、クラス名やほかの変数と同じ名前があるため。`using B = MouseInput::Button;` のような別名の所も忘れない。
   - スコープの無い enum（`Frustum::PlaneIndex`・名前空間の中の名前の無い enum）は、クラスの中で修飾なしで使われているので、ファイルを見て手で直す。
   - 関数の中の static・ローカル変数：宣言のある `{ }` の中だけで置き換える（`instance`・`sel`・`T` は、ほかの関数にも同じ名前がある）。
   - メンバ：宣言のあるクラスのファイルと、`.` / `->` で使っているファイルだけで置き換える。`t`・`rotate` のようにどこにでもある名前は、使っている所の型を確かめる。
3. **新しい名前がぶつからないか確かめる**
   - 同じ範囲に、新しい名前と同じ物が無いこと（`T` → `t` にすると、すでにある `t` とぶつかった。`launchTime` にした）。
   - Windows のマクロ（`min`・`max`・`small`・`near`・`far`）と同じ名前にしない。`kNear` のように `k` が付けばぶつからない。
4. **書き換える**
   - Python で、単語の境目（`\b`）で置き換える。文字列の中は触らない（コメントの中の名前は合わせて直してよい）。
   - 改行（CRLF/LF）と BOM を元のまま残す（Git Bash の `sed -i` は使わない）。
5. **確かめる**
   - 探す時のスクリプトをもう一度流し、外れが 0 になったこと。
   - Visual Studio でビルドする。

### このプロジェクトでの例

- **列挙子**：すべての enum（154 個・747 個）に `k`。`Phase::kIdle`・`EntityTag::kNone`・`TimeGroup::kWorld`・`Frustum::kNear`・`EffectMeshType::kBox`。ついでに、つづり違いの `kBlendModeMultily` を `kBlendModeMultiply` に直した（`Object3DManager`・`SpriteManager`）。
- **static**：シングルトンの `GetInstance` の `sInstance`（34 か所）、`Game::sPostEffect`・`sGPUParticleManager`、`CollisionSystem`・`ImGuiManager` の `sHostHooks`、`IImGuiEditable::sOnConstructed`・`sOnDestroyed`、`TextureManager::sSRVIndexTop`、ImGui の入力バッファ（`sNameBuf` など）。
- **グローバル**：`gStore`（`Gameplay.cpp`）・`gColliders`（`CollisionSystem.cpp`）・`gDumpDir`・`gProvider`・`gGrids`、ファイル単位の UI の配置（`ResultScene.cpp` の `gResultLayout`、`LoadoutScreen.cpp` の `gLoadoutLayout`、`CockpitConsole.cpp` の `gConsoleLayout`、`LaunchControlBoard.cpp` の `gLaunchBoardLayout`）。
- **定数**：`PhysicalBinding.h` の `GamepadCode::kLT`・`MouseCode::kLeft`、`DDSHeader.h` の `kFourCCDXT1`・`kDDPFFourCC`・`kDDSCaps2Cubemap`、関数の中の `static const` の `kDefaults`（`Prefab.h`）・`kRules`（`EnemyCommandFactory.cpp`）・`kPath`（`PathManager.cpp`）。
- **構造体のメンバ**：GPU に送る構造体の `wvp`・`world`・`worldInverseTranspose`（`TransformationMatrix.h` など。HLSL 側はレジスタで結び付くので名前は合わせなくてよい）、`padding`、`AssetLocator` の `PackEntry` の `nameHash`・`payloadOffset`、`AnimatedMeshCache.cpp` の `SkelJoint` の `parentIndex`・`bindRotation`。
- **クラスのメンバ**：`PostEffect` のフィルタ（`bloom_`・`monochrome_` など 19 個）、`CameraRotKey` の `t_`・`rotate_`・`easeToNext_`、`TitleDemoMovie` の `idleSeconds_` など、`SpriteInstance::transform_`、`LoadoutAttachments::PreviewHost` の `anchor_`・`aim_`・`gameSession_`。
- **ローカル・引数**：`SpriteInstance.cpp` の `texLeft` など、`SRVManager` の `mipLevels`・`rootParameterIndex`・`cpuHandle`、`Material.h` の `outGPUMaterial`・`outData`、`RailCameraController.cpp` の `keyA`・`keyB`、`CollisionGeometry.cpp` の `rotAB`・`absRotAB`。
- **型名**：`VertexData_Skybox` → `SkyboxVertexData`（ファイル名と同じに）。

### 対象外

- **`DemoScene`**（消さない・触らない約束のシーン）の中だけの名前。enum の名前を変えた時のように、ビルドを通すのに要る所だけ直す。
- **外部の API・ライブラリの名前**：Windows・DirectX の構造体のメンバ（`desc.MipLevels`）、標準ライブラリ、`externals/` の中、C の関数（`sprintf_s`・`quirc_decode`）。
- **`main.cpp` の `WinMain`**（Windows が決めた名前）と、HLSL（`Resources/Shaders/`）。
- **マクロ**（上のとおり UPPER_SNAKE_CASE）と、`[[maybe_unused]]` のような属性。
- **文字列**：JSON のキー・名前の表・ImGui のラベル（`"t"`・`"rotate"`・`"idleSeconds"` などは、メンバの名前を変えてもそのまま）。
- **資料の後半「軽めのコーディングガイドライン」**（class に public なメンバ変数を作らない・構造体にメンバ関数を作らない・`int` ではなく `int32_t`）。命名ではないので、この章では扱わない。

---

## 9. 警告ゼロ

### 決まり

学校の資料「警告ゼロ」（警告レベル 3 以上・警告をエラーとして扱う・リビルドで 0 warning）に合わせ、このプロジェクトはもう一段きびしくする。

- **警告レベルは /W4。** Debug・Development・Release の全構成で、「警告をエラーとして扱う」（`TreatWarningAsError`）とリンカ警告のエラー化（`TreatLinkerWarningAsErrors`、lib は `TreatLibWarningAsErrors`）を有効にする。
- **設定は各 vcxproj の構成ごとの `ItemDefinitionGroup` に書く。** `CG2_0_1.vcxproj`・`ArcanaEngine.vcxproj`・`gdeflate_compress.vcxproj`。`Common.props` には書かない（プロジェクトの設定画面と vcxproj を開いた人から見えるように）。
- **警告は抑えずにコードで直す。** 自作コードに `#pragma warning(disable)` や `DisableSpecificWarnings` は使わない。抑えてよいのは下の「抑えてよい場合」だけ。
- **確かめるのは必ず「ソリューションのリビルド」で、Debug と Release の両方。** 差分ビルドは一度通ったファイルをコンパイルしないので、警告が残っていても出てこない。Release でしか出ない警告（`assert` が消えて使われなくなる変数、`#ifdef _DEBUG` の中でしか使わない引数）もある。

### なぜ

- 警告は「たぶんバグ」の知らせ。符号の違う比較・名前の隠蔽・届かないコードは、そのまま不具合のもとになる。
- 警告が 1 件でも残っていると、新しく増えた警告が埋もれて気付けない。0 件を保てば、出た瞬間に分かる。
- エラーとして扱えば、警告を残したままではビルドが通らないので、0 件が自然に保たれる。

### やり方

1. 警告を集める：Visual Studio でソリューションをリビルドし、出力ウィンドウを「名前を付けて出力を保存」する（中間フォルダの `.log` は書き換わらないことがある）。`warning C` / `warning LNK` / `warning MSB` を数える。
2. 種類ごとに直す。

| 警告 | 内容 | 直し方 |
|---|---|---|
| C4100 | 使っていない引数 | 仮想関数の既定の実装・`override`・インターフェースに合わせた引数は `[[maybe_unused]]` を付ける。それ以外は引数を消して呼び出し側も直す |
| C4100（Release だけ） | `#ifdef _DEBUG` の中でしか使わない引数 | `[[maybe_unused]]` を付ける |
| C4189 | 値を入れたのに使っていないローカル変数 | 変数を消す（読んでいる関数に副作用が無いことを確かめる） |
| C4189（Release だけ） | `assert(SUCCEEDED(hr))` でしか見ない `hr` | `[[maybe_unused]] HRESULT hr = ...;` にする |
| C4245・C4244 など | 型・符号の違う変換 | `static_cast` で明示する（C 形式の `(DWORD)` は使わない） |
| C5054 | 種類の違う enum どうしの比較 | 両方を `static_cast<int>` にそろえる |
| C4456・C4457・C4458 | 外側と同じ名前の変数（名前の隠蔽） | 内側を意味の分かる名前に変える |
| C4702 | 届かないコード | 消す |

3. Debug と Release をもう一度リビルドし、0 warning・0 error を確かめる。GitHub Actions（`DebugBuild`・`DevelopmentBuild`・`ReleaseBuild`）でも 0 warning で通ることを確かめる。

### 抑えてよい場合

自分で直せないコードから出る警告だけ。抑える時は、なぜ抑えるかをコメントに書く。

- **外部のソースをプロジェクトの中でコンパイルする物**（ImGui・quirc・`stb_truetype_impl.cpp`）：ファイルごとに `WarningLevel` を Level3 のままにする。それでも出る警告は、そのファイルだけ `DisableSpecificWarnings` で消す（quirc の `identify.c` の 4018）。外部のソースは書き換えない（更新した時に差分が出ないように）。
- **外部のプロジェクト**（DirectXTex）：元の設定（`/Wall`）のまま、Windows SDK のヘッダーが出す 4865 だけを無効にする。
- **lib しか無く直せないリンカ警告**：`/ignore:` で抑える（assimp の lib に PDB が無いために出る LNK4099。全構成）。
- 自作コードから外部のヘッダーを読み込んで、そのヘッダーの中で警告が出る時だけ、`#pragma warning(push)` / `disable` / `pop` で `#include` を囲んでよい（今は該当なし）。

### このプロジェクトでの例

- **設定**：`CG2_0_1.vcxproj` と `ArcanaEngine.vcxproj` の構成ごとの `ClCompile` に `WarningLevel` Level4・`TreatWarningAsError` true。`CG2_0_1.vcxproj` の全構成の `Link` に `/ignore:4099`。
- **`[[maybe_unused]]`**：`Scene.h` の `DrawAfterPostEffect`・`InstantiatePrefab` など、`IEnemyCommand.h` の `OnEnter`・`OnExit`、FilterEffect の `copyRootSignature`、`ImGuiManager::Initialize` の引数、PSO を作る所の `HRESULT hr`（57 か所）。
- **引数を消した**：`SpriteManager::CreateGraphicsPipelineState`・`AnimatedObject3DInstance::DrawSkeletonDebug`・`StageStartPart::Update`。
- **型の明示**：`CameraCapture.cpp`・`SoundManager.cpp` の `static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM)`、`BlendModeDesc` と比べる `static_assert`（`Object3DManager` など 5 本）。
- **改名**：`TextureManager.cpp` の `errorLog`、`ViewportWindow.cpp` の `modelPayload`・`spritePayload` など。
- **消した**：`ConvertStringClass.cpp` の届かない `return`、`GameScene.cpp` の `selfPos`。
- **GitHub Actions**：ランナーは VS 2026（v145）の入った `windows-2025`。

### 対象外

- **IntelliSense だけが出す警告**（資料のとおり。ビルドで出なければよい）。
- **ビルド中のスクリプトの表示**：cook の `[WARN]`・`[ERROR]`（対応していない拡張子・メッシュの無い glTF）はコンパイラ・リンカの警告ではない。
- **HLSL のシェーダー**（`Resources/Shaders/`）。シェーダーのコンパイル警告は別に扱う。
- **提出用に書き出した写し**（`tools/PortfolioPipeline/Generated/`）。
