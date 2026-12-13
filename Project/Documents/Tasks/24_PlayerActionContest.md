# 24. プレイヤーアクション（近接コンボと溜め攻撃）

要素別コンテスト「プレイヤーアクション」向け。プレイヤーが取れるアクションのバリエーションとアニメーション。

**状態**：2026-11-26 設計を決めた。§6 の 1〜3 はビルド・実機 OK。2026-11-27 技ごとのプレハブ（§6.1）を作成。2026-11-28 アニメ（§6 の 5）を B1〜B4・Y1〜Y4・溜め 2 種（B4 から／Y4 から）まで入れ、Y の技のための仕組み（§8）を足した。§8 のコードは**ビルド・実機未確認**。同日、Y+B の単独の溜めを**強化**に変え（§9）、近接中の移動と向きの決まり（§8.2）・ジャスト回避後の近接（§8.3）を変えた（**ビルド・実機未確認**）。

---

## 0. 決まったこと（2026-11-26 ユーザー決定）

| 項目 | 決定 |
|---|---|
| 強（Y）の扱い | **B/Y どちらでも段が進む**。1〜4 段目のどこでも B か Y を選べ、押した順番（例 `BBYB`）で技が決まる。Y から始めても 4 段続く |
| Y+B の溜め攻撃 | **単独・B4 段目から・Y4 段目から の 3 種類**（4 段目が B か Y かで派生を分ける） |
| 溜め方 | **押している間に 1→2→3 段と上がる**。離した時の段階で放つ。最大まで溜めたら自動で放つ |
| 使う場面 | **STG とボス戦の両方**（ボス戦は今までどおり判定を小さくする） |

---

## 1. コンボの進み方

技の探し方は 2 段構え。
1. 押した順番そのもの（`BBY` など）が `routes` にあれば、その技を出す（特別なルート）
2. 無ければ「押したボタン × 何段目か」の基本技（B1〜B4 / Y1〜Y4 の 8 つ）を出す

→ 最初は基本技 8 つだけで 16 通りのルートが全部動く。見せたいルートだけ後から足す。

- 4 段目の次に単発を押すと 1 段目から（今と同じ）。
- 次の入力を待つ時間（プレハブの `comboWindow`）を過ぎると 1 段目に戻る。
- **先行入力**：スキの終わり際（`inputBuffer` 秒）に押した入力を覚えておき、スキが明けたら出す。

## 2. Y+B の溜め攻撃

### 2.1 同時押しの見分け方
- Y か B を押したら、**すぐ普通の攻撃の準備を始める**（待ち時間を入れない）。
- 攻撃の判定が出る前、かつ押してから `chordWindow` 秒以内にもう片方が押されたら、その攻撃を取り消して溜めに入る（取り消した段は数えない）。
- スキの間に Y と B の両方が先行入力されたら、スキ明けに溜めに入る。（2026-11-28：受付の中で両方押していれば、押した時間の差は問わない。ただし**スキが明けて技が決まるフレームに両方押していなければ溜めにしない**＝間違えて Y+B になってすぐ離した時は普通の段。`chordWindow` は判定が出る前の取り消しだけに使う）
- 段を出した後、スキが明けた瞬間に Y と B を両方押し続けていても溜めに入る（受付より早く押してしまっても、押し続ければ溜めになる。溜めを放った後は数えない）。

### 2.2 どの溜め攻撃になるか

| 出した時 | 溜め攻撃（JSON のキー） |
|---|---|
| コンボ外・1〜3 段目の途中 | 単独 `solo`（攻撃ではなく強化。§9） |
| 4 段目が B → その後のスキ・次の入力を待つ間に Y+B | B4 段目から `afterB4` |
| 4 段目が Y → 同じく | Y4 段目から `afterY4` |

### 2.3 溜め方
- 段階ごとに「上がるまでの時間 `holdTime`・技（判定のプレハブ）・威力の倍率・ゲージ・アニメ」を持つ。3 種類 × 3 段階。
- Y か B のどちらかを離した時の段階で放つ。最後の段階に着いたら自動で放つ。
- 溜めている間は他の行動（射撃・回避・近接）を禁止する（近接攻撃中と同じ扱い）。
- 溜め攻撃を放ったらコンボは 1 段目に戻る。

## 3. データ

`Resources/Json/Tuning/MeleeCombo.json`（調整値は Tuning にまとめる流儀に合わせた）。

```
inputBuffer / chordWindow / clipFade   … 先行入力の時間・同時押しとみなす時間・アニメのフェード
base.B[1..4] / base.Y[1..4]            … 基本技 { prefab, damageScale, gaugeGain, clip, clipSpeed }
routes["BBY"] など                     … 特別なルート（中身は同じ形）
charge.solo / afterB4 / afterY4        … { holdClip, levels[1..3] { holdTime, 技 } }
```

- **判定の形と時間**（出るまで・当たっている間・スキ・次を待つ時間）は今までどおりプレハブの `MeleeParams`。
- **威力の倍率**は JSON 側。攻撃力 × `damageScale` を `SpawnPlayerMelee` に渡す（エンジン側は変えない）。1 つのプレハブを威力違いで使い回せる。
- 必殺技ゲージの増え方 `gaugeGain` も技ごと（遅れて当てた時の倍率 `meleeLateRate` は StagePlay.json のまま）。
- `player.json` の `melee_w1〜4 / melee_strong` は使わなくなる（技の表に置き換え）。

## 4. アニメーション
- 技ごとに `clip`（.anim のパス）と `clipSpeed`。技を出す時に `PlayAnimation(clip, clipFade)` と `SetPlaybackSpeed(clipSpeed)` で再生。
- `clip` が空の間は今の姿勢のまま → **アニメが届く前でもコンボの作りは全部確かめられる**。
- 攻撃・溜めが終わったら `ApplyPlayerPose`（ボス戦は Stand、STG は飛ぶ姿勢）へ戻す。
- 溜めている間は `holdClip`（空なら何もしない）。

## 5. クラスの分け方

| ファイル | 役割 |
|---|---|
| `Game/Scene/Melee/MeleeComboPart.{h,cpp}` | 入力の読み取り・ルートをたどる・溜め・先行入力・アニメの指示。技の表（`MeleeComboTable`）の読み書きと ImGui も持つ |
| `Game/Scene/Melee/IMeleeComboHost.h` | シーンに頼む窓口：判定を出す／クリップを再生する／姿勢を戻す／攻撃したことを知らせる |

- `StagePlayScene` の `UpdateMeleeCombo` / `SpawnPendingMelee` と近接のタイマー類は Part へ移す。
- 分身カウンターの近接（上＝Y4 からの溜め、右＝B4 からの溜めの最後の段階を 1 発）は `MeleeComboPart::StartChargeAttack` を呼ぶ（§8.3）。
- 近接が届くかの表示は基本技 B1 のプレハブで判定する。

## 6. 作る順番

