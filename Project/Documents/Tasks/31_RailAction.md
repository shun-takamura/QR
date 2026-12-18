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
- **近くに来る敵をどの時間に何体出すか**は、32 番（起・承の配置）と 33 番（Director）で決める。この設計書は「近くに来る敵の動き」までを持つ。

## 6. 決めること（ユーザー）

- [ ] 吹っ飛ばしの向きの決め方（攻撃の向き＋寄せ／レティクル）
- [x] 吹っ飛ばす技 → **強い技だけ（2026-12-15 決定）**：Y の 4 段目・Y+B の溜め・RT+Y+B の大技などで、とどめを刺した時だけ飛ぶ
- [ ] 連鎖の上限
- [ ] 新しい雑魚の 2 種でよいか
- [ ] 道中の敵ごとのロック（レティクルがロックした敵へ瞬時に合う。近接が当たるかを判断しやすい）：**保留（2026-12-18）**。今の道中のロックは、レティクルの線が敵の球に重なった時だけロックする作り（`StagePlayScene::UpdateAimTarget`）

## 7. 実装ステップ

| 段 | 中身 | 前提 |
|---|---|---|
| 作業 0 | §2 の `EnemyBallPart` の拡張。`GameScene::GetEnemyBallPart()` | ― |
| S1 | 吹っ飛ばし：倒した雑魚を飛ぶ体にして飛ばす（連鎖なし） | ― |
| S2 | 飛ぶ体の当たり・ダメージ・連鎖 | S1 |
| S3 | 爆弾を撃つ雑魚（BombThrower） | 作業 0 |
| S4 | 爆弾を抱えた雑魚（BombCarrier） | 作業 0、S1 |
| S5 | 道中の打ち返しを `kPlayerFacing` にする（狙う要素） | 作業 0 |
| S6 | テスト用の Wave（`Resources/Json/Waves/test_rail_action.json`）で確認 | S1〜S5 |
| S7 | **30 番からの依頼**：近接の技に「相殺できる」印を付け、当たった時に分かるようにする（Y 系と溜め攻撃。`MeleeCombo.json` の技ごとに持つ形が案。30 番 §3.1.6）。30 番 S7 の前に要る | ― |
| S8 | 精密射撃で見える雑魚の弱点（§4.1：Rusher のコア・Carrier の弱点） | 30 番 S10 |
| S9 | **30 番からの依頼**：`Scene/EnemyBeam/EnemyBeamPart`（Turret のビーム）に「撃っている間も自機を追う」設定（向きを変える速さの上限。JSON で調整）を足し、ボスからも撃てる口を作る。今の Turret の動き（撃っている間は向き固定）は設定の既定値で残す（30 番 §2.8） | ― |

本番の `stage1.json` への配置は 32 番の担当（29 番 §7.2）。

## 8. 触るファイル

この設計書のチャットが持つ：

- `Game/Scene/EnemyBall/**`（作業 0）
- `Game/Scene/Melee/**`（とどめの知らせを出す所と、S7 の「相殺できる」印だけ。コンボの中身は変えない）
- `Game/Scene/EnemyBeam/**`（2026-12-18 に持ち主になった。S9）
- 吹っ飛ばしの新しい部品（場所は作る前に確認）
- `Game/Enemy/Commands/` の新しいコマンド（爆弾を撃つ・抱えて寄る）
- 新しいプレハブ、`Tuning/EnemyBall.json`、テスト用の Wave

`GameScene.h` には `GetEnemyBallPart()` の 1 行だけを足す。`StagePlayScene` は配線だけ。新しいファイルは作る前にユーザーに名前と場所を確認する（`Project/CLAUDE.md`）。

## 9. 確認すること（実機）

- 道中で、斬った雑魚が飛んでほかの敵に当たり、まとめて倒れるか。
- 爆弾を打ち返して群れに当てたとき、気持ちよく倒せるか。
- 打ち返しの向きを自分で決めている感じがあるか（自動すぎないか）。
- CreateBall の今までの動きが壊れていないか。
