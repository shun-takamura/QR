# 33. 道中の密度と緩急（緊張度の曲線と Director）

2026-12-15 作成。[29 番](29_ImprovementRoadmap.md)の優先順位 4。**2026-12-18 S1〜S4・S6 をコードまで、2026-12-20 ビルド・実機 OK（§8.1）。S6 の位置と細かい挙動の調整は S7 で行う。2026-12-20 S5・S7（Director）をコードまで（ビルド未確認、§8.1）。**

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
- [x] このステージの山と解放の位置（§5 の例でよいか）→ **2026-12-20 下の決定に合わせて `stage1_pacing.json` を直した（2026-12-22 ユーザー確認済み）**
  - 山：つかみ 6 秒 0.4／**雲の中の追撃 60 秒 0.6**（48 秒の山はやめた）／113 秒 0.8／172 秒 1.0
  - 敵の量の区間（`zones`）：**51〜60 秒「雲の中の追撃」量 1.5 倍**
  - 解放（`releases`）：**62〜72 秒「雲を抜けて水面を見下ろす」量 0**（51〜72 秒から変更）／117〜123 秒「滝から谷へ」量 0
  - 時刻の根拠は 11 番（降下 51〜69 秒・雲の中 51〜62 秒・Wave を置かない 66〜72 秒）
- [x] 解放の区間 → **2026-12-20 ユーザー決定**
  - **雲抜け（雲の中の降下）は解放ではなくストレスの山場**：周りが雲で閉塞感があるため。カメラが振り返って後ろを見ながら、追ってくる敵を倒す。そのフェーズが終わったらまた下を向き、そのあたりで雲を抜けきる。
  - **解放は雲を抜けた所から**：水面を垂直に見下ろす所から、カメラが水平になるまでは敵を少なく、またはゼロにする。
  - 谷への落下など、ほかの解放の区間も同じ考え方（印の JSON で区間ごとに敵の量を決める）。
  - 振り返るカメラ（レールのカメラの向きのキー）が今のレールに無い場合は、作る担当を統括チャットに知らせる（この設計書は敵の出し方を持つ）。
  - **→ 統括チャットへの依頼（2026-12-20、S5・S7 のチャット）**：振り返るカメラは**今のレールに無い**。`RailStagePart` に向きのキー（`camera.rotKeys`：t・オイラー角・緩急カーブ）の仕組みはあるが、`Tuning/StagePlay.json` の `rotKeys` は空で、今はスプラインの向き＋見下ろし角（`lowPitch`）で動いている。雲の中（51〜60 秒ごろ）に「後ろを振り返る → 下を向き直して 62 秒ごろ雲を抜けきる」向きを付ける担当を決めてほしい（`rotKeys` は 1 つでも入れると全体がキーの向きになるので、区間だけ足せる形にするかも含めて）。Director の敵はカメラのローカル座標で出る（`OffscreenApproachCommand`）ので、カメラが振り返れば「後ろから追ってくる敵」はそのまま画面に入る。敵の側の作業は要らない。