| # | 内容 | 状態 |
|---|---|---|
| 1 | Part に切り出す（動きは今と同じ） | 2026-11-26 ビルド・実機 OK |
| 2 | 表をたどる処理と先行入力 | 2026-11-26 ビルド・実機 OK |
| 3 | 同時押しと溜め 3 種類 | 2026-11-26 ビルド・実機 OK |
| 4 | 技ごとの仮のプレハブ（§6.1）で見分けと威力違いを確かめる | 2026-11-27 プレハブ作成・実機未確認 |
| 5 | アニメを差し込む（クリップの手配は 8 番 §2.2、作り方は 25 番） | 2026-11-28 B1〜B4・Y1〜Y4・溜め（B4 から／Y4 から）・強化（単独の溜め）を cook・MeleeCombo.json に入れた（実機未確認） |

1〜4 はアニメが無くても実機で確認できる。

### 6.1 技ごとのプレハブ（2026-11-27）
アニメを付けると判定の時間（出るまで・当たっている間・スキ）を技ごとに合わせることになり、それを持つのはプレハブなので、技ごとに分けた。
数値は見分け用の仮。実機で見ながら Inspector の「Save as Prefab」か JSON で直す。

| プレハブ | 元 | 大きさ | 色 | 出るまで / 当たる / スキ / 次を待つ [秒] |
|---|---|---|---|---|
| `PlayerMeleeB1` | TemporaryPlayerMelee | 2.2 | 青 | 0.08 / 0.18 / 0 / 0.5 |
| `PlayerMeleeB2` | 〃 | 2.4 | 青 | 0.08 / 0.18 / 0 / 0.5 |
| `PlayerMeleeB3` | 〃 | 2.6 | 水色 | 0.10 / 0.20 / 0.05 / 0.5 |
| `PlayerMeleeB4` | 〃 | 3.2 | 明るい水色 | 0.15 / 0.25 / 0.25 / 0.6 |
| `PlayerMeleeY1` | PlayerMeleeStrong | 2.6 | 赤 | 0.30 / 0.30 / 0.20 / 0.5 |
| `PlayerMeleeY2` | 〃 | 2.8 | 赤 | 0.30 / 0.30 / 0.20 / 0.5 |
| `PlayerMeleeY3` | 〃 | 3.0 | 橙寄りの赤 | 0.35 / 0.30 / 0.25 / 0.5 |
| `PlayerMeleeY4` | 〃 | 3.6 | 濃い赤 | 0.50 / 0.40 / 0.40 / 0.6 |
| `PlayerMeleeChargeSolo` | 〃 | 4.0 | 白 | 0.10 / 0.35 / 0.50 / 0.3 |
| `PlayerMeleeChargeAfterB4` | 〃 | 4.8 | 水色 | 〃 |
| `PlayerMeleeChargeAfterY4` | 〃 | 5.5 | 赤紫 | 〃 |

- 溜めの段階 1〜3 は種類ごとに 1 つのプレハブを共有し、威力は表の `damageScale` で分ける（段階ごとにアニメが変わるならその時に分ける）。
- 特別なルート（`routes`）用のプレハブは、ルートを決めた時に作る。
- 元の `TemporaryPlayerMelee` / `PlayerMeleeStrong` は残す（表が読めない時の既定値・分身用ほか）。

## 7. 気を付けること
- 元の Y（`PlayerMeleeStrong`）は出るまで 0.75 秒と長く、途中に挟むと重いので、Y1〜Y3 は 0.3〜0.35 秒にした（§6.1）。
- B の出るまでの時間（B1/B2 は 0.08 秒）より `chordWindow` を長くすると、B から同時押しの溜めに入れなくなる（判定が先に出る）。
- 近接の当たった時の手応え（ヒットストップ・揺れ・ヒットのエフェクト）はまだ無い。コンボの見栄えに効くので、5 の後に検討する。

## 8. Y の技のための仕組み（2026-11-28）

Y1〜Y4（ユーザーのスケッチ）のために足した。技ごとに `MeleeCombo.json` に書く（書かなければ今までどおり）。**ビルド・実機未確認**。

| 項目 | 中身 |
|---|---|
| `hits` | 2 回目以降の判定 `{ time, prefab, damageScale }`。`time` は技の始まりからの秒。1 回目は今までどおりプレハブの startup で出る。2 回目以降のプレハブの startup は使わない（当たっている間だけ使う）。技全体の長さは主のプレハブの startup＋当たっている間＋スキなので、最後の判定まで収める |
| `motions` | 攻撃中の移動 `{ start, end, mode, speed }`。`forward`／`back`＝向いている方（反対）へ自動で進む [m/秒]・向きは変えない（ボス戦だけ。STG は奥へ進めないので振りだけ）、`free`＝スティックで自由に動ける（攻撃中でも遅くしない。`speed` はいつもの移動の倍率） |
| `guard` | 前方ガード `{ start, end, angle }`。正面から左右 `angle` 度の内側から来た攻撃は受けない（弾は消す。ビームシールドなら光る。音はまだ無い） |

- コード：`MeleeComboPart`（`GetCurrentMotion` / `IsGuarding`、2 回目以降の判定は `UpdateMoveTimeline`）、`StagePlayScene`（ボス戦・STG の移動、被弾のガード）、`BossStagePart::GetPlayerMoveSpeed`。
- 同時押しで溜めへ取り消せるのは、今までどおり 1 回目の判定が出る前まで。2 回目以降の判定は、取り消せる間（`chordWindow`）だけ待ち、1 回目より前に出してもよい（Y1 の突進中の判定）。

### 8.1 Y1〜Y4 の中身

| 技 | 振り | 判定 | 移動・ガード |
|---|---|---|---|
| Y1 | 盾を構えて突進 → 突き | 0.45 秒（`PlayerMeleeY1`） | 0.05〜0.4 秒 前へ 14 m/秒、ガード 0〜0.45 秒・70°。突進中も 0.05 秒から 0.35 秒間 弱い判定（`PlayerMeleeY1Rush`・×0.4） |
| Y2 | 構え → 左足を踏み込み、左足を軸に右回りで止まらず 2 回転 → 右足が前 | 0.4 秒 弱い全方位（`PlayerMeleeY2Spin1`）・0.9 秒 強い全方位（`PlayerMeleeY2`） | 0〜0.7 秒 自由（向きを決められるよう 1 回転目は遅め） |
| Y3 | 0.7 秒かけて跳んで飛び込み → X 字に 2 連 | 0.75 秒（`PlayerMeleeY3`）・0.9 秒（`PlayerMeleeY3Slash2`） | 0〜0.7 秒 前へ 9 m/秒 |
| Y4 | ① 左足を軸に右回りの回転斬り → ② 右上→左下（上体を起こしながら下がる）→ ③ 左上→右下（右足を大きく引いて後退） | 0.4 秒 全方位（`PlayerMeleeY4`）・0.6 秒（`PlayerMeleeY4Slash2`）・0.8 秒（`PlayerMeleeY4Slash3`） | 0〜0.5 秒 自由、0.5〜0.75 秒 後ろへ 8 m/秒 |

