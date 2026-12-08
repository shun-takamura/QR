# コーディング規約（詳細）

`Project/CLAUDE.md` の「コーディング規約」を補う、テーマごとの詳しい決まり。コードを書く・直す前に、関係する章を読む。

## 章の足し方

- 1 テーマ = 1 章（`## N. 題名`）。番号は続きから振り、下の目次に 1 行足す。
- 各章は「決まり」→「やり方」→「このプロジェクトでの例」→「対象外」の順に書く。
- 例はファイル名と表の名前で示す（行番号は変わるので書かない）。

## 目次

1. [データ駆動](#1-データ駆動)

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
   - 置き場は `Resources/Json/Tuning/`。
   - JSON の読み込みは自作の `JsonParser` だけを使う（外部ライブラリは使わない）。
   - 読むのは起動時かオブジェクトを作る時の 1 回だけで、毎フレームは読まない。
   - キーが無い時はコード側の既定値を使い、エラーにはしない。
   - `_comment` に各キーの意味と単位を書く。
   - パスは組み立てず、フルパスの文字列で書く。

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