- [x] 段階 3（Director）→ **今作る（2026-12-20 ユーザー決定）**。出す敵は画面の外から寄ってくる雑魚（S6）とドローン・ホバーから始める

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
| S1 | ビルド・実機 OK（2026-12-20） | Debug の ImGui ウィンドウ「Pacing」。横軸 0〜`Seek Max`（StagePlay の `seekMaxSec_`）秒。Wave の密度の曲線（エントリごとに出現〜退避の間「数 × 重さ」を足して `smoothSec` でならす。退避の無いエントリは `defaultLifeSec`。運び屋の子は数えず運び屋の重さで見込む）・区間の境界（`StagePlay.json` の `sections` を読むだけ）・今の秒の縦線・クリックで Seek・マウスの秒のツールチップ。描き方は `CurveEditorWidget` と同じく ImDrawList に直接描く。重さの表・ならす幅はウィンドウで変えると `Tuning/Pacing.json` に保存 |
| S2 | ビルド・実機 OK（2026-12-20） | `Resources/Json/Pacing/stage1_pacing.json`（§5 の形＋`hasHook`・`baseLevel`・`releaseLevel`）。目標の曲線は印を秒の順に線でつなぐ（始め＝baseLevel、つかみ・山＝高さ、解放の区間＝releaseLevel で平ら）。山の高さに `DifficultyProfile::GetPeakHeightScale()` を掛ける。ウィンドウの「山と解放の印」で足す・消す・秒と高さを変え、「印を保存」で書く |
| S3 | ビルド・実機 OK（2026-12-20） | `TensionMeter`。被弾（HP が前のフレームより減った量 ÷ 最大 HP。`OnPlayerTakeDamage` は直さず、接触ダメージなど全部の経路を拾う）・瀕死（HP 割合 ≤ `lowHpRatio` の間 毎秒）・撃破（近い 1 倍〜遠い `killFarRate` 倍）・ジャスト回避・画面内の敵と敵弾（1 体／1 発につき毎秒）。最後に「出来事」で上がってから `decayDelaySec` 過ぎて、交戦中（画面内の敵 ≥ `engageEnemyCount` か敵弾 ≥ `engageBulletCount`）でなければ `decayPerSec` で下がる。0〜1 で止める。重みの組 `killHeavy`・`damageHeavy` を `Tuning/Pacing.json` の `tension.weightSets` に持ち、ウィンドウのコンボで切り替える（`activeWeightSet` に保存）。谷の障害物は敵に数えない。測るのはレールの間で死亡演出中でない時だけ |
| S4 | ビルド・実機 OK（2026-12-20） | `TensionRecorder`。0.1 秒（`recordIntervalSec`）ごとに記録し、プレイの区切り（レールの終わり・死亡演出の始まり・シーンを抜ける・重みの組を変えた・ボタン）で `Logs/Pacing/stage1_日時_組.json` に書く（`weightSet`・`purity`・`dateTime`・`startSec`・`seeked`・`samples`）。**置き場はユーザー決定で `Logs/Pacing/`（Git に載せない）**。Seek したら飛んだ先より後を消して `seeked` を立てる。ウィンドウで読んだ記録を色分けして重ね、一覧のチェックで表示を切り替える。今のプレイは白の太線 |
| S5 | コードまで（2026-12-20、ビルド未確認） | `Game/Pacing/PacingDirector`（新しいファイル）。段階 Build Up → Sustain Peak → Peak Fade → Relax。目標＝印の線（`PacingTrack::SampleTarget`、山の高さに `GetPeakHeightScale()`）。Build Up：緊張度が「目標 − `reachMargin`」を越えるまで `spawnIntervalSec` ごとに 1 体（上限 `maxAlive`）→ Sustain Peak：`sustainSec` の間、間隔 × `sustainIntervalRate` で出し続ける → Peak Fade：出さず、緊張度が「目標 × `fadeRatio`」まで下がるか `fadeMaxSec` で → Relax：出さず `relaxSec`、または次の山まで `peakLeadSec` を切ったら Build Up。**解放の区間は必ず Relax**（`releases[].enemyRate` が 0 より大きい時だけ楽な群れをその割合で出す）。解放以外は `zones[].enemyRate` で出す間隔と上限を倍率で変える。数えるのは Wave に無い敵（エントリ番号が負）だけで、Wave の敵は数えない・変えない。Seek で Build Up からやり直し。Pacing ウィンドウ「Director（S5・S7）」：ON/OFF（`director.enabled`、OFF の間は出さず段階も進めない）・段階（色）・目標と緊張度・出した数／生きている数／上限・区間の名前と量の倍率・段階の値。タイムラインの一番下に段階の帯、そのすぐ上に出した秒の印（「Director」のチェックで表示）。印の編集に `zones` と解放の `enemyRate` を足した |
| S7 | コードまで（2026-12-20、ビルド未確認） | 敵の表は `Tuning/Pacing.json` の `director.enemies`（`name`・`prefab`・`weight` くじの割合・`mirrorRandom` 左右どちらからも・`jitter` 出す所と止まる所のばらつき ±m・`approach`＝`OffscreenApproachParams`）。最初の 2 種：**ドローン**（`drone`、出す所 (−28, 6, 40) → 止まる所 (−4, 0, 16)、4 秒留まって 2.5 秒ごとに撃つ）・**ホバー**（`HoverEnemy`、割合 0.5、(−34, 12, 60) → (−9, 4, 30)、6 秒留まって 2 秒ごと）。止まる所・出す所の奥行きは `minNearDepth`（14m）より手前にしない（自機はカメラの z=12）。出す口は `RailStagePart::SpawnFreeEnemy` のまま（射撃の間隔に純度の倍率が掛かる）。**ドロップは無し**（今のまま。無双寄りで数が多く、落とすと素材が増えすぎるため。必要になったら決め直す）。S6 のテストの `freeEnemy` の値は残した（Director とは別） |
| S6 | ビルド・実機 OK（2026-12-20）。位置と細かい挙動（`freeEnemy` の値）は仮で、S7 で出す場所と一緒に詰める | `Enemy/Commands/OffscreenApproachCommand.h`（新しいファイル。今あるコマンドは直していない）。位置をカメラのローカルで持ち、`startOffset`（画面の外）→ `nearOffset`（近接が届く距離）へ寄り、`holdSec` の間揺れながら予兆（`AttackNotice`）→ 撃つ、の後 `RetreatCommand`。出す口は `RailStagePart::SpawnFreeEnemy`（Director の S7 もこれを使う）。値は `Tuning/Pacing.json` の `freeEnemy`。ウィンドウの「スプライン無しの敵」の「左から出す／右から出す」で試せる（レールの間だけ）。`EnemyCommandFactory`・`EnemyBehavior.json` には足していない（Wave からは使わない） |

**新しいファイル**：`Game/Pacing/`（`PacingPart`・`PacingTrack`・`TensionMeter`・`TensionRecorder`・`PacingWindow`。`PacingWindow.cpp` の中身は `_DEBUG` だけ）、`Game/Enemy/Commands/OffscreenApproachCommand.h`、`Resources/Json/Tuning/Pacing.json`、`Resources/Json/Pacing/stage1_pacing.json`。`CG2_0_1.vcxproj`・`.filters` に行とフィルタ `DirectXGame\Game\Pacing` を足した。