- 溜め攻撃：Y4 から＝浮き上がりながら腕を真横から頭上へ（手のひらを上）→ 両手で後ろへ大きく振りかぶって振り下ろす（`PlayerMeleeChargeAfterY4` の startup は振りかぶりのため 0.25 秒に延ばした）。B4 から＝少し浮いて前へ突き出して溜め（左手は肩ごと後ろ）→ 撃って右腕が反動で右横から後ろへ回る。
- 数値はアニメに合わせた最初の値。実機で見ながら直す。

### 8.2 近接中の移動と向き（2026-11-28 ユーザー：攻撃しながらスライドしている）
- 近接の発生〜スキ・溜めの間は、技の `motions` の区間（突進・回転・後退）のほかは**止まる**（ボス戦・STG とも）。射撃中に遅くなる `attackMoveSpeedScale` は射撃だけに残る。
- 向きは技が始まった時の向きのまま。変えられるのは `free` の区間（Y2・Y4 の回転）だけ。
- ボス戦は、技が始まった瞬間にスティックが倒れていればその方へすぐ向き直る（`StagePlayScene::OnComboAttackStarted`）。判定を出す向きもここで決め、2 回目以降の判定も同じ向き。前は照準（カメラの中央）の方へ出ていた。STG とジャスト回避の派生は始まった時の `ComputeAimBasis`。

### 8.3 ジャスト回避後の近接（2026-11-28 ユーザー：時間が長くテンポが悪い）
- 4 段の自動連撃をやめ、上＝Y4 からの溜め・右＝B4 からの溜めの**最後の段階を 1 発**放つ（`MeleeComboPart::StartChargeAttack`）。溜めのクリップを `autoChargeTime` かけて最後の段階まで流してから放つ。2026-11-30 ユーザー：0.3 秒（×4 の速さ）では溜めが短いので、普段と同じ 1.2 秒（等倍）でフルに流す。
- 終わり：技のクリップが待機の姿勢へ戻り始める所（技の `poseReturnTime`。Y4 から＝1.0 秒・B4 から＝0.7 秒、放ってから）で時間停止を終えて通常の画面へ戻す（2026-11-30 ユーザー）。前はスキが明けるまで待っていた。
- 向き：派生の間はボスの本体の方へすぐ向き、技を出す時にも向き直る（判定もその向き。`StagePlayScene::CounterTargetYaw`）。前は回避した攻撃の持ち主へゆっくり向いていて、ボスを向かずに出ることがあった。

## 9. Y+B の強化（単独の溜め。2026-11-28 ユーザー決定）

- **考え方**：使わなくてもクリアできる。上手い人が敵の後隙に差し込むと速くクリアできる、上達で使えるようになる強さ。強化の使用を強制しない（強くしすぎてそれ前提の調整にしない）。遊んでもらってから直す。
- **出し方**：コンボ外・1〜3 段目の途中で Y+B を溜める。離した段階（3 段階目は自動）の強化が掛かる。攻撃は出さない。
- **強化中にもう一度溜める**：高い段階で放つと段階が上がり、続く時間の差分だけ延びる（1→2 で +3 秒）。低い・同じ段階なら変わらない。大きな隙に 1 段階のまま溜めて 2、3 と上げるテクニック用。3 段階の間は溜めに入れない。
- **切れた後 5 秒**は溜めに入れない（`lockout`）。入れない間の Y+B は普通の段。

| 段階 | 攻撃力（射撃・近接・支援） | 移動の速さ | ジャスト回避の受付 | 続く時間 |
|---|---|---|---|---|
| 1 | ×1.1 | ×1.075 | +0.05 秒 | 15 秒 |
| 2 | ×1.15 | ×1.09 | +0.05 秒 | 18 秒 |
| 3 | ×1.175 | ×1.1 | +0.05 秒 | 20 秒 |

- 溜まる時間は `charge.solo.levels[].holdTime`（0 / 0.6 / 1.2 秒）。強化の数値・切れた後の待ち・かける時の行動禁止 `releaseLock`（0.85 秒）・刃の色は `MeleeCombo.json` の `buff`（ImGui の「Buff」）。
- 見た目：強化中はビームの刃を赤く（`buff.bladeCoreColor / bladeEdgeColor`）。**刃の軌跡**（エフェクト、強化中でなくても出す）は後で作る：通常＝刃の色より少し明度を下げた濃い色、強化中＝赤く戦闘的な色。
- アニメ：溜め＝刃を顔の前に縦に立て、左手をかざして少しずつ深く構える（`MeleeChargeHoldSolo`）。かける時＝両腕を太ももの横へゆっくり振り払う（`MeleeChargeSolo`、0.85 秒）。
- コード：`MeleeComboPart`（`ReleaseBuff` / `UpdateBuff` / `CanCharge`、`GetBuff*`）、`StagePlayScene`（`ScaledPlayerAttack`・移動の倍率・ジャスト回避の受付・刃の色）。

## 10. RT+Y+B の大技（2026-11-28 ユーザー決定。**ビルド・実機未確認**）
- 動き（`MeleeChargeHoldBurst`＝両手で銃を正面へ構えて溜める／`MeleeBurst`＝放つ）：0.05 秒に正面へ爆発 → 反動で右回り、左足を軸に 1 回転（刃は斜めの面：右上で高く、左で低い）→ 0.65 秒に右の後ろ下まで振り切る。回る速さは「爆発直後に速く右上へ → 右上で少しゆっくり → 振り下ろしながら速く」。
- **入力**：銃のチャージが 1 段階以上ある時に RT を押すと、射撃を `chordWindow`（0.06 秒）だけ待ち、その間に Y+B がそろえば大技（`StagePlayScene::UpdateShooting` の `fireChordTimer_`）。Y+B を先に押した時は、強化の溜めに入ってすぐ（`chordWindow` 以内）に RT を押せば大技に変わる。コンボの外・次の入力を待つ間から出せる（攻撃中の割り込みは無し）。
- **威力**：押している長さで 3 段階（`charge.burst.levels`、0 / 0.6 / 1.2 秒・1.2 秒で自動で放つ）。爆発＝主のプレハブ `PlayerMeleeBurstBlast`（正面）、回転斬り＝`hits` の `PlayerMeleeBurstSpin`（全方位、0.19〜0.65 秒ずっと出ている 1 つの判定）。
- **多段**（2026-11-28 ユーザー）：回転斬りは、同じ相手に当たったらクールタイムが明けるまで当たらず、明けたらまた当たる（相手ごと。後ろへ回り込んだ敵にも当たる）。クールタイムは**実時間**で数え、ヒットストップで止めない（`GameScene::UpdateMelees` の `rehitDeltaTime`＝UI の時間）ので、敵の近くでうまく当て続けるほどヒットストップで延びた分だけ多く当たる。回数の上限は無し（強すぎたら 1 回の威力を下げるか上限を付ける）。
- **クールタイム**：溜めに入った時の銃のチャージで決め、チャージは使い切る（`IMeleeComboHost::ConsumeGunCharge`）。無し＝0.5 秒（1 回）／1 段階＝0.18 秒（ヒットストップ無しで 3 回）／2 段階＝0.09 秒（5〜6 回）（`burstRehitIntervals`）。仕組みは `SpawnPlayerMelee` の `rehitInterval`（0 以下は今までどおり 1 回だけ）。
- **スーパーアーマー**（2026-11-28 ユーザー）：溜め〜振り切りの間（`MeleeComboPart::HasSuperArmor`）は、被弾してもノックバックせず被弾のアニメも出さない（技のクリップを止めない）。ダメージは減らさない。吹き飛ばない代わりに、ボスの体（球の判定＋自機の判定の半径）の外へ水平に押し出す（`StagePlayScene::PushPlayerOutOfBoss`）。
- ヒットストップ・エフェクトは別チャットで作る（当たっているか分かりにくいのはそこで直す）。

