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