**触った関数（みんなが触るファイル）**
- `StagePlayScene.h`：`#include "Pacing/PacingPart.h"`、メンバ `pacing_`、`SweepDeadEntities()`（消す前に `NotifyPacingKills()`）、新しい private 関数 `NotifyPacingKills`・`GatherPacingInput`・`UpdatePacing` の宣言、public の `OnImGuiPacing`（「Pacing」ウィンドウの中身）。
- `StagePlayScene.cpp`：`Initialize`（`pacing_.Initialize()`）、`Finalize`（`pacing_.FinishRun()`）、`TriggerJustDodge`（`pacing_.OnJustDodge()`）、`Update`（Wave の更新の直後に `UpdatePacing()`）、`Seek`（`pacing_.OnSeek`）、`OnImGuiPacing`（「Pacing」ウィンドウの中身）、新しい関数 4 つ（`TriggerJustDodge` の直後に置いた）。`#include "Frustum.h"`。
- `Game.cpp`：`RegisterGameEditorWindows` に `AddCallbackWindow("Pacing", …)`。最初は StagePlay Tuning の中から `Begin` していたが、Tuning が裏のタブや折りたたみの間は描かれずチカチカしたので独立させた（2026-12-18）。
- 記録の表示（2026-12-20）：記録がたまるとグラフが見づらく、一覧が上の方で他の項目を押し下げたので、`Pacing.json` の `visibleRecordCount`（既定 3）件だけ新しい方から表示（書くたびに古い物は隠す・`TensionRecorder::ShowNewestOnly`/`HideAll`）。一覧は一番下の閉じた見出し「記録（S4）」の中の高さ固定のスクロール枠（`PacingPart::DrawRecordSection`）。線の色は表示中の記録だけで順に振る。
- `RailStagePart`（33 番の持ち物）：`GetWave`・`IsObstacleWaveEntry`・`SpawnFreeEnemy` を足した。`UpdateWaveAndEnemies` の撃破の記録で、Wave に無い敵（エントリ番号 -1＝`SpawnFreeEnemy` で出した敵）も加点・撃破数に数える。
- `WaveDef.*`・`stage1.json`・`EnemyCommandFactory` は直していない。

**S5・S7 で触った物（2026-12-20）**
- 新しいファイル：`Game/Pacing/PacingDirector.h`・`.cpp`。`CG2_0_1.vcxproj` に `<ClCompile Include="DirectXGame\Game\Pacing\PacingDirector.cpp" />`・`<ClInclude Include="DirectXGame\Game\Pacing\PacingDirector.h" />`、`.filters` に同じ 2 つ（フィルタ `DirectXGame\Game\Pacing`）を足した。
- `PacingTrack`：`PacingRelease::enemyRate`・新しい `PacingZone`・`PacingMarkers::zones`、関数 `SampleTarget`・`FindRelease`・`FindZone`・`FindNextPeakSec`。
- `PacingPart`：`PacingTuning::director`（`director` 欄）、`PacingFrame` に `peakScale`・`directorAlive`・`spawnFreeEnemy`、メンバ `director_`、`GetDirectorPhase`。`Update`（記録を始める時に `director_.Reset`、緊張度の後に `director_.Update`）・`OnSeek`・`OnImGui`（「Director」のチェック・見出し）、新しい `DrawDirectorSection`・`DrawDirectorEnemyTable`。
- `PacingWindow`：`PacingTimelineView` に `spawnSecs`・`phaseLog`、`DrawTimeline`（凡例・段階の帯・出した印・`zones` の塗り）、`DrawMarkerEditor`（解放の `enemyRate`・`zones` の編集）、新しい `PhaseColor`。
- `StagePlayScene.cpp`：`UpdatePacing` だけ（`peakScale`・Wave に無い敵の生きている数・`SpawnFreeEnemy` を呼ぶ関数を渡す）。`.h` は直していない。
- JSON：`Tuning/Pacing.json` に `director` 欄、`Pacing/stage1_pacing.json` を §7 の決定に合わせて直した（`zones` を足した）。
- `RailStagePart`・`OffscreenApproachCommand.h`・`WaveDef.*` は直していない。

**確かめること（S5・S7、実機）**
- ビルドが通るか（/W4・警告をエラー）。
- Pacing ウィンドウの段階の帯が Build Up → Sustain → Fade → Relax と回り、山の前で敵が増え、62〜72 秒・117〜123 秒は出ないか。
- 純度を I と IX で比べて、山の位置は同じで、出る数（山の高さ）だけ変わるか。
- ドローン・ホバーの出す所と止まる所が画面の外から入って見やすいか。速い所（降下・谷）で追いつくか。
- `spawnIntervalSec`・`maxAlive`・`fadeRatio` などは仮の値。緊張度の重みの組（撃破重め・被弾重め）で回り方がどう変わるかも見る。
- Wave に無い敵を数えるので、S6 のテストで出した敵も上限に数える。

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
