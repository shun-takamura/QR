# コーディング規約（詳細）

`Project/CLAUDE.md` の「コーディング規約」を補う、テーマごとの詳しい決まり。コードを書く・直す前に、関係する章を読む。

## 章の足し方

- 1 テーマ = 1 章（`## N. 題名`）。番号は続きから振り、下の目次に 1 行足す。
- 各章は「決まり」→「やり方」→「このプロジェクトでの例」→「対象外」の順に書く。
- 例はファイル名と表の名前で示す（行番号は変わるので書かない）。

## 目次

1. [データ駆動](#1-データ駆動)
2. [調整データの外部ファイル化](#2-調整データの外部ファイル化)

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