## 11. ジャスト回避の分身：次の行動を見せる・攻撃元へ向く（2026-12-01 ユーザー決定。**ビルド・実機未確認**）

ジャスト回避が成立すると出る 4 体の分身（`StagePlayScene` の `jdClones_`）は、前は全員 `Launch` の最後のコマで止まっていた。
これを「その方向を選んだ時の次の行動」のクリップの序盤をスローで見せる形にした（8 番 §2.8 の考え方）。

### 11.1 方向と見せるクリップ

| 分身 | ボタン | 行動 | 分身が見せる序盤（＝本体が鳴らすクリップ） |
|---|---|---|---|
| 上 | Y | Y4 の後の溜め攻撃を最大で 1 発（§8.3） | `MeleeChargeHoldAfterY4`（溜めの構え。`MeleeComboPart::GetAutoChargeHoldClip`） |
| 右 | B | B4 の後の溜め攻撃を最大で 1 発 | `MeleeChargeHoldAfterB4` |
| 下 | 回避 | 追加の回避（スティックの向き） | STG＝`RailDodgeDown`／地上＝`GroundDodgeBack`（向きがまだ決まらないので、分身の置き場所に合わせた物） |
| 左 | 回復 | 小回復 | `heal`（STG＝`HealRail`／地上＝`HealGround`。`railClip`/`groundClip` と同じ選び方） |

