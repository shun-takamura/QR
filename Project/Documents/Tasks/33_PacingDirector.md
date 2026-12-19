# 33. 道中の密度と緩急（緊張度の曲線と Director）

2026-12-15 作成。[29 番](29_ImprovementRoadmap.md)の優先順位 4。**2026-12-18 S1〜S4・S6 をコードまで（ビルド・実機は未確認。§8.1）。S5・S7（Director）はまだ。**

先生の指摘：道中がスカスカ。雑魚としっかり戦うのか、なぎ倒して進むのか。→ 方向は**なぎ倒して進む（無双寄り）**。ただし常に敵が多いと解放の時間がないので、**緊張と解放の波**をつける。

ゴール：
1. 道中の敵の山と解放の波を、作り手が**曲線で見て**決められる。
2. 実際に遊んだときの緊張度を記録して、目標と比べられる。
3. 山と山の間の細かい波は、緊張度を見て敵を出す **Director** が作る。

参考：L4D の AI Director（Booth, Valve 2009）、興味曲線（Schell）、起承転結のレベル設計（林田宏一）。要点は 29 番 §4.4。
並行作業の取り決めは [29 番 §7](29_ImprovementRoadmap.md#7-並行作業の段取りと共通の取り決め)。

## 1. 今のコード（2026-12-15 に読んだ事実）

| 物 | 場所 | 中身 |
|---|---|---|
| 敵の配置 | `Game/Wave/WaveDef.h` ＋ `Resources/Json/Waves/stage1.json` | 1 件ごとに出現の秒（`triggerSec`）・退避の秒・スプライン・固定位置・カメラ基準のオフセット・数など |
| 出現 | `Scene/RailStagePart.cpp` の `UpdateWaveAndEnemies` | 今の秒が `triggerSec` を越えたら出す。Seek で巻き戻しにも対応 |
| 敵の動き | `Enemy/Commands/*` | スプラインに沿う（Drone・Rusher の登場）、カメラ基準の位置で止まる（ScreenHover）、固定位置（Carrier・Turret）など。**多くはスプラインか固定位置が前提** |
| 区間 | `Tuning/StagePlay.json` の `sections` | SkyAboveClouds 0 / CloudLayer 54 / LowAltitude 66 / Canyon 120 秒 |
| 見せる区間 | 11 番 | 雲抜けの後 66〜72 秒は敵を置かない |
| 撃破数 | `Score/ScoreManager::AddKill` | 数えるだけ |
| 緊張度 | ― | 無い |

## 2. 段取り（3 段階。1 と 2 は Director を作らなくても役に立つ）

| 段階 | 中身 | 役に立つこと |
|---|---|---|
| 1 | **曲線を見る**：今の Wave から敵の密度の曲線を描き、区間の境界・解放の印と並べる | 今のスカスカ具合と、山と解放の位置が見える。32 番の配置を決める材料 |
| 2 | **緊張度を測る**：プレイ中の緊張度を計算して記録し、曲線に重ねる | 「山のつもりが盛り上がっていない」が見える |
| 3 | **Director**：目標の曲線を作り手が描き、Director がそれを追うように敵を出す | 山と山の間の波が自動になる。新しいステージでも、印を置き直すだけで緩急ができる |

## 3. 段階 1：曲線を見る

- Debug の ImGui ウィンドウ（例：「Pacing」）。横軸がステージの秒（0〜180）。
- 描くもの：
  - **密度の曲線**：Wave の出現を秒ごとに数え、ならした値（敵の数 × 重さ。重さは敵の種類ごとの表）。
  - **区間の境界**：`sections` の秒。
  - **解放の印・山の印**：§5 の JSON から。
  - 今の秒の縦線。クリックでその秒へ Seek。
- 曲線の描き方は、エフェクトエディタの `EffectCurve` の表示を参考にする（流用できる所は流用）。

## 4. 段階 2：緊張度を測る

### 4.1 緊張度の式（L4D を元にした案）

| 入力 | 上がる量 |
|---|---|
| 被弾 | 受けたダメージに比例 |
| 瀕死（HP が一定以下） | 大きく上がる |
| 近くで敵を倒した | 距離が近いほど大きい。**無双寄りなので、倒した数を一番大きな入力にする** |
| 打ち返し・吹っ飛ばしで複数倒した | 倒した数に比例（31 番の知らせ） |
| ジャスト回避 | 少し上がる |

- 時間で 0 へ下がる。ただし、画面内に自機を狙っている敵がいる間は下げない。
- 値は 0〜1 にそろえる（上限で止める）。
- 入力の重みと下がる速さは JSON（`Tuning/Pacing.json`）。

### 4.2 記録と重ね描き

- プレイ中、0.1 秒ごとに緊張度を記録する。プレイの終わりにファイルへ書く（`純度`・日時を一緒に）。
- 段階 1 のウィンドウで、記録した曲線を重ねて描く（複数のプレイを並べて比べられる）。

### 4.3 入力の取り方

- 被弾・撃破・ジャスト回避の知らせは、今ある所（`StagePlayScene` の被弾処理、`SweepDeadEntities`、ジャスト回避の成立）から取る。**取る所の配線はこの設計書のチャットが行う**。ほかの設計書のチャットはこのための作業をしなくてよい。
- 31 番の打ち返し・吹っ飛ばしの「何体倒したか」は、31 番が出す知らせを受け取る（31 番の部品ができてから配線する）。

## 5. 大きな山と解放の印（作り手が置く）

- 手順は 29 番 §4.4：①解放の場所を先に決める ②山はその直前 ③山は後ろほど高く、一番高い山は最後の解放の直前 ④区間の中は起承転結 ⑤細かい波は Director。
- 置き場所は新しい JSON（例：`Resources/Json/Pacing/stage1_pacing.json`）。**`stage1.json`（Wave）とは別のファイル**にして、32 番の配置作業とぶつからないようにする。

```json
{
  "releases": [ { "sec": 51.0, "untilSec": 72.0, "label": "雲抜け" },
                { "sec": 117.0, "untilSec": 123.0, "label": "滝から谷へ" } ],
  "peaks":    [ { "sec": 48.0, "height": 0.6 }, { "sec": 113.0, "height": 0.8 },
                { "sec": 172.0, "height": 1.0 } ],
  "hook":     { "sec": 6.0, "height": 0.4 }
}
```

- この印から**目標の曲線**を作る（山の高さへ向かって上がり、解放の区間は低く保つ）。段階 1 のウィンドウで描く。
- このステージの目安（29 番 §4.4）：雲に入る直前に山 → 急降下で解放 → 滝の縁に山 → 谷への落下で解放 → 谷で一番高い山 → 着陸してボス戦。

## 6. 段階 3：Director

### 6.1 段階の回し方（L4D と同じ形）

| 段階 | 中身 | 移るとき |
|---|---|---|
| Build Up | 目標の曲線まで、敵を出して緊張度を上げる | 緊張度が目標の山を越えた |
| Sustain Peak | そのまま少し続ける（目安 3〜5 秒） | 時間が来た |
| Peak Fade | 新しく出すのをやめ、今の戦いが終わるのを待つ | 緊張度が下がりきった |
| Relax | 出さない。または楽に倒せる雑魚の群れだけ出す（解放も「手は動いている」でよい） | 時間が来た。または次の山の印に近づいた |

- **解放の印の区間は、Director は必ず Relax**（景色を見せる区間）。
- **作り手が置いた敵（Wave）は Director とは別枠**。L4D でボスが Director の対象外だったのと同じ。起・承の敵（32 番）、ギミック、中型の敵は Wave に残す。

### 6.2 何を出すか

- 出せる敵の表（種類・重さ・出す場所の決め方）を JSON に持つ。
- **出す場所**：Director が出す敵はスプラインを前もって作れないので、**カメラ基準の位置**（`useCameraOffset` と同じ考え方。画面の外から入ってくる位置）に出す。
- **敵の動きの作り直し**（この設計書の範囲）：Director が出す敵は、スプライン無しで動けるコマンドにする。今ある `WanderInScreenCommand`・`HoverStationCommand`・Rusher の突進を土台に、「画面の外から入って、近くまで寄る」動きを足す。近接が届く距離に来る敵を出せるようにする（31 番 §5）。
- 同時に出ている数の上限を持つ。

### 6.3 純度との分担

- **純度は振幅**（敵の硬さ・攻撃頻度など。34 番）。**Director は周期**（山と解放の位置とテンポ）。純度で山の位置は変えない。
- 純度で目標の山の高さを少し変えるのは「振幅」の範囲なので、34 番の倍率で行う。

## 7. 決めること（ユーザー）

- [x] 緊張度の入力の重み → **撃破重めと被弾重めの両方を作って比べる（2026-12-16 決定）**。重みの組を 2 つ（`killHeavy`・`damageHeavy`）を `Tuning/Pacing.json` に持ち、ImGui で切り替える。記録には使った組の名前を残し、曲線で並べて比べる。
  - 撃破重め：うまく倒しきると休憩が来る。倒すほど次の波が早い（無双のテンポ）。
  - 被弾重め：やられると休ませる（L4D 型）。うまい人ほど敵が出続ける。
- [ ] このステージの山と解放の位置（§5 の例でよいか）
- [ ] 解放の区間に「楽に倒せる群れ」を出すか、敵ゼロにするか（区間ごと）
- [ ] 段階 3（Director）まで作るか、段階 2 で実測を見てから決めるか

## 8. 実装ステップ

| 段 | 中身 | 前提 |
|---|---|---|
| S1 | 段階 1：Pacing ウィンドウ（Wave の密度・区間・今の秒・Seek） | ― |
| S2 | 山と解放の印の JSON と、目標の曲線の表示 | S1 |
| S3 | 段階 2：緊張度の計算（被弾・撃破・ジャスト回避） | ― |
| S4 | 緊張度の記録と重ね描き | S1・S3 |
| S5 | Director の段階の回し方（出すのはまだ仮の敵） | S2・S3 |
| S6 | スプライン無しで動く敵のコマンド（画面の外から入って寄る） | ― |
| S7 | Director が出す敵の表と、出す場所 | S5・S6 |
| S8 | 31 番の打ち返し・吹っ飛ばしの知らせを緊張度に入れる | 31 番 S2 |

### 8.1 進み具合（2026-12-18、段階 1 の子チャット）

| 段 | 状態 | 中身 |
|---|---|---|
| S1 | コードまで・ビルド未確認 | Debug の ImGui ウィンドウ「Pacing」。横軸 0〜`Seek Max`（StagePlay の `seekMaxSec_`）秒。Wave の密度の曲線（エントリごとに出現〜退避の間「数 × 重さ」を足して `smoothSec` でならす。退避の無いエントリは `defaultLifeSec`。運び屋の子は数えず運び屋の重さで見込む）・区間の境界（`StagePlay.json` の `sections` を読むだけ）・今の秒の縦線・クリックで Seek・マウスの秒のツールチップ。描き方は `CurveEditorWidget` と同じく ImDrawList に直接描く。重さの表・ならす幅はウィンドウで変えると `Tuning/Pacing.json` に保存 |
| S2 | コードまで・ビルド未確認 | `Resources/Json/Pacing/stage1_pacing.json`（§5 の形＋`hasHook`・`baseLevel`・`releaseLevel`）。目標の曲線は印を秒の順に線でつなぐ（始め＝baseLevel、つかみ・山＝高さ、解放の区間＝releaseLevel で平ら）。山の高さに `DifficultyProfile::GetPeakHeightScale()` を掛ける。ウィンドウの「山と解放の印」で足す・消す・秒と高さを変え、「印を保存」で書く |
| S3 | コードまで・ビルド未確認 | `TensionMeter`。被弾（HP が前のフレームより減った量 ÷ 最大 HP。`OnPlayerTakeDamage` は直さず、接触ダメージなど全部の経路を拾う）・瀕死（HP 割合 ≤ `lowHpRatio` の間 毎秒）・撃破（近い 1 倍〜遠い `killFarRate` 倍）・ジャスト回避・画面内の敵と敵弾（1 体／1 発につき毎秒）。最後に「出来事」で上がってから `decayDelaySec` 過ぎて、交戦中（画面内の敵 ≥ `engageEnemyCount` か敵弾 ≥ `engageBulletCount`）でなければ `decayPerSec` で下がる。0〜1 で止める。重みの組 `killHeavy`・`damageHeavy` を `Tuning/Pacing.json` の `tension.weightSets` に持ち、ウィンドウのコンボで切り替える（`activeWeightSet` に保存）。谷の障害物は敵に数えない。測るのはレールの間で死亡演出中でない時だけ |
| S4 | コードまで・ビルド未確認 | `TensionRecorder`。0.1 秒（`recordIntervalSec`）ごとに記録し、プレイの区切り（レールの終わり・死亡演出の始まり・シーンを抜ける・重みの組を変えた・ボタン）で `Logs/Pacing/stage1_日時_組.json` に書く（`weightSet`・`purity`・`dateTime`・`startSec`・`seeked`・`samples`）。**置き場はユーザー決定で `Logs/Pacing/`（Git に載せない）**。Seek したら飛んだ先より後を消して `seeked` を立てる。ウィンドウで読んだ記録を色分けして重ね、一覧のチェックで表示を切り替える。今のプレイは白の太線 |
| S6 | コードまで・ビルド未確認 | `Enemy/Commands/OffscreenApproachCommand.h`（新しいファイル。今あるコマンドは直していない）。位置をカメラのローカルで持ち、`startOffset`（画面の外）→ `nearOffset`（近接が届く距離）へ寄り、`holdSec` の間揺れながら予兆（`AttackNotice`）→ 撃つ、の後 `RetreatCommand`。出す口は `RailStagePart::SpawnFreeEnemy`（Director の S7 もこれを使う）。値は `Tuning/Pacing.json` の `freeEnemy`。ウィンドウの「スプライン無しの敵」の「左から出す／右から出す」で試せる（レールの間だけ）。`EnemyCommandFactory`・`EnemyBehavior.json` には足していない（Wave からは使わない） |

**新しいファイル**：`Game/Pacing/`（`PacingPart`・`PacingTrack`・`TensionMeter`・`TensionRecorder`・`PacingWindow`。`PacingWindow.cpp` の中身は `_DEBUG` だけ）、`Game/Enemy/Commands/OffscreenApproachCommand.h`、`Resources/Json/Tuning/Pacing.json`、`Resources/Json/Pacing/stage1_pacing.json`。`CG2_0_1.vcxproj`・`.filters` に行とフィルタ `DirectXGame\Game\Pacing` を足した。

**触った関数（みんなが触るファイル）**
- `StagePlayScene.h`：`#include "Pacing/PacingPart.h"`、メンバ `pacing_`、`SweepDeadEntities()`（消す前に `NotifyPacingKills()`）、新しい private 関数 `NotifyPacingKills`・`GatherPacingInput`・`UpdatePacing` の宣言、public の `OnImGuiPacing`（「Pacing」ウィンドウの中身）。
- `StagePlayScene.cpp`：`Initialize`（`pacing_.Initialize()`）、`Finalize`（`pacing_.FinishRun()`）、`TriggerJustDodge`（`pacing_.OnJustDodge()`）、`Update`（Wave の更新の直後に `UpdatePacing()`）、`Seek`（`pacing_.OnSeek`）、`OnImGuiPacing`（「Pacing」ウィンドウの中身）、新しい関数 4 つ（`TriggerJustDodge` の直後に置いた）。`#include "Frustum.h"`。
- `Game.cpp`：`RegisterGameEditorWindows` に `AddCallbackWindow("Pacing", …)`。最初は StagePlay Tuning の中から `Begin` していたが、Tuning が裏のタブや折りたたみの間は描かれずチカチカしたので独立させた（2026-12-18）。
- `RailStagePart`（33 番の持ち物）：`GetWave`・`IsObstacleWaveEntry`・`SpawnFreeEnemy` を足した。`UpdateWaveAndEnemies` の撃破の記録で、Wave に無い敵（エントリ番号 -1＝`SpawnFreeEnemy` で出した敵）も加点・撃破数に数える。
- `WaveDef.*`・`stage1.json`・`EnemyCommandFactory` は直していない。

**確かめること（実機）**
- 「Pacing」ウィンドウは StagePlay の調整の画面（`OnImGuiTuning`）から開く。調整の画面を閉じていると出ない。
- 密度の曲線で今のステージのスカスカの所が分かるか。`fullScale`（グラフの上）を見やすい値に直す。
- 緊張度が遊んだ感覚と合うか。2 つの組で 1 回ずつ通して、記録を重ねて比べる。交戦中の判定（`engage*`）が厳しすぎ／緩すぎないか。
- 「左から出す」で敵が画面の外から入り、近接が届く所まで寄って撃ち、退避するか。レールの速い所（降下・谷）でも追いつくか。
- → [Backlog.md §5](Backlog.md) へ移した（2026-12-19）：`OffscreenApproachCommand` と `HoverStationCommand` の式の共通化

## 9. 触るファイル

この設計書のチャットが持つ：

- 新しい Pacing のフォルダ（緊張度・Director・曲線のウィンドウ。場所は作る前に確認）
- `Resources/Json/Pacing/**`、`Tuning/Pacing.json`
- スプライン無しで動く新しいコマンド（`Enemy/Commands/` に足す）
- `Game/Wave/WaveDef.*` と `RailStagePart` の出現の所（Director から出すための口だけ）

**`stage1.json` は直さない**（32 番が持つ）。`StagePlayScene` は配線だけ（緊張度の入力を取る所）。新しいファイルは作る前にユーザーに名前と場所を確認する（`Project/CLAUDE.md`）。

## 10. 確認すること（実機）

- 曲線を見て、今のステージのどこがスカスカかが分かるか。
- 緊張度の実測が、遊んだ感覚（「ここは盛り上がった」「ここは退屈」）と合っているか。
- Director を入れたとき、山の後に景色の解放が来る流れになっているか。純度を変えても山の位置が変わらないか。

## 11. 面接・説明資料向け

- 問題：道中の緩急がなく、スカスカ。
- 仕組み：緊張度を数値で持ち、目標の曲線と実測の曲線を重ねて見える化した。山と山の間は緊張度を見て敵を出す Director が作る。純度（難易度）は振幅だけを変え、緩急は作り手が設計する。
- 結果：曲線のスクリーンショット（目標と実測の重ね、純度ごとの比較）。
