# 31. 道中にアクションを持ち込む

2026-12-15 作成。[29 番](29_ImprovementRoadmap.md)の優先順位 2。**設計の案。実装はまだ。**

先生の指摘：「一番の売りはアクション」と答えたが、道中ではアクションをあまり使えていない。

ゴール：道中のシューティングでも、近接で雑魚を斬って吹っ飛ばし、ほかの敵に当ててまとめて倒す。爆弾を打ち返して群れを倒す。方向は「雑魚をなぎ倒して進む（無双寄り）」。

この設計書は **作業 0「打ち返せる弾の土台」**（§2）も持つ。作業 0 は 30 番（ボスの爆弾）も使うので、最初に終わらせる。
並行作業の取り決めは [29 番 §7](29_ImprovementRoadmap.md#7-並行作業の段取りと共通の取り決め)。

## 1. 今のコード（2026-12-15 に読んだ事実）

| 物 | 場所 | 中身 |
|---|---|---|
| 打ち返せる球 | `Scene/EnemyBall/EnemyBallPart` ＋ `Tuning/EnemyBall.json` | CreateBall が投げる球。ゆっくり自機へ曲がる。近接の判定に重なると、速さ 70m/秒で**投げた敵へ自動で曲がって**飛び、当たった敵に 400 ダメージ。持ち主は `StagePlayScene::enemyBall_` |
| CreateBall | `Enemy/Commands/ThrowBallCommand.h` | 画面内なら間隔ごとに球を投げる。Wave の enemyType "CreateBall"。**`stage1.json` にはまだ置いていない**（27 番 §6） |
| 近接 | `Scene/Melee/MeleeComboPart` | B・Y の 4 段、Y+B の溜め、RT+Y+B の大技。`MeleeLaunch` で飛ぶ刃・ビームを出せる |
| 倒した敵 | `GameScene::SweepDeadEntities` | HP が尽きた敵は、死亡エフェクトを出して消える。**吹っ飛ばない** |
| Wave の敵の種類 | `RailStagePart.cpp` の `kEnemyTypes` | Drone / Carrier / Rusher / Turret / CreateBall（ほかに Hover・Obstacle） |

**問題の整理**
- 打ち返しの仕組みはあるのに、道中に置かれていない。
- 近接で倒しても敵がその場で消えるので、「倒した敵を利用する」余地がない。
- 打ち返しは自動で投げた敵へ飛ぶので、狙う要素がない。

## 2. 作業 0：打ち返せる弾の土台（`EnemyBallPart` の拡張）

30 番（ボスの爆弾）と、この設計書（道中の爆弾）の両方が使う。**今の CreateBall の動きは変えない**（既定の値で今と同じになる）。

### 2.1 足すもの

```cpp
// 打ち返せる弾の種類
enum class BallKind { kBall, kBomb };
// 打ち返した後の向きの決め方
enum class ReflectAim { kOwner, kPlayerFacing };

// 弾を撃つときの指定（今の Throw は、これを既定値で呼ぶ形にする）
struct BallLaunchDesc {
	ArcanaEngine::IImGuiEditable* owner = nullptr; // 撃った敵（kOwner のとき打ち返した弾が向かう先）
	ArcanaEngine::Vector3 pos;                     // 出す位置
	ArcanaEngine::Vector3 velocity;                // 初速
	BallKind kind = BallKind::kBall;
	float fuseSec = -1.0f;                         // 爆発までの時間 [秒]（-1 で爆発しない）
	ReflectAim reflectAim = ReflectAim::kOwner;
	float aimAssistDeg = 25.0f;                    // kPlayerFacing のとき、この角度以内の敵へ少し寄せる
	std::string prefab;                            // 見た目（空なら調整値の既定）
};

BallId Launch(const BallLaunchDesc& desc);
```

- **爆弾**：`fuseSec` が尽きたら爆発（範囲ダメージ・エフェクト）。打ち返した後も時間は進む。爆発の範囲にいる敵・ほかの爆弾にも効く（誘爆）。
- **打ち返しの向き**：`kOwner` は今の動き（投げた敵へ曲がる）。`kPlayerFacing` は自機の向き（攻撃の向き）へ飛び、`aimAssistDeg` 以内の敵へ少しだけ寄せる。
- **打ち返したときの知らせ**：誰に当たったか（ボス・雑魚・爆弾・無し）を受け取れるようにする（30 番がボスのダウンに使う）。形は `std::function` のコールバックか、`ConsumeReflectHits()` で一覧を取るか、実装のチャットで決める。

### 2.2 ボス戦から呼べるようにする

- `GameScene` に `virtual EnemyBallPart* GetEnemyBallPart() { return nullptr; }` を足し、`StagePlayScene` が `enemyBall_` を返す（`GetBossGravityOrb` と同じ形）。
- ボスの行動は `ctx.scene->GetEnemyBallPart()->Launch(...)` で撃つ。
- 今の球はカメラ（レールの前進）と一緒に動く（`followCamera_`）。ボス戦ではカメラが前進しないので、ボス戦では切る（`BallLaunchDesc` に持たせるか、ボス戦のときは切るか、実装のチャットで決める）。

### 2.3 作業 0 の確認

- CreateBall を置いて、今までと同じ動き（自動で投げた敵へ飛ぶ）をするか。
- テスト用に爆弾を撃たせて、爆発・打ち返し・誘爆・向きの寄せが動くか。

### 2.4 作業 0 で決めた形（2026-12-15 実装・実機確認 OK。寄せの角度はあとで調整）

**撃つ**
- `EnemyBallPart::Launch(const BallLaunchDesc&)` は撃った弾の `BallId` を返す（撃てなければ `kInvalidBall`）。§2.1 の項目に次を足した。
  - `scale`（見た目と当たりの大きさ）
  - `homingTurnRate`（打ち返す前に自機へ曲がる速さ。`kUseTuning`＝-1 なら調整値 `turnRate`）
  - `followCamera`（下記）
- `fuseSec` は `kNoFuse`（-1）で爆発しない。`prefab` が空なら、`kBall` は `ballPrefab`、`kBomb` は `bombPrefab`。
- `Throw` は抱えた球の位置・大きさ・初速を決めて `Launch` を呼ぶだけ。抱え直し（`ballOut`）は `Throw` で出した弾だけが行う。
- 打ち返す前の速さは、撃った時の初速の長さで決まる。ImGui で `speed` を変えると、変えた後に投げた球から効く（前は飛んでいる球にもすぐ効いた。違いはこれだけ）。

**爆弾**
- `fuseSec` が尽きる・寿命が尽きると爆発する。打ち返す前も後も時間は進む。
  - 打ち返した爆弾は、敵・ボスか打ち返す前の爆弾に触れた所でも爆発する。
  - 打ち返す前の爆弾が自機に触れたら、その場で爆発する（ダメージはその 1 回だけ）。
- 爆風の半径は `explosionRadius`（× 弾の大きさ）。
- **打ち返す前の爆風は自機にだけ効く。** 打ち返した爆風（とそれが誘爆させた爆風）は敵にだけ効く。
  - 自機への爆風は今の `FindPlayerHit` / `ConsumeHit` の流れに乗せた。ジャスト回避・ガード・バリアも今まで通り効く。
  - 敵への爆風は、ダメージの持ち主ごとに 1 回で、ボスも入る。範囲の当たりは `CollectRigEnemiesOnSegment` に、爆心を挟んで上下 0.01m の線分を渡して求める（長さ 0 の線分は何もしないため）。
- **誘爆**：爆風に入ったほかの爆弾は `chainDelay`（0.1 秒）後に爆発する。爆風が自機の物なら、誘爆した爆弾も自機の攻撃になる。
- 打ち返した球（爆弾でない方）が打ち返す前の爆弾に当たると、その爆弾はすぐ爆発する（自機の攻撃）。

**打ち返しの向き**
- `kOwner`：今まで通り。撃った敵へ `reflectTurnRate` で曲がる。
- `kPlayerFacing`：打ち返した瞬間に、技の向き（`StagePlayScene::meleeBasisForward_`）へ飛ぶ。
  - 寄せる敵は、その向きから `aimAssistDeg` 以内・`aimAssistRange` 以内で角度がいちばん近い敵。打ち返した瞬間に 1 体決め、`assistTurnRate`（`reflectTurnRate` より弱い）で曲がる。
  - 候補は、技の向きに伸ばした筒（長さ `aimAssistRange`、半径は寄せる角度ぶん）に掛かる敵（Enemy / Boss。`CollectRigEnemiesOnSegment`）と、撃った敵。撃った敵のいないテストの爆弾でもボスへ寄る。
  - 技の向きは、シーンが `Update` の前に `SetPlayerFacing()` で渡す。

**打ち返しの知らせ：`const std::vector<ReflectHit>& GetReflectHits() const`**
- 中身は、最後の `Update` で終わった「自機の攻撃になった弾」（打ち返した弾・打ち返した爆風で誘爆した爆弾）の一覧。次の `Update` の最初に空になる。
- 読む側は毎フレーム 1 回読む。`Consume`（取ったら消える）にしなかったのは、30 番（ボスのダウン）と 33 番（緊張度）の 2 か所が読むため。
- `ReflectHit` の中身は次の通り。

| 項目 | 中身 |
|---|---|
| `id` / `kind` | 弾の番号・球か爆弾か |
| `target` | 最初に当たった物：`kBoss` / `kEnemy` / `kBomb` / `kNone`（寿命・遠すぎ・空中で爆発） |
| `targetEntity` | 当たった敵・ボスのダメージの持ち主 |
| `owner` | 撃った敵 |
| `pos` | 終わった位置 |
| `bossHit` | 直撃か爆風でボスにダメージを入れた |
| `enemiesHit` / `enemiesKilled` | ダメージを入れた雑魚の数・倒した数（ボスは数えない） |
| `chained` | 誘爆した爆弾（自分は打ち返されていない） |

- 30 番は `bossHit` を見てダウンさせる。33 番は `enemiesKilled` を足す。

**followCamera**
- 弾ごとに `BallLaunchDesc::followCamera`（既定 true）を持つ。調整値の `followCamera` と両方 true の弾だけが、カメラ（レールの前進）と一緒に動く。
- **ボス戦では、ボスの行動が `followCamera = false` で撃つ**（`ctx.scene->GetEnemyBallPart()->Launch(desc)`）。

**テスト（Debug だけ）**
- ImGui の「Enemy Ball (27)」の「Test Bomb」：Reflect Aim（kOwner / kPlayerFacing）と数（1〜5、横に 2m おき）を選んで、「Launch Test Bomb」を押す。
  - カメラの前 25m から、自機へ爆弾を撃つ（爆発までは「Fuse (Test)」）。
  - 撃った敵はいないので、kOwner の打ち返しは来た方へまっすぐ飛ぶ。
- 最後の打ち返しの結果（target・boss・hit・killed・chained）が下に出る。
- 「Test Ring（止まる円形の爆弾）」：自機の前 10m を中心に、水平の円形に止まった爆弾を置く（数・半径を選べる）。ボスが自分の周りに置いて、時間で爆発させる爆弾の形。
  - 「Ring Follow Camera」は、レール中は ON（前進で置いていかれない）、ボス戦は OFF にする。

**ボスの Debug Control（2026-12-15 ユーザーの依頼。ボスのファイルは 30 番の持ち物だが、確認のためにこのチャットで足した）**
- ImGui「Boss Battle」→「Debug Control（ボスの行動を絞る）」。
  - Enabled：チェックした行動だけにする。発狂の咆哮・GravityOrb の HP での自動発動はしない（GravityOrb の「今すぐ使う」は効く）。
  - Move：接近・ジャンプをするか。OFF ならその場から動かない。
  - 攻撃ごとのチェック（`BossAttack.json` の attacks の名前）：チェックした攻撃だけが、クールタイムごとに出る。何もチェックしなければ攻撃しない。
  - Fire Now：チェックした攻撃から、すぐ 1 回出させる。
- 全部外して Move も OFF にすると、ボスは止まったまま（今の行動は最後までやってから止まる）。止まったボスへ Test Ring の爆弾を打ち返して、寄せ・爆風・ボスへの当たりを確かめる。
- 触った関数：`IBossState.h`（`BossDebugControl`・`BossBrain::debug`）、`BossIdleState::Update`・`SelectAttack`（チェックで絞る）・`SelectMove`（新規。移動を選ぶ所を切り出した）・`UpdateDebug`（新規）、`BossStateMachine` / `BossBrainCommand` の `GetDebugControl()`・`GetAttacks()`（新規）、`BossStagePart::Update`（最初に `ApplyDebugControl()`）・`OnImGuiTuning`（`OnImGuiDebugControl()` を呼ぶ）・`ApplyDebugControl` / `OnImGuiDebugControl`（新規、Debug）。

**止まる爆弾（ボスが周りに置く形。2026-12-15 ユーザーの想定）**
- 撃つ指定は `velocity = {0,0,0}`・`homingTurnRate = 0`・`followCamera = false`・`fuseSec`。新しい項目は要らない。
- 「打ち返す前の弾がカメラの後ろへ抜けたら消す」のは、`followCamera` の弾（レール）だけにした。ボス戦で止まった爆弾は、カメラが回り込んでも消えない。

**新しい調整値（`Tuning/EnemyBall.json`）**
- `aimAssistRange` / `assistTurnRate`
- `bombPrefab`：今は CreateBall の球と同じ見た目。打ち返せる合図を付けた専用のプレハブは S3 で作る。
- `bombFuseSec`：テストの爆弾だけが使う。
- `explosionRadius` / `explosionDamage` / `explosionPlayerDamage`
- `explodeEffect` / `explodeSound`
- `chainDelay`

**触った関数**
- `Game/Scene/EnemyBall/EnemyBallPart.h/.cpp`
  - 書き直し：`Throw`（Launch を呼ぶ形に）・`Update`・`Break`・`ReleaseOwner`・`Clear`・`FindPlayerHit`・`ConsumeHit`・`LoadTuning`・`SaveTuning`・`OnImGui`
  - 新規：`Launch`・`SetPlayerFacing`・`GetReflectHits`・`Reflect`・`Explode`・`RecordDamage`・`FindAssistTarget`・`FindThrownBombOnSegment`・`IsAliveTarget`・`LaunchTestBombs`・`LaunchTestRing`（Debug）
- `Game/Scene/GameScene.h`：前方宣言 `class EnemyBallPart;` と `virtual EnemyBallPart* GetEnemyBallPart() { return nullptr; }`
- `Game/Scene/StagePlayScene.h`：`GetEnemyBallPart() override`（`enemyBall_` を返す。ボス戦かどうかは見ない）
- `Game/Scene/StagePlayScene.cpp`：`UpdateEnemyRigs`（`Update` の前に `SetPlayerFacing(meleeBasisForward_)`）
- `Resources/Json/Tuning/EnemyBall.json`：上の調整値を足した（今ある値は変えていない）

**残り（ほかの段でつなぐ）**
- 34 番 S1 の `GetBombFuseScale()` / `GetReflectAssistScale()` はまだ呼んでいない。撃つ側（S3・30 番）と、寄せる角度を決める所で掛ける。

## 3. 吹っ飛ばし（倒した雑魚を飛ばす）

### 3.1 流れ

1. 近接のとどめで雑魚を倒す。
2. 倒した雑魚はすぐに消えず、**飛ぶ体**になって攻撃の向きへ飛ぶ。
3. 飛ぶ体がほかの敵に当たると、ダメージを入れる。小さな雑魚なら倒れて、その雑魚も飛ぶ（連鎖）。
4. 一定時間か一定距離で、死亡エフェクトを出して消える。

### 3.2 決めること

| 項目 | 案 |
|---|---|
| 飛ぶ敵 | 小さい雑魚（Drone・Rusher・CreateBall など）。大きい敵（Carrier・Turret）は飛ばない |
| 飛ぶ向き | 攻撃の向き（カメラ前方＋移動入力の向き）。敵が向きから一定の角度以内にいれば少し寄せる。レティクルがあるなら、レティクルの方向にする案もある |
| 連鎖 | 飛ぶ体に当たって倒れた雑魚も飛ぶ。ただし連鎖の回数に上限（例：3 段） |
| ダメージ | 飛ぶ体のダメージは、とどめの技の威力に比例（溜めや大技で倒すと強く飛ぶ） |
| どの技で飛ぶか | 全部の近接か、強い技（Y の 4 段目・溜め・大技）だけか |

### 3.3 作り方

- 新しい部品（例：`LaunchedEnemyPart`）。`EnemyBallPart` と同じく、シーンへの窓口（`IEnemyRigHost` か専用の host）を受け取る。
- 近接で HP が尽きた敵を `SweepDeadEntities` より先に受け取り、飛ぶ体として預かる。飛び終わったら破棄する。
- 当たりは線分か球で、ほかの敵（Enemy タグ）と調べる。
- 飛ぶ様子の気持ちよさ（回転・軌跡・当たった瞬間の止め）は 29 番の優先順位 6（手触り）で仕上げる。ここでは動きと当たりまで。

## 4. 新しい雑魚

> **2026-12-22：下の 2 種の案は使わない。** 作ったのは「CreateBall の爆弾化」（enemyType `CreateBall` / プレハブ `createball`、爆弾は `enemy_bomb`）と「バリアの敵」（enemyType `Barrier` / プレハブ `barrier_enemy`、板は `barrier_shell`）。中身は §7 の S3〜S5 の状態。

| 名前（案） | 動き | 返し方 |
|---|---|---|
| 爆弾を撃つ雑魚（BombThrower） | CreateBall と同じ体で、球の代わりに爆弾を投げる（作業 0 の `kBomb`） | 打ち返して群れに当てる。間に合わなければ撃ち落とす |
| 爆弾を抱えた雑魚（BombCarrier） | 群れの中に混ざって寄ってくる。斬ると爆弾ごと飛ぶ | 斬って群れの中に飛ばすと、まとめて爆発 |

- どちらも、Wave の enemyType に名前を足す（`kEnemyTypes`）。名前は [29 番 §7.3](29_ImprovementRoadmap.md#73-ほかの設計書との窓口) で決めた物を使う（32 番の配置と 33 番の Director が使う）。
- モデルは新しく作らず、今の雑魚の色・質感違い（プレハブの "look"、27 番 §10）で始める。

### 4.1 精密射撃と今の雑魚（2026-12-18 企画チャットで決めた方向）

精密射撃は道中とボス戦で同じ意味（「正確に位置を定めて狙う」。30 番 §3.1.4）。道中の雑魚には次の方向で弱点を持たせる。作るのはこの設計書のチャット（敵のモデル・部品は 27 番と相談）。

- **Rusher**：口を開けた時に、精密中はコアが透けて見える → 貫通のチャージで外殻の外から撃ち抜ける（段階 1 のチャージも貫通にするのは 30 番 §4 S10）。
- **Carrier**：体力が高い代わりに、精密中だけ見える弱点を持たせる。
- 弱点へ当てると必殺技ゲージが溜まる（30 番 §3.1.4。道中も同じ）。

## 5. 近接が届く距離に敵が来るか

- 道中の近接が成り立つには、雑魚が近くまで来る必要がある。
- Rusher（突進）・ScreenHover（画面内で止まる）・爆弾を抱えた雑魚は近くに来る。遠くの Drone は来ない。
- **2026-12-18 確かめた事実**：今の `stage1.json` では近接が届く雑魚がほぼいない。自機はカメラの 12m 前（`StagePlay.json` の `player.localOffset` z=12。h の既定値 6 ではない）、近接の当たりは自機から 2〜3m（Y4 のカプセル半径 1・高さ 3）。HoverEnemy の `camera_offset` は z≈30 なので自機の約 18m 先で止まる。Rusher は突進ですれ違う一瞬だけ。Drone・CreateBall・Carrier は遠い。**近くに来させるには HoverEnemy の `camera_offset` の z を 14〜16 にする**（自機の 2〜4m 先）。**敵は必ず自機より奥（z > 12）に置く。カメラと自機の間に出すと見づらい（2026-12-18 ユーザー指摘）**。32 番・33 番の配置で使う。
- **近くに来る敵をどの時間に何体出すか**は、32 番（起・承の配置）と 33 番（Director）で決める。この設計書は「近くに来る敵の動き」までを持つ。

## 6. 決めること（ユーザー）

- [ ] 吹っ飛ばしの向きの決め方（攻撃の向き＋寄せ／レティクル）：**仮決め（2026-12-18）＝攻撃の向き（技の向き＋移動入力）＋一定の角度以内の敵へ少し寄せる**。実機で見て直す（`LaunchedEnemy.json`）
- [x] 吹っ飛ばす技 → **Y の全段と溜め・大技（2026-12-18 変更）**：Y の 1〜4 段目・Y+B の溜め・RT+Y+B の大技でとどめを刺した時に飛ぶ。B では飛ばない。（2026-12-15 は「Y の 4 段目など強い技だけ」だったが、Y4 までに雑魚が倒れて飛ばせないので Y 全段にした）
- [ ] 連鎖の上限：**仮決め（2026-12-18）＝3 段**。実機で見て直す（`LaunchedEnemy.json` の `maxChain`）
- [x] 連鎖の形 → **当たったら爆発・HP に関係なく連鎖・段ごとに強くなる（2026-12-19 決定、数字は仮）**：飛ぶ体は最初に当たった敵の所で止まって爆発し、範囲ダメージを出す。当たった敵がドローン・ホバーなら HP に関係なく倒れて次の体になる。段が進むほど体のダメージ・爆発のダメージ・爆発の半径が大きくなる。飛ぶのはドローンとホバーだけ（Rusher・CreateBall は外した）。Carrier は飛ばないが、出したドローンを連鎖で巻き込むと爆発で大きく削れる（「連鎖を使うと Carrier を楽に倒せる」）。爆発の範囲で倒れただけの敵は飛ばない。
- [ ] チャージ射撃のビームで薙ぎ払えるようにする（長く・判定を細く狙わせるか）→ [Backlog.md §4](Backlog.md) へ（2026-12-19、ユーザーが後で調整）
- [x] 新しい雑魚 → **2026-12-20 ユーザー決定**（§4 の 2 種の案は置き換え）
  - **CreateBall を改良して、爆弾を投げる敵にする**（BombThrower を新しく作らない）。近接で打ち返した球は、今の「CreateBall 本体へ曲がって飛ぶ」をやめて、**吹っ飛ばした雑魚と同じく飛んでいき、その先の敵に当たる**（`LaunchedEnemyPart` の連鎖・爆発に乗せる形が案）。
  - **バリアの敵**（新しい敵。モデルはまだ無い）：広めのバリアでそこそこの範囲の敵を守りながら、爆弾をいくつか作って一気に飛ばしてくる。バリアは**打ち返した爆弾・連鎖した敵の爆発で割りやすい**、**チャージの貫通で本体を直接狙って倒せる**。モデルができるまでは仮の見た目で作る。
  - 爆弾を抱えた雑魚（BombCarrier）は作らない（必要になったら Backlog へ）。
- [ ] 道中の敵ごとのロック → [Backlog.md §4](Backlog.md) へ移した（2026-12-19）

## 7. 実装ステップ

| 段 | 中身 | 前提 |
|---|---|---|
| 作業 0 | §2 の `EnemyBallPart` の拡張。`GameScene::GetEnemyBallPart()` | ― |
| S1 | 吹っ飛ばし：倒した雑魚を飛ぶ体にして飛ばす（連鎖なし） | ― |
| S2 | 飛ぶ体の当たり・ダメージ・連鎖 | S1 |
| S3 | CreateBall を爆弾を投げる敵にする（射撃でも壊せる） | 作業 0 |
| S4 | バリアの敵（`Barrier`。湾曲したバリアと、まわりを回る爆弾） | 作業 0、S1、S3 |
| S5 | 打ち返した爆弾を、吹っ飛ばした雑魚と同じ動きに乗せる（`ReflectAim::kLaunch`。爆風で雑魚も飛んで連鎖） | 作業 0、S1、S2 |
| S6 | テスト用の Wave（`Resources/Json/Waves/test_rail_action.json`）で確認 | S1〜S5 |
| S7 | **30 番からの依頼**：近接の技に「相殺できる」印を付け、当たった時に分かるようにする（Y 系と溜め攻撃。`MeleeCombo.json` の技ごとに持つ形が案。30 番 §3.1.6）。30 番 S7 の前に要る | ― |
| S8 | 精密射撃で見える雑魚の弱点（§4.1：Rusher のコア・Carrier の弱点） | 30 番 S10 |
| S9 | **30 番からの依頼**：`Scene/EnemyBeam/EnemyBeamPart`（Turret のビーム）に「撃っている間も自機を追う」設定（向きを変える速さの上限。JSON で調整）を足し、ボスからも撃てる口を作る。今の Turret の動き（撃っている間は向き固定）は設定の既定値で残す（30 番 §2.8） | ― |

### S3・S4・S5 の状態（2026-12-23：ビルド・実機 OK。爆弾の飛び方・耐久の直しも含む）

**S3 CreateBall の爆弾**
- `throwBomb`（true）で爆弾を投げる。時間では爆発せず、自機に触れると爆発（25 ダメージ）。false にすると前の球に戻る。見た目は `throwBombPrefab`（`enemy_bomb`＝赤橙）。`bombPrefab` は変えていないので、ボス戦の爆弾は見た目も動きも今まで通り。
- 射撃・ビームで撃つとその場で爆発する（`shotDamage` 40・`shotRadius` 3m、自機には当たらない・雑魚は飛ばさない）。`BallLaunchDesc::shootable` の爆弾だけで、既定は false。

**S5 打ち返し**
- `ReflectAim::kLaunch`：打ち返した爆弾を `LaunchedEnemyPart::LaunchProp` に渡す。向き・寄せ・爆発は吹っ飛ばした雑魚と同じ（強さ `launchPower` 1.5、ダメージ `launchDamage` 120）。
- 打ち返した爆弾の爆風だけは、範囲の `smallPrefabs` の雑魚を HP に関係なく倒して飛ばす（`maxChain` 段まで）。飛んだ雑魚の爆風は今まで通り飛ばさない。爆風は残っている爆弾も誘爆させる。自機には当たらない。
- 知らせ：打ち返した時に `ReflectHit`（`launched = true`、倒した数は 0）が出て、倒した数は `LaunchedEnemyPart::GetResults()` に入る（33 番は二重に数えない）。

**S4 バリアの敵**
- 形：敵の 4m 前に、横 14m × 縦 5m の横長の面。真ん中が自機側へせり出し、端が敵の方へ曲がる（`curveRadius` 12m の球の一部）。見た目は半透明の板 5 × 3 枚（仮）で、耐久が減ると赤くなる。割れたら戻らない。
- 自機側から通るのは貫通射撃だけ。普通の弾・飛ぶ斬撃・打ち返した爆弾・吹っ飛んだ雑魚は面で止まる。爆風は面の向こうの敵・爆弾に届かない（バリアを割った爆発も同じ）。敵の弾・爆弾は通る。
- バリアへのダメージ（耐久 300）：射撃 × 0.2、ビーム 0.1 秒ごとに 3、近接・飛ぶ斬撃 × 2.0、爆発 × 4.5（打ち返した爆弾 1 発で割れる）。
- 爆弾：出て 2 秒後に 5 個作り、敵を中心に半径 4m で画面の奥行きの軸で 3 秒回し、その後 0.6 秒おきに 1 個ずつ飛ばす。全部なくなってから 3 秒後に次。上下に来た爆弾はバリアの外に出るので撃てて、爆発が敵に届く（150。敵の HP は 600）。
  - **飛び方（2026-12-23 に一斉発射から変更）**：上→右→下→左→上の順に、敵から外側へ飛び出し、大きく 1 回曲がって自機へ向く（`bombCurveTurnRate`）。その後は弱く追う（`bombTurnRate`）。一斉だと固まって来て、1 個の爆発で残りが誘爆し、打ち返した爆弾がバリアまで届かなかった。
  - 曲がっている間は画面の端の手前で外へ進む分を弱め、画面の外へ出さない（`SetViewExtent`・`DampTowardViewEdge`。道中の縦の画角は約 26 度で、34m 先は中心から上下 7.8m しか映らない）。**回っている間は抑えないので、敵を高く置きすぎない**（34m 先なら `camera_offset` の上は 2m くらいまで）。
  - 射撃への耐久は 40（通常弾 3 発）。CreateBall の爆弾は 1 発のまま（`BallLaunchDesc::shotHp` の既定 0）。
  - ほかの弾の爆風では誘爆しない（`chainable = false`）。吹っ飛んだ体・打ち返した爆弾の爆発では誘爆する。
  - 川の区間では水面より下へ潜らない（`SetFloorY`。高さは `RailStagePart::GetPlayerFloorY`）。
- 飛ぶ斬撃は爆弾を素通りする（CreateBall の爆弾も）。打ち返した近接の後に出て、残りの爆弾まで壊していたため。
- Wave の `shoot_interval_sec` は 0 にする（0 でないと停止型の弾も撃つ）。
- 弾は 1 フレームに約 11m 進み、板の重なり判定では抜けるので、面との当たりは線分で計算している。`GameScene::OnPlayerBulletSweep`（新しい仮想関数、既定は何もしない）が、弾がこのフレームに進む線分を派生シーンへ渡す。

**新しいファイル**：`Game/Scene/EnemyBarrier/EnemyBarrierPart.h/.cpp`、`Tuning/EnemyBarrier.json`、`Prefabs/barrier_enemy.json`・`barrier_shell.json`・`enemy_bomb.json`。`CG2_0_1.vcxproj` に `ClCompile`/`ClInclude` を 1 行ずつ、`.filters` にフィルタ `DirectXGame\Game\Scene\EnemyBarrier` と 2 ファイルを足した。

**触った関数**
- `EnemyBallPart`：`Throw`・`Launch`・`Reflect`・`Update`・`Explode`・`Break`・`FindPlayerHit`・`SparkOnSegment`・`LoadTuning`・`SaveTuning`・`OnImGui`・`LaunchTestBombs`・`LaunchTestRing`。新規：`SetPartners`・`HandOverToLaunched`・`UpdateOrbit`・`BlastRadiusOf`・`BlastDamageOf`・`IsBallAlive`・`FindShootableOnSegment`・`Shoot`・`ShootAllOnSegment`・`DetonateInRadius`・`OverlapsShot`・`DamageByShot`・`SetFloorY`・`SetViewExtent`・`GetCameraPlane`・`DampTowardViewEdge`
- `LaunchedEnemyPart`：`RequestLaunch`・`Spawn`・`HitAlongSegment`・`Explode`。新規：`SetPartners`・`LaunchProp`・`LaunchDirection`・`ChainKillDamage`・`PushChain`
- `GameScene`：`OnPlayerBulletSweep`（新規の仮想関数）、`UpdateBullets`（それを呼ぶ）
- `StagePlayScene`：`OnPlayerBulletSweep`（override）、`Initialize`・`CollectBeamHits`・`UpdateEnemyRigs`・`ClearEnemyRigs`・ImGui「Enemy Barrier (31)」
- `RailStagePart.cpp`：`kEnemyTypes` に `"Barrier"` を足しただけ

**実機で見ること**（`test_rail_action.json`）
- 84 秒 CreateBall と 85 秒 HoverEnemy 3 体：打ち返した爆弾が群れへ飛び、爆風で飛んだ雑魚が連鎖するか。撃って壊した時は飛ばないか。
- 100 秒 バリアの敵・101 秒 奥に 2 体・106 秒 手前に 2 体：普通の弾が止まるか、チャージのビームが本体に当たるか、上下の爆弾を撃つと本体が大きく削れるか、手前の雑魚を飛ばすとバリアが割れるか、爆弾が 1 個ずつ曲がって来て打ち返すとバリアまで届くか、半透明の板の重なりが変に見えないか。
- ボス戦の爆弾の打ち返しが変わっていないか。

### S9 の状態（2026-12-18：コードまで・ビルド未確認）

`EnemyBeamPart` に「撃っている間も自機を追う」設定と、ボスから撃つ口を足した。Turret の動きは変わらない（`fireTurnRate` の既定 0 ＝撃っている間は向き固定）。

- `Tuning/EnemyBeam.json` に `fireTurnRate`（rad/秒）を追加。0 超にすると、撃っている間も自機へ向きを変える（毎秒この角度が上限。横へ動き続けると追いつかれない遅れを作る）。ImGui にも欄を追加。
- ボスから撃つ口（呼び出しは 30 番 S16 側）：

```cpp
EnemyBeamPart::Options opt;
opt.fireTurnRate = 1.2f;   // 負なら JSON の値。0 で固定
opt.aimTurnRate  = -1.0f;  // 負なら JSON の値（予兆で追う速さ）
opt.damage       = -1;     // 負なら JSON の値
opt.turnOwner    = false;  // ボスは自分の向きをビームに合わせない
opt.originProvider = [this](Vector3& out) { out = /* 口・手などのワールド位置 */; return true; };  // 空なら撃った敵の位置
EnemyBeamPart::BeamId id = scene->GetEnemyBeamPart()->Start(bossEntity, opt);
// 途中かどうか：GetEnemyBeamPart()->IsActive(id)
```

- `Start(owner)`（引数 1 つ）は従来どおり Turret 用。撃った敵（owner）が消えるとビームも消える。当たりは今までどおり `FindPlayerHit`（ジャスト回避・ガード・バリア）で処理される。
- `GameScene::GetEnemyBeamPart()` を追加（`StagePlayScene` が `enemyBeam_` を返す）。
- ビーム部品はレールのカメラに依存しない（自機の当たり判定の中心だけを狙う）ので、カメラが前進しないボス戦でもそのまま使える。
- 撃つ所は `muzzle`（元の位置から向きへ出す距離）。ボスは大きいので `originProvider` で口の位置を渡し、必要なら `muzzle` を調整。

### S7 の状態（2026-12-18 作成・2026-12-19 ビルド OK。印は見た目に出ないので、相殺の確認は 30 番 S7 で）

近接の技に「相殺できる」印を付け、30 番の相殺が読む口を作った。相殺そのもの（受付・ハイパーアーマー・ボスが弾かれる）は 30 番 S7。

- `MeleeMove` に `counter`（bool）を追加。`MeleeCombo.json` の技ごとに `"counter": true` で付ける（無い技は false）。ImGui の技の欄にもチェックを追加。
  - 付けた技：Y の 1〜4 段目（`base.Y`）、溜め攻撃の `afterB4`・`afterY4`・`burst`（RT+Y+B の大技）の全段階。単独の溜め（`solo`）は強化だけで攻撃を出さないので付けない。B は付けない。
- **読む口（30 番が使う）**

| API | 中身 |
|---|---|
| `MeleeComboPart::IsCounterActive()` | 相殺できる技の判定がいま出ているか（判定が出てからスキが明けるまで。出る前の予兆の間は false） |
| `MeleeComboPart::GetCounterHits()` | 相殺できる技が当たった一覧（`MeleeCounterHit { target＝ダメージの持ち主, pos＝当たった所 }`）。近接の当たり（当たり判定の中）で積まれ、次の `meleeCombo_.Update` の最初に空になる。`OnPlayerMeleeHit` の後〜次の近接の Update の前に読む |

  - 30 番は「ボスの近接攻撃の受付中に、`GetCounterHits()` に `target＝ボス` が入った」か、ボスへの当たりの所で `IsCounterActive()` を見て相殺にする。
- **当たった時に分かるように**：`MeleeCombo.json` の `counterHitEffect`（空なら出さない）を、相殺できる技が当たった所に出す。ImGui「Melee Combo」に `Counter Active`（いま相殺できるか）と `Counter Hits`（当たった回数）を出した。合図のエフェクトは 30 番の相殺の見た目と合わせて決める（今は空）。
- 触った関数：`MeleeComboPart.h`（`MeleeMove::counter`・`MeleeCounterHit`・`IsCounterActive`・`GetCounterHits`・`NotifyHit`・`counterHitEffect_` など）、`MeleeComboPart.cpp` の `VisitMove`（`counter`・`blowAway` の読み書き）・`Update`（最初に一覧を空に）・`Reset`・`NotifyHit`（新規）・`VisitTuning`（`counterHitEffect`）・`OnImGui`・`DrawMove`。`StagePlayScene::OnPlayerMeleeHit`（`meleeCombo_.NotifyHit` を呼ぶ）。

### S1・S2 の状態（2026-12-18 実機 OK・連鎖まで確認。2026-12-19 連鎖を爆発式に作り直し＝ビルド・実機 OK）

強い技（`MeleeMove::blowAway` > 0）でとどめを刺した小さい雑魚を飛ばし、飛ぶ体がほかの敵に当たってダメージ・連鎖する。

- **飛ばす技**：`MeleeMove` に `blowAway`（飛ばす強さ。0 で飛ばさない、1 で基準の速さ）を追加。付けた技：Y の 1〜4 段目（0.6 / 0.7 / 0.8 / 1.0。2026-12-18 に Y1〜Y3 を追加）、`afterB4`・`afterY4`・`burst` の段階 1〜3（1.0 / 1.2 / 1.5）。大技の回転斬り（2 回目以降の判定）も同じ技なので飛ばす。
  - 飛ぶ斬撃・ビーム（`MeleeLaunch`・刃の飛ぶビーム）のとどめは飛ばない（近接の判定のとどめだけ）。
- **身代わりで飛ばす**：倒した敵そのものは今まで通り次の `SweepDeadEntities` で消える（スコア・撃破数・ドロップ・kill t はそのまま）。死亡エフェクト（"death" スロット）だけ空にして、同じプレハブから当たりの無い身代わり（タグ None・当たり無し・HP 無効）を出して飛ばす。飛び終わった所で元の死亡エフェクトと `finishSound`（`se_explode`）を出す。
  - `GameScene`・`RailStagePart` は触らずに済んだ。代わりに、倒した瞬間の爆発音は今まで通り鳴る。Rusher の頭骨・CreateBall の抱えた球などの部品は身代わりに付かない（手触りの段で直す）。
  - 身代わりを出すのは次のフレームの `Update`（当たり判定の中で実体を足さないため）。
- **飛ぶ向き（仮決め）**：技の向き（`meleeBasisForward_`）＋移動入力（STG は技の右・上 × 入力 × `inputBias`。ボス戦は技の向きがもうスティックの向きなので足さない）。その向きから `assistDeg` 以内・`assistRange` 以内で角度がいちばん近い敵を 1 体決め、`assistTurnRate` で少しずつ曲がる。
- **2026-12-19 作り直し（爆発式の連鎖、ビルド・実機 OK）**：下の「当たり」「連鎖」「飛ぶ敵」は 12-18 の形。12-19 からはこう：
  - **当たり**：毎フレーム体の通った線分でいちばん手前の敵 1 体に当て、**その所で止まって爆発する**（貫かない）。何にも当たらなければ `life`・`maxDistance` で終わった所で爆発する。
  - **爆発**：中心から半径 `explosionRadius`（4m）× `explosionRadiusGrowth`（1.25）^段 の中の敵に、体のダメージ × `explosionDamageRate`（1.0）。当たった敵（Carrier など倒れない敵）にも体のダメージと爆発の両方が入る。爆発で倒れた敵は飛ばない。見た目は元の敵の死亡エフェクト＋`explosionEffect`（空。大きさは段で変えていない＝エフェクトの大きさを変える仕組みが EffectManager に無い）。
  - **連鎖**：当たった敵が `smallPrefabs`（`drone`・`HoverEnemy`）なら、**HP に関係なく倒して**（ダメージを残りの HP 以上にする）同じ向きへ次の体として飛ばす（`maxChain` 3 段まで。上限を超えた段ではダメージだけ）。体のダメージは段ごとに × `chainDamageRate`（0.8→**1.3**）。`damageRate` 1.0→**2.5**（攻撃力 14 なら 35 → 46 → 59 → 77。Carrier の HP は 500）。
  - **爆発音の二重**：倒した瞬間の音を止めた。`GameScene::SweepDeadEntities` が `ShouldPlayDeathSound`（新しい仮想関数、既定 true）を聞き、`StagePlayScene` は飛ばした元の敵（`LaunchedEnemyPart::IsLaunchSource`）なら false。体の爆発の `finishSound` だけ鳴る。
  - 触った関数：`LaunchedEnemyPart::HitAlongSegment`（作り直し）・`Explode`（新規）・`Finish`（爆発を呼ぶ・`explosionEffect`）・`Update`（当たって止まったら続きを飛ばす）・`IsLaunchSource`（新規）・`VisitTuning`・`OnImGui`、`GameScene::ShouldPlayDeathSound`（新規）・`SweepDeadEntities`、`StagePlayScene::ShouldPlayDeathSound`（override）。`LaunchedEnemy.json` に `explosionDamageRate`・`explosionRadius`・`explosionRadiusGrowth`・`explosionEffect`。
  - 実機で見ること：手前の敵に当たって止まり爆発するか／奥のドローン・ホバーへ 3 段まで続くか／段ごとに強くなる手応え／Carrier の近くで連鎖させると大きく削れるか／爆発音が 1 回か。テスト Wave に Carrier はまだいない。
- **当たり（S2）**：毎フレーム、体の通った線分（太さ＝元の敵の当たりの半径 × `hitRadiusScale`）に重なった敵（`CollectRigEnemiesOnSegment`）に、とどめの技の威力（攻撃力 × 技の `damageScale`）× `damageRate` のダメージ。同じ相手には 1 回だけで、体は貫いて進む。もう倒れている敵には当てない。
- **連鎖（S2、仮決め 3 段）**：飛ぶ体で倒した小さい雑魚も、当てた体の向きへ飛ぶ。強さ × `chainPowerRate`、ダメージ × `chainDamageRate`。`maxChain` 段まで。
- **飛ぶ敵**：`smallPrefabs` のプレハブ名（drone・rusher・createball・HoverEnemy）で Enemy タグのもの。carrier・turret は飛ばない。
- 飛ぶ時間 `life`・距離 `maxDistance` で終わる。`followCamera` でカメラ（レールの前進）と一緒に動く。
- **知らせ（33 番の緊張度へ）**：`LaunchedEnemyPart::GetResults()`。最後の `Update` で飛び終わった体ごとの `Result { chainDepth, enemiesHit, enemiesKilled, pos }`。次の `Update` の最初に空になる。何か所から読んでもよい（`GetReflectHits` と同じ形）。33 番は `enemiesKilled` を足す。部品は `StagePlayScene::launchedEnemy_`。
- **調整値**：`Resources/Json/Tuning/LaunchedEnemy.json`（`smallPrefabs`・`speed`・`life`・`maxDistance`・`spinSpeed`・`inputBias`・`assistDeg`・`assistRange`・`assistTurnRate`・`hitRadiusScale`・`damageRate`・`maxChain`・`chainPowerRate`・`chainDamageRate`・`followCamera`・`hitEffect`・`launchSound`・`finishSound`）。ImGui「Launched Enemy (31)」で調整・Save。
- 新しいファイル：`Game/Scene/LaunchedEnemy/LaunchedEnemyPart.h/.cpp`、`Tuning/LaunchedEnemy.json`。`CG2_0_1.vcxproj` に `ClCompile`/`ClInclude` を 1 行ずつ、`.filters` にフィルタ `DirectXGame\Game\Scene\LaunchedEnemy` と 2 ファイルの行を足した。
- 触った関数
  - `LaunchedEnemyPart`（新規）：`Initialize`・`SetAttackDirection`・`RequestLaunch`・`Update`・`Clear`・`IsLaunchedEntity`・`GetResults`・`LoadTuning`・`SaveTuning`・`VisitTuning`・`OnImGui`・`IsSmallEnemy`・`PushRequest`・`Spawn`・`FindAssistTarget`・`HitAlongSegment`・`Finish`・`IsAliveTarget`
  - `MeleeComboPart`：`MeleeMove::blowAway`、`GetCurrentBlowAway`・`GetCurrentDamageScale`（新規）
  - `StagePlayScene.h`：`#include "LaunchedEnemy/LaunchedEnemyPart.h"`、`launchedEnemy_`
  - `StagePlayScene.cpp`：`Initialize` の部品を作る所（`enemyBall_` の後）、`UpdateEnemyRigs`（`SetAttackDirection`→`Update`）、`ClearEnemyRigs`、死亡演出の始まり（敵のビーム・球を止める所）、保存から外す判定（`IsLaunchedEntity`）、ImGui（「Launched Enemy (31)」）、`OnPlayerMeleeHit`（`RequestLaunch`。`specialActive_` の早期 return より前に移した）
  - `Resources/Json/Tuning/MeleeCombo.json`：`counter`・`blowAway` を足した（ほかの値は変えていない）
- 実機で見ること：Y4・溜め・大技のとどめで雑魚が飛ぶか／B では飛ばないか／飛ぶ向きと寄せが自然か／連鎖で 3 段まで倒れるか／倒した瞬間に二重に爆発しないか。
- **2026-12-18 実機で飛ばなかった（Launched Total が 0）**：振りと同時に撃つ飛ぶビームの刃（24 番 §14）が先に敵を倒していた（近接の判定のとどめでないと飛ばない）。**飛ぶビームの刃を振り切った（判定が消えた）後に撃つ**ように変えた：`StagePlayScene::SpawnComboMelee` で予約（待ち＝判定の持続 `meleeActiveDuration` × 技の速さ＋`delayAfterSwing`）→ `UpdatePendingBladeWaves`（`UpdatePlayerBeams` の中、`UpdateMeleeLaunches` の後）で撃つ。`StopAllPlayerBeams` で予約も捨てる。`StagePlay.json` の `melee.bladeWave`：`speed` 60→80、`delayAfterSwing` 0.0 を新設（ImGui「Blade Wave」の Delay After Swing）。コードまで・ビルド未確認。Y4 からの溜めの斬撃（`launch`、24 番 §15）は技が出た時に撃つまま（溜めのとどめで飛ばなければ同じ待ちを入れる）
- **2026-12-18 飛ぶ斬撃の強い範囲（コードまで・ビルド未確認）**：剣のカプセルが外れて斬撃がとどめを刺すと飛ばなかった（盾の突進 18・剣 42/28・斬撃 21 に対し HoverEnemy は純度 I で 18、V で 30）。**斬撃は撃った所から `strongDistance`（10m）までを強い範囲**にした：威力 × `strongDamageScale`（1.5）・見た目 × `strongSizeScale`（1.5。当たりは変えない）・`strongEffect` を付けていく（空なら出さない。専用のエフェクトは未作成）・**Blow Away のある技（Y の全段）から出た斬撃は、強い範囲のとどめで吹っ飛ばす**。その後は威力が下がっていき、届く距離（`distance` 40m）で × `falloffMinScale`（0.4）。遠くの敵は倒すだけで飛ばない。時間でなく距離にしたのは、80 m/s で 40m だと飛んでいる時間が 0.5 秒しかないため。
  - `GameScene`：`SpawnPlayerBullet` が弾のプリミティブを返す。自機の弾の当たりに `AdjustPlayerBulletDamage`（ダメージの直前）・`OnPlayerBulletHit`（直後）の仮想関数を足した（既定は何もしない）
  - `StagePlayScene`：`BladeWaveRuntime`・`bladeWaves_`、`FireBladeWave(attackPower, blowAway)`、`UpdateBladeWaves`・`BladeWaveTraveled`・`EndBladeWaveStrong`（新規）、`AdjustPlayerBulletDamage`・`OnPlayerBulletHit`（override）、`StopAllPlayerBeams`。`StagePlay.json` の `melee.bladeWave` に `strongDistance`・`strongDamageScale`・`falloffMinScale`・`strongSizeScale`・`strongEffect`。ImGui「Blade Wave」の Strong (31)

### S6 の状態（2026-12-18 作成・2026-12-19 実機で使用済み。吹っ飛ばし・連鎖の確認に使った）

- `Resources/Json/Waves/test_rail_action.json`（新規）：HoverEnemy を自機の近くの奥（`camera_offset` z 15〜34。自機は z=12）に止めて、近接・吹っ飛ばし・連鎖を試す Wave。
  - 3 秒：正面に 1 体（Y4・溜めのとどめで飛ぶか）
  - 15・54・66 秒：正面から奥へ一列に 4 体（連鎖。手前を飛ばすと奥へ当たる）
  - 28 秒：手前にかたまって 4 体（近接で複数に当たる・連鎖）
  - 41 秒：正面の 1 体と、斜め奥に 2 体（寄せ `assistDeg` が効くか）
  - 70・72 秒：Rusher（本番と同じ `EnemyPath_Low_Rusher`）
  - 84〜85 秒：CreateBall と HoverEnemy 3 体（2026-12-22 追加。S3・S5）
  - 100〜106 秒：バリアの敵と、奥・手前に HoverEnemy 2 体ずつ（2026-12-22 追加。S4）
- **読み込む Wave の切り替え（Debug のみ）**：Wave Editor に「Wave File」のコンボ（`Resources/Json/Waves/` の JSON を選ぶと読み直す）を足した。起動時は今まで通り `stage1.json`。Save Wave は選んでいるファイルへ保存する。
- 触った関数：`RailStagePart::DrawWaveFileSelector`（新規。`RailStagePart.h` に宣言）、`RailStagePart::DrawWaveEditorUI`（Save Wave の行の後で呼ぶ）。

本番の `stage1.json` への配置は 32 番の担当（29 番 §7.2）。

## 8. 触るファイル

この設計書のチャットが持つ：

- `Game/Scene/EnemyBall/**`（作業 0）
- `Game/Scene/Melee/**`（とどめの知らせを出す所と、S7 の「相殺できる」印だけ。コンボの中身は変えない）
- `Game/Scene/EnemyBeam/**`（2026-12-18 に持ち主になった。S9）
- `Game/Scene/EnemyBarrier/**`、`Tuning/EnemyBarrier.json`（2026-12-22。S4）
- 吹っ飛ばしの新しい部品（場所は作る前に確認）
- `Game/Enemy/Commands/` の新しいコマンド（爆弾を撃つ・抱えて寄る）
- 新しいプレハブ、`Tuning/EnemyBall.json`、テスト用の Wave

`GameScene.h` には `GetEnemyBallPart()` の 1 行だけを足す。`StagePlayScene` は配線だけ。新しいファイルは作る前にユーザーに名前と場所を確認する（`Project/CLAUDE.md`）。

## 9. 確認すること（実機）

- 道中で、斬った雑魚が飛んでほかの敵に当たり、まとめて倒れるか。
- 爆弾を打ち返して群れに当てたとき、気持ちよく倒せるか。
- 打ち返しの向きを自分で決めている感じがあるか（自動すぎないか）。
- S3〜S5 の細かい確認は §7「S3・S4・S5 の状態」。
- CreateBall の今までの動きが壊れていないか。