- クリップは本体が鳴らすのと同じ物を引く（`StagePlayScene::GetJdCloneClip`）。PlayerAnim/*.json・MeleeCombo.json を差し替えれば分身も変わる。
- 分身は UI の時間（`TimeGroup::UI`）で、クリップの速さ × `justDodge.clonePreviewSpeed`（0.2）で流し、クリップの長さ × `justDodge.clonePreviewEnd[上,右,下,左]`（0.5）のコマで止める。ImGui は StagePlay Tuning の「Just Dodge Clones (24 11)」。
- 重さ：分身は前からスキン付き 4 体で毎フレーム骨を計算していた（止まっていても `ApplyAnimation` が走る）ので、動くクリップにしても増えない見込み。ビルド後に ArcanaProfiler で確かめる（14 番 §4.5）。

### 11.2 選んだ時のつなぎ（ユーザー：全部、分身のコマの続きから）

- 選んだ分身の今のコマ（`GetAnimationTime`）から本体が続ける。`PlayerAnimPart::Trigger`／`PlayMelee` に「始めるコマ」を足した。
- 上・右：選んだ瞬間に本体が溜めの構えを分身のコマから鳴らし（詰め寄り・ワープの間も）、詰め寄り・ワープが終わったら `StartChargeAttack(種類, 段階, 分身が溜めていた時間＋詰め寄りの時間)` で溜めの続きから放つ。溜めの構えには判定が無いので、技の当たりの出る時間はずれない。
- 下：スティックの向きの回避を、分身と同じコマから鳴らす（向きが違えばクリップは替わる）。無敵・ダッシュの長さは今まで通り。
- 左：回復のクリップを分身のコマから。
- 位置：STG は前から選んだ分身の位置へ本体を移している。**ボス戦も回復・回避は分身の位置（地面の上）へ移す**（ユーザー決定）。近接はボスの背後へワープするので移さない。闘技場の外へ出たら次のフレームの地上移動が中へ戻す。
- 詰め寄り・ワープ待ちの間にリトライ・Seek で止めた時は `ResetDodgeState` が近接の姿勢を戻す。

### 11.3 向き

- **ボス戦**：分身は 1 体ずつ、自分の位置からボスの本体（`CounterFocusEntity`）へ毎フレーム水平に向く（`FaceJdCloneToCounterTarget`）。回復・回避を選んだら本体もすぐボスへ向く。スロー中の本体の向き先は、攻撃の持ち主（腕・拳など）からボスの本体にそろえた。
- 優先（`UpdateBossPlayerFacing`）：必殺技 ＞ ジャスト回避の派生中（すぐ向く）＞ ジャスト回避のスロー中（ゆっくり向く）＞ 撃った後・精密射撃（カメラの向き）＞ スティック。射撃の向きよりジャスト回避が上。近接の技はさらに `OnComboAttackStarted` で始まる時にボスへ向き直る。
- **STG**：今のまま（分身も本体も照準の向き。ユーザー決定）。

## 12. テンポと手応え（2026-12-02 ユーザー決定。**ビルド・実機未確認**）

ユーザー：ニーアオートマタのようなハイスピードでスタイリッシュな手触りにしたい。今は全体にテンポが遅く、当たったか・届くかが分かりにくい。
「スタイリッシュさ」を ①手触りが速い ②見て分かる ③決まった時のご褒美 に分けると、足りないのは手応え（ヒットストップ・火花）・届く距離の見た目・動きの軌跡、
余計なのは長い予兆と後スキ・待つ時間（Y の系統は発生 0.45〜0.75 秒・後スキ 0.8 秒前後、溜めは自動で 1.2 秒）。まずテンポと手応えから直す（届く距離＝Y4/B4 の溜めの斬撃・ビーム、ジャスト回避の演出は後）。

### 12.1 テンポ：技ごとの速さ `tempo`
- `MeleeCombo.json` の技ごとに `tempo`（と表全体の `tempo`、掛け算）。1.5 なら技の時間（プレハブの startup・activeDuration・recovery、`hits`・`motions`・`guard`・`poseReturnTime`）を全部 1/1.5、クリップは 1.5 倍速。
  表に書く時刻は tempo 1 の時のまま（`MeleeComboPart` が技の中の時刻を tempo 倍で進める）。自動移動（forward/back）は速さも tempo 倍＝進む距離は同じ。次を待つ時間 `comboWindow` は入力の受付なので縮めない。
- 判定の当たっている時間・本あての時間も縮める（`SpawnComboMelee`／`SpawnPlayerMelee` の `durationScale`）。
- 最初の値：B1〜B4＝1.0（今でも速い）、Y1〜Y4＝1.5、溜め攻撃を放つ所＝1.3、大技（RT+Y+B）＝1.2。ジャスト回避の反撃の溜め `autoChargeTime` 1.2 → 0.35 秒。
- ImGui：StagePlay Tuning → Melee → Combo（Tempo (All)・技ごとの Tempo / Hit Stop）。

### 12.2 手応え：ヒットストップ・カメラの揺れ・火花
- **ヒットストップ**：エンジンの `Scene::RequestHitStop(グループ, 長さ, 倍率)`。`SetTimeScale` の値はそのままで `GetScaledDeltaTime` にだけ掛け算で乗る（ジャスト回避のスロー・必殺技と重ねても戻し忘れが無い）。長さは実時間で数える（`Scene::UpdateHitStop`、`StagePlayScene::Update` の頭）。シーク・リトライで `ClearHitStop`。
- 近接が当たったら（`StagePlayScene::OnPlayerMeleeHit`）自機の時間を `hitStopPlayerScale`（0＝当てた姿勢で止まる）、世界を `hitStopWorldScale`（0.1）に、技の `hitStop` 秒だけ落とす。ジャスト回避の反撃は `counterHitStop`（0.15 秒）以上。
  近接のアニメ・判定・コンボの受付は自機の時間なのでまとめて止まる。多段のクールタイムは前から実時間。エフェクトは Effect の時間なので止まらない。
- 技ごとの `hitStop`：B1〜B3＝0.05、B4＝0.07、Y＝0.08、溜め・大技＝0.12 秒。
- **カメラの揺れ**：強さ＝ヒットストップの長さ × `hitShakePerSecond`（0.6）、長さ＝ヒットストップ＋`hitShakeTail`（0.08 秒）。揺れは実時間で進めるように変えた（前は世界の時間で、ジャスト回避の近接派生で世界を止めると揺れが固まっていた）。
- **火花**：近接のプレハブは振り・当たりのエフェクトが全部空だった。`MeleeHit_Light`（B・Y の各段）／`MeleeHit_Heavy`（溜め・大技）を作り、全部の近接プレハブの `hit` に入れた。どちらも全部の部品を Effect の時間（ヒットストップ中も進む）。
- 設定は `StagePlay.json` の `melee`（hitStopPlayerScale / hitStopWorldScale / counterHitStop / hitShakePerSecond / hitShakeTail）。

### 12.3 刃の軌跡 `BladeTrailRenderer`（エンジン、`GameEngine/Graphics/Effect/`）
- 毎フレーム刃の根元と刃先（`BeamBladeRenderer::GetRootWorld/GetTipWorld`）を記録し、振った面を光る帯で描く。点の間は Catmull-Rom で 4 等分してなめらかに。乗算済み α＋発光 RT（刃と同じ流儀）。
- 刃先の速さで濃さが決まる（`minSpeed` 4 → `fullSpeed` 14 m/秒）ので、振った時だけ出て構え・歩きでは出ない。色は刃の色（新しい所＝縁の色、古い所＝面の色。強化中の赤も付いてくる）。
- 自機の時間で古くなるので、ヒットストップ中は振った弧が止まって残る（ニーアの「止まった斬撃」の絵）。
- 設定は `StagePlay.json` の `melee.bladeTrail`、ImGui は Melee → Blade Trail。シェーダは `Resources/Shaders/Effect/BladeTrail.VS/PS.hlsl`。

### 12.4 次
- 実機で見て tempo・hitStop・軌跡の値を詰める。
- 届く距離：Y4 の溜め（赤黒い衝撃波＋中距離へ飛ぶ紫の斬撃）、B4 の溜め（長めのビーム）。STG 用の中距離の技（投げて戻す系）。
- ジャスト回避の演出（グリッチで消える → 分身が散る → 中心で回避 → 光る → 構え → 2 撃）。§11 の分身の見せ方も合わせて見直す。

## 13. 当たりの見直し（2026-12-02 ユーザー決定。**ビルド・実機未確認**）

ユーザー（§12 を実機で見て）：テンポは良くなった。ただ ①小さい攻撃でも大きい当たりエフェクトが出る ②判定が刃と合っておらず納得感が無い・ボスに密着しても当たらない ③RT+Y+B の多段がずっと当たり続ける。

### 13.1 当たりのエフェクト
- 原因：近接が当たると攻撃側の `hit` に加えて敵側の `hurt`（全部の敵・ボスで射撃用の大きい `Hit_Small`）も出ていた。
- 近接では敵側の `hurt` を出さない（`GameScene::PlayHitEffects` の `playTargetHurt`。射撃は今まで通り）。
- 当たりのエフェクトはプレハブの `hit` で 3 段階：`MeleeHit_Light`＝B1〜B4／`MeleeHit_Medium`（新規）＝Y の各段と 2 回目以降の判定・大技の回転斬り／`MeleeHit_Heavy`＝溜め攻撃・大技の爆発。

### 13.2 ヒットストップの 3 段階（ユーザー指定）
- 長＝溜め攻撃・多段の 1 回目（・ジャスト回避の反撃）、中＝Y の近接・多段の 2 回目以降、短＝B の近接。
- 技の `hitStop` は段階名（"short" / "medium" / "long" / "none"）、長さは `MeleeCombo.json` の `hitStopSeconds`（短 0.06・中 0.1・長 0.16 秒）。ImGui は Combo の「Hit Stop Short/Medium/Long」。
- `OnPlayerMeleeHit` に「この相手に何回目か」（`hitIndex`）を足し、2 回目以降は中にする。§12 の `counterHitStop` はやめて、反撃は長以上。

### 13.3 判定を刃に付ける
- 原因：判定は全部「自機の 4m 前（aim 基準）の球」で刃と無関係。ボス戦は球だけ 0.5 倍で位置は 4m 前のまま。
- プレハブの `melee` に `"follow": "blade"`・`bladeRadius`（0.6）・`bladeReachRail`（STG で刃先より先へ 3.0）・`bladeReachBoss`（0.5）。判定は刃の根元〜刃先＋reach のカプセルで、`GameScene::UpdateMelees` が毎フレーム刃に合わせる（`FitMeleeToBlade`、刃の位置はシーンの `GetMeleeBladeSegment`＝ビームの刃の伸び切った長さ）。カプセルの向きは判定の回転（Rz·Ry·Rx）に合わせて Ry＝0 で決める（回転順の罠）。刃に付けた判定は半透明の球の見た目を消す（振った所は刃の軌跡が見せる）。
- 刃に付ける：B1〜B4・Y1・Y3・Y3Slash2・Y4Slash2・Y4Slash3。球のまま：全方位（Y2・Y2Spin1・Y4 の回転・大技の回転斬りと爆発）、溜めの放出、Y1 の突進（体当たり）。

### 13.4 大技の多段が止まらない
- 原因：回転斬りの多段の間隔（実時間 0.09 秒）がヒットストップ（§12 では 0.12 秒）より短く、止まっている間に次が当たって止まり直す → 判定の寿命（自機の時間）が減らない、の繰り返し。回数の上限もまだ無かった。
- 同じ相手に当たる回数の上限 `burstMaxHits`（5、`MeleeCombo.json`・ImGui の Spin Max Hits）＋ 2 回目以降のヒットストップを中に。

### 13.5 次（ユーザーの案）
- STG の届く距離：Y4 からの溜めのように、近接に遠くまで飛ぶビームの刃（弾の判定）を足す。近くの敵には近接の判定＋飛ぶ刃の両方が当たって高火力、近接の判定は敵の物理弾の反射にも使う。どの技から飛ばすか・STG だけか、は相談してから作る。

## 14. 飛ぶビームの刃（2026-12-02 ユーザー決定。**ビルド・実機未確認**）

ユーザー：STG で近接が届かない。Y4 からの溜めのように遠くまで飛ぶビームの刃を付け、近くの敵には近接の判定＋飛ぶ刃の両方が入って高火力にしたい。**全部の振りから**飛ばす。

- 刃に判定を付けた振り（§13.3 の `"follow": "blade"`＝B1〜B4・Y1・Y3・Y3Slash2・Y4Slash2・Y4Slash3）の判定が出るたびに 1 枚撃つ（`StagePlayScene::SpawnComboMelee` → `FireBladeWave`）。全方位の回転・溜めの放出・突進は振りではないので撃たない。
- 見た目は三日月（プレハブ `PlayerBladeWave`＝Ring の ±60° の弧、外の縁が明るく内側は透ける、加算）。刃の根元から、近接の判定の前（STG は照準・ボス戦は自機の向き）へ飛ぶ。三日月の幅は刃の向き（飛ぶ向きの成分を除いた物）＝縦に振れば縦、横に振れば横の刃。
- 傾きを持たせるため、`GameScene::SpawnPlayerBullet` に `fixedEuler`（向きを固定、`BulletRuntime::fixedRotation`）を足した。オイラー角は判定・見た目と同じ Rz·Ry·Rx で、行が（幅, 飛ぶ向き, 面の法線）になるように解く（回転順の罠）。
- 判定は OBB（半分の大きさ 1.8×1.8×0.4）、貫通・同じ敵には 1 回（penetrateDamageRate を寿命より長く）。当たると `MeleeHit_Light`。
- 設定は `StagePlay.json` の `melee.bladeWave`（prefab・damageScale 0.5・speed 60・distance 40・rail/boss で撃つか）、ImGui は Melee → Blade Wave。
- 物理弾の反射は、敵の物理弾の種類を決める時に一緒にやる（まだ）。Y4 の溜めの紫の斬撃・B4 の溜めのビームも後。
- **2026-12-02 追加（ユーザー）：射撃弾と同じくレティクルに合っている敵へ飛ばす**。向きは刃の根元から `firingTarget_`（射撃と同じ照準の先）、ロック中の敵へは強く寄る（プレハブの strongHomingStrength 6.0、ロックしていない時は寄らない）。ロック中の敵が 40m より遠ければ、その敵まで（＋5m）届くよう寿命を延ばす。三日月の傾きは弾の側でローカル X＝刃の向きを保ったまま、曲がっても毎フレーム進む向きへ合わせる（`SpawnPlayerBullet` の `spanAxis`、`fixedEuler` から置き換え）。
- **2026-12-02 さらに変更（ユーザー）：ホーミングはやめる。射撃弾との違いは「遅い・曲がらない・大きい・威力が高い」**。速さ 60 → 35 m/s、三日月の半径 1.8 → 2.8（判定の OBB も 2.8×2.8×0.5）、威力の倍率 0.5 → 1.5（技の倍率 1 なら通常弾の 1.5 倍）。向きは今まで通りレティクル（`firingTarget_`）。上のロック中の敵へ寄る・寿命を延ばす処理は消した。
- 同日：速さは前の 60 m/s に戻す（ユーザー。通常弾 650 m/s よりは十分遅い）。
- 同日：三日月の見た目と判定の角度がずれていた（ユーザーの画像）。判定は `MakeRotateMatrix(オイラー角)`＝Rz·Ry·Rx、見た目の `PrimitiveMesh` は `MakeAffineMatrix(Transform)`＝Rx·Ry·Rz で回すため、同じオイラー角でも向きが違う（回転順の罠）。見た目には（幅, 飛ぶ向き, 法線）の 3 軸から作ったクォータニオンを `PrimitiveMesh::SetRotateQuaternion` で渡し、判定と同じ行列にした（`GameScene.cpp` の `QuaternionFromRows`）。

## 15. コンボからの溜め攻撃の飛び道具とエフェクト（2026-12-02 ユーザー決定。**ビルド・実機未確認**）

ユーザー（参考：モンハンの強溜め斬り・自作の参考動画）：
- Y4 からの溜め：**近接の判定の位置に赤と黒の衝撃波**、**ピンクと紫の中間の色の斬撃**を中距離へ飛ばす（参考画像の柱は斬撃を後ろから見ているだけで、柱ではない）。
- B4 からの溜め：ピンク紫で、**前に溜めて → 放つ → 中心に収束していく**ビーム。

### 15.1 仕組み：技の飛び道具 `launch`
- `MeleeCombo.json` の技に `launch`（`type`：none / wave / beam、prefab・damageScale・sizeScale・speed・distance・delay・chargeEffect・endEffect）。判定が出る時に `IMeleeComboHost::LaunchComboProjectile` で頼み、`StagePlayScene` が刃の根元からレティクル（`firingTarget_`）へ放つ。
- `delay` があれば、その間は放つ所の 2m 前（`meleeLaunchChargeOffset_`）に `chargeEffect` を出して待ち（自機の時間）、それから放つ。ビームは撃ち終わったら同じ所に `endEffect`（`meleeLaunches_`／`UpdateMeleeLaunches`）。
- ほかの技にも JSON だけで飛び道具を付けられる。ImGui は Combo の技ごとの「Launch」。

### 15.2 Y4 からの溜め
- 判定（PlayerMeleeChargeAfterY4 の球）の振り `swing` に `MeleeChargeY4_Burst`：交差する赤い弧と黒い弧（Ring の弧を画面向きにランダムに回す）、暗い煙、赤い火花、赤い閃光。振りエフェクトは、繰り返す物だけ判定の寿命で止めるように変えた（1 回きりの衝撃波を最後まで出すため。`MeleeRuntime::swingEffectLoop`）。
- `launch`：wave、`PlayerBladeWaveY4`（ピンク紫の三日月・半径 3.8・尾に `MeleeChargeY4_WaveTrail` のきらめき・当たると Heavy）、威力 0.6 倍、25m、溜め段階で大きさ 1.0 / 1.2 / 1.45。

### 15.3 B4 からの溜め
- `PlayerBeamPart` に種類 `MeleeB4`（40m・0.4 秒・太さ 1.8・0.1 秒ごと・威力 0.5 倍、見た目 `MeleeChargeB4_Beam`＝チャージビーム 1 をピンク紫に）。
- `launch`：beam、delay 0.2 秒（`MeleeChargeB4_Charge`：外から光が集まり輪が縮み芯が育つ）→ ビーム → 撃ち終わりに `MeleeChargeB4_Converge`（輪と光が中心へ縮んで最後に閃光）。溜め段階で太さ 0.8 / 1.0 / 1.3。
- 集まる粒は、放射の初速をマイナスにして内向きに飛ばしている（エンジンが負の速さを受け付けない時は、外へ広がって見える）。
- 同日：STG でビームがレールに置いていかれた（ユーザー）。溜め・ビーム・収束を毎フレーム今の刃の根元とレティクルに付け直すようにした（`AimMeleeLaunch`、ビームは `PlayerBeamPart::SetPose`、エフェクトは `SetPosition`。収束のエフェクトが消えるまで `meleeLaunches_` に残す）。
- 同日（ユーザー）：近接の判定のプリミティブ（プレハブの半透明の球）は全部の技で出さない。判定はコライダーのワイヤーフレーム（デバッグ表示）だけで見る（`GameScene::SpawnPlayerMelee` で色を透明に）。

## 16. ジャスト回避の作り直し：案 A と案 B を作って比べる（2026-12-06 ユーザー決定。**コードまで・ビルド・実機未確認**）

先生のフィードバック：「ジャスト回避が分かりづらい」「そのあと何ができるか分からない」。
ユーザーの方針：案 A・案 B を**両方作り、コードを残したまま切り替えて比べ**、良い方に決める（または良いところを合わせる）。比べた経緯そのものをアクションのこだわりとして発表で話す。
実装は作業 0（入力機器の判定、28 番）の後に別のチャットで行う。

### 16.1 今の仕組みで分かったこと（2026-12-06 時点のコード）
- **ボタンはもうパッドのひし形とそろっている**（`StagePlayScene::TrySelectCloneByAction`）：上＝Y（MeleeStrong・近接強）／右＝B（MeleeWeak・近接弱）／下＝A（Dodge・追加回避）／左＝X（Heal・回復）。
  普段の意味（Y＝コンボの強・B＝コンボの弱・A＝回避・X＝回復）とも同じなので、覚えることは増えない。キーボードは Q / E / SPACE / R（ひし形にはならないので、枠にキー名を出す）。
- **スティックで選ぶ仕組みは入れない**：スティック（WASD）は追加回避の向きに使っている。`StagePlay.json` の `justDodge.selectThreshold` は昔の名残で使われていない。
- 受付は `receiptWindow`（2 秒）、その間の世界は `slowWorld`（0.2 倍）。近接を選ぶと世界を **0 倍で止め**て詰め寄り（ボス戦はワープ）→溜め攻撃を出す。止めていた理由は「敵がずれて当たらない事故」を防ぐため。テンポが悪い原因の一つ。
- 選んでいる間、自機は非表示（分身 4 体だけ）。中央は空いている。

### 16.2 共通の部分（どちらの案でも使う。先に作る）
- **成功した瞬間**（「分かりづらい」への答え）：白い閃光・電気の走る音・`JUST` の文字を一瞬出してから選択へ入る（§12.4 のニーア風の演出もここ）。見た目は P5R の赤黒の切り抜き文字は借りず、自機の金と青・青白い電気でそろえる。
- **残り時間の輪**：受付の残り（`receiptWindow`）を輪で出す。
- **ボタン表示**：28 番の `InputActionMap::GetActionPrompt(actionId)`（最後に入力があった機器のボタン名と色。パッドは色付きの Y/B/A/X、キーボードは割り当てのキー名）。`IsLastDeviceChanged` の時に作り直す。キーコンフィグを変えれば表示も変わる。
- **ひし形の並び**：上＝Y 強斬り／右＝B 斬り／下＝A 回避／左＝X 回復（名前は仮）。パッドのひし形＝UI のひし形（案 A は分身の位置も）をそろえる。
- **近接派生中の世界の速さ** `justDodge.meleeWorldScale`：0＝今の「止める」、0 より大きい値（例 0.2→通常へ戻していく）＝「止めずに、派生中の自機を無敵」。止めない時は詰め寄り・ワープの行き先を毎フレームの敵の位置で取り直す。これも切り替えて比べる。

### 16.3 見せ方の切り替え `justDodge.presentation`
`StagePlay.json` の `"clones"`（案 A）／`"camera"`（案 B）。ImGui（StagePlay Tuning の Just Dodge）でプレイ中に切り替えられる。

| | 案 A `clones` | 案 B `camera` |
|---|---|---|
| 分身 | 今の 4 体のまま（§11 の続きのコマ・位置もそのまま） | 出さない。自機がその場で構えのクリップをスローで流す |
| UI | 空いた中央（自機の元の位置）にひし形。各項目から対応する分身へ電気の線 | 画面の中央寄りにひし形（P3R の戦闘画面の考え方） |
| カメラ | 今の「後ろへ引く」（`camPullback` / `camFovAdd`）のまま | 自機の右後ろへ回り、**自機＝左・UI＝中央・敵＝右**。右に来るのは STG＝回避した攻撃の持ち主、ボス戦＝ボスの本体（`CounterFocusEntity`）。出入りは `fadeIn` / `fadeOut` で補間 |
| 選んだ後 | 分身のコマの続きから・分身の位置で（§11.2） | 自機の構えの続きから・その場で。近接は今の近接派生のカメラ（`ApplyJustDodgeMeleeCamera`）へつなぐ |

### 16.4 クラスの分け方（StagePlayScene には足さない）
- `JustDodgeMenuPart`：ひし形・残り時間の輪・ボタン表示・成功の文字（両案共通）。
- `JustDodgeCameraPart`：案 B のカメラ（構図の基底・出入りの補間）。
- 分身は今の `StagePlayScene` の `jdClones_` のまま（`presentation` が `clones` の時だけ出す）。

### 16.5 作る順番
1. 共通の部分（§16.2）
2. 案 A の UI
3. 案 B のカメラと UI
4. 同じ場面（STG・ボス戦）を両方で録画して比べる。見る所：押すまでの速さ・動画での分かりやすさ・テンポ。`meleeWorldScale` の止める／止めないも比べる。
5. 良い方に決める、または良いところを合わせる（例：ボス戦だけ案 B のカメラ）

### 16.6 比べた結果（実装後に書く）
- 2026-12-06 ユーザーが実機で確認：個人的には B の方が良い感じ。いろいろな人に遊んでもらって良い方に決める。**月次提出は B**（既定を `camera` にした）。
- （他の人に遊んでもらった結果は未記入）

### 16.7 実装したもの（2026-12-06。**ビルド・実機未確認**）
§16.5 の 1〜3 と切り替えまで。比べる（4・5）のはユーザー。

**クラス**（`Game/Scene/JustDodge/`、`CG2_0_1.vcxproj`・`.filters` に登録済み）
- `JustDodgeMenuPart`（両案共通の UI）：成功の閃光（`TextRenderer::DrawRect` で画面全体）・`JUST`（金の文字に青い縁、大きい所から縮む）・電気の音（`se_just_dodge` に重ねる）、ひし形 4 項目（45 度回した四角の枠＋ボタン表示＋外側に項目名）、残り時間の輪（点 48 個が残りの分だけ明るい）、案 A の電気の線（項目→分身の胸、6 折れのぎざぎざを 0.05 秒ごとに引き直す）。選んだ項目は大きくなって消え、他は早く消える。
  ボタン表示は `InputActionMap::GetActionPrompt` を出した時と `IsLastDeviceChanged` の時に引き直す（パッド＝色付きの丸、キーボード＝キー名の幅の板）。テクスチャは `white1x1.dds`・`circle.dds` だけ。
- `JustDodgeCameraPart`（案 B のカメラ）：自機→相手の向きの後ろ `back`・右 `side`・上 `height` に置き、自機と相手の間（`lookRatio`、上限 `lookMaxDistance`）を見る＝自機が左・相手が右。入る時は今のカメラから `fadeIn`、出る時は最後の構図からその時のカメラ（通常・近接派生のカメラ）へ `fadeOut` で補間。相手は STG＝回避した攻撃の持ち主、ボス戦＝`CounterFocusEntity`（ボス戦は向きを水平にそろえる）。
- `StagePlayScene` に足したのは呼び出しと小さな関数だけ：`StartJdStance`／`UpdateJdStance`／`EndJdStance`（案 B の構え）、`ComputeBossWarpGoal`（前からのワープ先の計算を切り出した物）、`RefreshJdMeleeGoal`、`UpdateJustDodgeMenu`（UI の中心・分身を画面へ写す。カメラが決まった後）、`ApplyJustDodgeCameraB`（近接派生のカメラの後に重ねる）。

**見せ方の違い**
- 案 A `clones`：今までどおり分身（§11）。ひし形の中心は自機の元の位置を画面へ写した所。カメラの引き（`camPullback`）もそのまま。
- 案 B `camera`：分身を出さない。自機がその場で上の分身と同じ構え（`MeleeChargeHoldAfterY4`）を `clonePreviewSpeed` のスローで流し、`clonePreviewEnd[0]` のコマで止める。カメラの引きは使わない。選んだら上は構えの続きから、他は頭から・その場で（STG で分身の位置へ動かさない）。構えの間はコンボの受付が切れても `RestoreComboPose` で構えを止めない。

**`meleeWorldScale`**：近接派生で `SetTimeScale(World, meleeWorldScale)`。0＝前と同じく止める。0 より大きい時：
- 無敵は前からのジャスト回避中の無敵（`justDodgeActive_` が派生の終わりまで続く）をそのまま使う。
- STG は詰め寄りの行き先を「敵の今の位置＋最初に決めた向き × `meleeApproachDist`」で毎フレーム取り直し、戻り先も今のレールのカメラで置き直す（`RefreshJdMeleeGoal`）。
- ボス戦はワープの瞬間のボスの位置・向きでワープ先を決め直す（`ComputeBossWarpGoal`）。
- 回避した攻撃の持ち主が消えたら外す（`UpdateJustDodgeEffect` の頭で `IsSpecialTargetAlive`）。

**JSON**（`StagePlay.json` の `justDodge`。読み書き両方）
- `presentation`：`"clones"`／`"camera"`（既定。2026-12-06 ユーザー決定で月次提出は案 B。キーが無い時も B）
- `meleeWorldScale`：既定 0
- `menu`：`flashSeconds` `flashColor` `justSeconds` `justPopSeconds` `justFadeSeconds` `justStartScale` `justTextScale` `justOffset` `justColor` `justOutlineColor` `justOutline` `seElectric`（既定 `se_player_thunder_charge`、空で鳴らさない） `menuDelay` `menuOpenSeconds` `itemRadius` `itemSize` `itemBorder` `itemFrameColor` `itemFillColor` `buttonSize` `buttonTextScale` `plateHeight` `platePadding` `plateColor` `plateTextColor` `roundTextColor` `labelTextScale` `labelGap` `labelColor` `labelOutlineColor` `labelOutline` `labels`（上・右・下・左、既定「強斬り／斬り／回避／回復」） `screenCenterOffset`（案 B のひし形の中心） `closeSeconds` `chosenScaleAdd` `ringRadius` `ringDotSize` `ringOnColor` `ringOffColor` `lineThickness` `lineGlowThickness` `lineJitterPx` `lineJitterInterval` `lineCoreColor` `lineGlowColor`
- `camera`：`fadeIn` `fadeOut` `back` `side` `height` `lookRatio` `lookMaxDistance` `lookHeight` `fovAdd` `fallbackDistance`
- まだ JSON に書いていないキーはコードの既定値で動く。ImGui で値を変えると書き出される。

**ImGui**：StagePlay Tuning →「Just Dodge (24 16)」（Presentation の切り替え・Melee World Scale・Menu・Camera (B)）。見せ方の切り替えは次のジャスト回避から効く。

**未確認の点**
- ビルド・実機とも未確認。
- 閃光は `TextRenderer::DrawRect` の画面全体の四角で出している。スコア表示と同じ `Flush` なので、文字の層の上に重なる。
- `JUST`・ボタン名の縦位置は「フォント 32px × 倍率」で中央に寄せている。実際の字面とずれたら直す。
- `GetActionPrompt` が返す色（パッドの A/B/X/Y）を丸のスプライトの色に、文字は白で重ねている。黄色い Y の上の白い文字が読めるか要確認。
- 案 B のカメラは STG で相手が遠い（数十 m）と、相手が画面の中央寄りに小さく写る。`side`・`lookMaxDistance` で詰める。カメラの補間は位置と角度の線形（球面でない）。
- `meleeWorldScale` > 0 の時、STG の詰め寄りは始点を派生開始の位置のまま補間する（レールが進んだ分の始点のずれは見ていない）。ボス戦はワープした後はボスが動いても追わない（攻撃は 1 発なので今は追わない）。
- 案 B の構えの間、上以外を選ぶとクリップが頭から始まるので、構えからの切り替わりが一瞬跳ぶかもしれない。
- 電気の線・輪・項目はスプライト 112 個（項目 16・輪 48・線 48。毎フレーム `Update`）。重ければ ArcanaProfiler で見て減らす。
