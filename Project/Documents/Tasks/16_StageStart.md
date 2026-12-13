# 16. スタート演出（ステージ開始）＝カタパルト発進

学校の要素別コンテスト「スタート演出」の作業。トランジション（シーン遷移）とは別の要素として評価されるので、[15_SceneTransition.md](15_SceneTransition.md) と分けた。HUB からここまでの遷移（③）は [18_HubTransitions.md](18_HubTransitions.md) ③。

**進め方**：§6 の 1 行＝1 チャット。どのチャットも最初にこのファイル・18 番③・17 番とメモリの `scene_transition_plan` / `hub_temple_design` を読む。終わったら §6 に ✓ を付け、決まったことを担当の節に書く。

関連: [18_HubTransitions.md](18_HubTransitions.md)（③ リフトの降下）/ [17_HubScene.md](17_HubScene.md)（神殿・HubMech §5.1）/ [15_SceneTransition.md](15_SceneTransition.md)（仕組み・白フェード）/ [5_TitleScene.md](5_TitleScene.md)（扉の光芒 A-9）/ [11_LowAltitudeFlight.md](11_LowAltitudeFlight.md)（レール t=0 の雲海の上）/ [8_PlayerMotion.md](8_PlayerMotion.md)

最終更新: 2026-10-20（**F7 完了（ビルド・実機確認済み、ユーザー OK）**：差し替えの停止 447 → 51 ms。§2.8 に段階ごとの値・ScenePreloader・AnimatedMeshCache・後回しの初期化・罠。その前　**F7 段階A のコード**：§2.8 に測った値（Development 447 ms）・計測の区間・シェーダのキャッシュ・ScenePreloader（記録したマニフェストで降下中に先読み、終わるまで降り続ける）・罠。その前　2026-10-19（**F6 完了（ビルド・実機確認済み、ユーザー OK）**：§2.6 に。実機で詰めた雲の流れ・分身の新モデル化・点滅・**質感の解き方（IBL を景色に合わせる・羽根の材質）**も §2.6。その前　F6 のコード：雲の上の回り込みカメラ（右上前方 → 右側を回ってレールのカメラへ）、ゲームの自機を新モデルに、羽根の展開（Deploy＋付け根からのディゾルブ）、ボス戦で収納、リトライ・デモモードの確認。その前　**F5 完了（ビルド・実機確認済み）**：§2.5 に給電ケーブル（ゴムひも・螺旋のうねり）、充電と SPACE（スラスターの出力）・タコメーター、スラスター 4 基（ポイント制）、電磁カタパルトの雷、けり出し、射出口のまぶしさ・画角・ラジアルブラー（深度のマスク）、LSHIFT 長押しのスキップ。その前　**F4 完了（ビルド・実機確認済み）**：§2.4 に機体確認の項目（照準・スラスター・武装＋POWER CABLE の状態表示）、表示板 LAUNCH CONTROL（一人称は宙に浮く板・三人称は画面の UI）、全部 CLEAR で液晶をすぐ READY・ネオンを一度消して機体の位置から射出口へ緑で点け直す流れ、`Launch` アクション（SPACE）、デモモードの直し。その前　2026-10-18 **F3 完了（ビルド・実機確認済み）**：§2.3 に機体の姿勢の流れ（Stand → Ignite → Catapult）、三人称カメラ（目は固定・注視点は始め／真横／奥のキーで機体を追う、F5 は前進量を増やすだけ）、**射出口を空に開ける＋レールの t=0 の雲海を仮のカメラで描く**、HUB のコクピットの中では本体を隠す、を追記。その前　F3 のコード：§2.3 に StageStartPart・CatapultFacility・コクピットの共通化・③IN の降下・視点の切り替え・カタパルトの灯りと IBL。HUB を通らずに来たら雲の上から（§0 を変更）。その前　2026-10-15 **F2 完了（ビルド・実機確認済み）**：§2.2 に床の穴・リフトの降下・暗転しない差し替えの仕組み。その前　**F1 完了**：§2.1 にリフト・縦穴・カタパルトのモデルの数値と罠。その前　電磁カタパルトの雷・給電ワイヤーと切り離しを §3.2 に追加。**作り直し**。瞼 → 走って扉へ、の案は廃止し、カタパルト発進に決定。§0〜§6 を新しく書いた）

---

## 0. 全体の流れ

参考（ユーザー提供の画像）：アニメのカタパルト発進（機体の後方・左下から見上げる）、発進管制の表示板（LAUNCH CONTROL の文字・CLEAR / ABORT）、トンネル型の射出路（コクピット視点）、縦穴を真上から見た図（角を落とした四角形の枠が奥へ続く）、ユーザーのスケッチ（カタパルトの一人称 / 三人称、雲の上のカメラ）。

| # | 段階 | シーン | 内容 |
|---|---|---|---|
| ③OUT | リフトの降下 | HubScene | ステージ選択で決定 → 機体の足元の**八角形のリフト**（§2）が床から切り離されて下がる。一人称。縦穴の側面の板と照明の帯が上へ流れ、降下している感じを出す（暗転しない） |
| 切れ目 | シーンの差し替え | — | **トランジションを使わず、同じ縦穴の同じ見え方のフレームで HubScene → StagePlay に差し替える**（§4） |
| ③IN | 降下の続き | StagePlay | 同じ縦穴の続きを降り、カタパルトの階で止まる |
| S1 | 機体確認 | StagePlay | 緑のネオンの表示板にチェックリスト。**実際の操作で項目が CLEAR になる＝操作説明を兼ねる**（§3.1）。一人称 ↔ 三人称を切り替えられる |
| S2 | 発進 | StagePlay | 全部 CLEAR → LAUNCH READY → **SPACE** でスラスターを吹かし、加速して射出口へ。カメラは選んでいる視点のまま（§3.2） |
| S3 | 白 | StagePlay | 射出口は明るい白で、タイトルの扉（5 番 A-9）のように光が漏れている。入ると真っ白 |
| S4 | 雲の上 | StagePlay | 白が開けると、雲の上で機体を**右上前方**から見ているカメラ → 機体の**右側**を回り込むように補間して、今のシューティングのカメラへ（2026-10-19 スケッチで左から変更。§2.6）。羽根が付け根から現れて開く |
| — | ゲーム開始 | StagePlay | 操作を受け付ける |

- **シーン遷移は ③ の 1 回だけ**。S1〜S4 は StagePlay の中で演じる
- **リトライ（⑤⑥）・デバッグの直接開始など HUB を通らずに来たときは「雲の上」（S4）から始める**（2026-10-18 ユーザー決定。それまでの「スタート演出を飛ばしてシューティングから」を変更）。ボス戦からのリトライはスタート演出なし
- **デモモード（AttractMode）では機体確認を自動で進め**、SPACE も自動で押す

---

## 1. 決まったこと（2026-10-15 ユーザー決定）

| 項目 | 決定 |
|---|---|
| スタート演出 | カタパルト発進。カタパルトに着いてから発進までに、マウスやキーで機体確認をして UI を出し、発進 OK になったら SPACE で推進システムを吹かして発進（没入感） |
| ③（HUB → ステージ） | 機体に乗ったまま、機体の足元の神殿の床（リフト）が下がってカタパルトの位置まで行く。その途中でシーンを切り替える |
| リフトの形 | **円ではなく、角を落とした四角形（正方形に近い八角形）**。縦穴の断面も同じ形（参考：縦穴を真上から見た図） |
| 切れ目 | 真っ暗にしない。降下している感じを出すため縦穴の側面の板が見えたまま。**シームレスにつなぎ、後々マルチスレッドで StagePlay のロードを裏で進める**（§4） |
| 機体確認 | 操作説明を兼ねる（マウスで照準、WASD で翼のスラスター、射撃キーで武装、など） |
| 発進のカメラ | 一人称なら、そのまま降りてきた視点でトンネルの先が迫ってくる。三人称に切り替えていれば、**機体の右下前方の床近くから見上げ始め、射出される機体を追って見送る**（2026-10-18 ユーザー決定。それまでの「後方・左下」から変更。参考はアニメのカタパルト発進：床すれすれのカメラ、機体が横を通り過ぎて奥へ遠ざかる・足元に火花） |
| 射出口 | 明るい白で、タイトルの扉のように光が漏れている |
| 射出の後 | 白フェード → 雲の上で機体の左上から見るカメラ → カメラ補間で機体の左側を回り込み、今のシューティングの画面へ（2026-10-19 **右上前方から右側を回り込む**に変更。白は F5 で「まぶしさ」に。§2.6） |

**既定にしたもの（ユーザーが違うと言えば変える）**
- 視点の切り替えは **V キー**。カタパルトに着いたときは一人称（降下からの続き）
- S4 の回り込みの間もレールは t=0 から進める。操作を受け付けるのは回り込みが終わってから
- 機体確認・発進の入力は入力アクション（`KeyConfig`）に足し、キーを直書きしない

---

## 2. リフトと縦穴

- **形**：正方形の角を落とした八角形。パラメータは「半分の幅」と「角を落とす量」。リフト・床の穴・縦穴の断面で同じ値を使う（スクリプトとエンジンの両方が同じ値を読む）
- **神殿の床の穴**：床は `WaterSurface`（平面 1 枚）なので、PS で**八角形の距離関数（SDF）の内側を捨てる**設定を足す（エンジンの変更。既定は穴なし＝他の水面に影響しない。ArcanaEngine へ同期が要る）。リフトが床と同じ高さにある間は穴をリフトの上面がふさぐ
- **リフトの縁**：金の直線の縁（世界観：大理石と金・時計／天球儀風の機構）。飾りは F1 で決める
- **縦穴**：同じ板の繰り返しで、照明の帯が一定の間隔で通り過ぎる。**カメラ（リフト）を止めたまま壁の模様を流す方式でも動かせる**ようにし、ロードが終わるまで何周でも降り続けられるようにする（§4）
- **大きさ**：HubMech は 18m（17 番 §5.1）。縦穴とカタパルトは HubMech の大きさに合わせる

### 2.1 F1 で作ったもの（2026-10-15。cook 済み、エンジンでの表示は未確認）

スクリプト：`tools/BlenderPipeline/gen_catapult.py`（Blender 4.4、`-b --factory-startup -P`）。`gen_hub_temple.py` の MeshBuilder・テクスチャ・書き出しの関数を import して使う（そのため神殿のスクリプトの `main()` を `if __name__ == "__main__":` で囲んだ）。形はエンジンの座標で組む。

```
blender -b --factory-startup -P tools/BlenderPipeline/gen_catapult.py -- --export Assets/Models/Catapult
```
`--preview <フォルダ>`（`--with-mech`、`--only shaft,drop,hall,tps,top`）で確認用の画像（1 枚 30〜40 秒）。cook は全体を回さず `Assets/Models/Catapult/` だけ（`cook_assets.classify` / `perform` を直接呼ぶ）→ `Resources/Models/Catapult/`。

**エンジンと共有する寸法**：`--export` のときに `Resources/Json/Tuning/StageStartGeometry.json` を書く（値の元はスクリプトの定数。JSON を手で直さない）。F2（床の穴）・F3（縦穴とカタパルトの配置）はこれを読む。

| 項目 | 値 |
|---|---|
| 八角形 | **半分の幅 H = 10.0m・角を落とす量 C = 1.0m**（ユーザー決定）。内側の判定（SDF）：`max(|x|−H, |z|−H, (|x|+|z|−(2H−C))/√2) < 0`。外へ d 広げた八角形は H+d・C+d(2−√2) |
| 機体との隙間 | 機体（翼込み）は \|x\| ≤ 8.63・\|z\| ≤ 3.69・\|x\|+\|z\| ≤ 10.84（glTF の頂点から実測）→ 八角形と 1.37m・射出路の横 5.75m・上 5.66m。スクリプトが毎回確かめ、0.5m 未満なら止まる。足は左右とも x ±2.1〜3.9（中心 ±3.0）・z −0.76〜3.14 |

| モデル | 原点・置き方 | 中身 |
|---|---|---|
| `StartLift` | 上面の中心（上面 y=0）。神殿では原点に置く | 厚さ 1.2m。上面は**神殿の床の模様**（`HubFloor`。glTF の画像を `../HubTemple/HubFloor_BaseColor.png` に書き換えるので、.mat は `Resources/Models/HubTemple/HubFloor_BaseColor.dds` を指す。UV は床の PS と同じ x/44・z/44）。縁は金の直線（幅 0.3m、上面より 5mm 高い）。**両脚の下に 2 本の溝**（x ±3.0・幅 1.2m・深さ 0.35m、足の後ろ z −1.6 から前の縁まで。縁の金も溝の所は切れている）と溝の底のレール。裏に梁 |
| `StartShaftUnit` | 下の端の中心。高さ 8m | 繰り返しの単位。グレーの板（1 辺 3 枚×2 段）と暗い柱、**y 3.78〜4.22 に光の帯（`Light`）が 1 本**。壁の面はリフトの縁から 2cm 外。上へ積み、y を 8 で割った余りで流せば何周でも降りられる |
| `StartShaftTop` | 床の高さの中心。下へ 1.5m | 神殿の床のすぐ下の縁（大理石＋上と下に金）。上面は床の 1cm 下（WaterSurface と重ならない） |
| `Catapult` | リフトが止まる位置の中心。床 y=0。機体は +Z へ | **後ろの壁（z −32。2026-10-18 に三人称のカメラが壁に埋まったので −14 から下げた）から射出口（z 160）まで同じ八角形の断面**（2026-10-15 ユーザーのスケッチ。床・天井・左右の縦の壁・斜めの面 4 つ。半分の幅 18・高さ 25・斜めの面は x 7・y 10 → 床と天井の平らな所は幅 22m、縦の壁は y 10〜15 で液晶の帯の高さだけ。同日ユーザー指示で斜めの面を液晶の際まで伸ばした。床の幅を保つため y だけ伸ばし、45° ではない）。リフトの所（\|z\| ≤ 10）だけ、床にリフトが収まる深さ 3m の穴と黄黒の縞、天井（y 25〜26）に縦穴の出口の穴と光の輪。**縦穴は y 26 から上へ積む**ので、降下の最後の 25m でカタパルトの中が開ける。**斜めの面 4 つに台形のネオンの板**（斜めの面を横切る幅 1.4m の板。平行な 2 辺は斜めの面を横切る向きで、**後ろ（−Z）の辺が長く、進行方向（+Z）の辺は両端を 0.8m ずつ詰めて短い**（2026-10-15 ユーザーのスケッチ）。8m おき。面から 1cm だけ出して**埋め込み**に見せる（同日ユーザー指示）。明るさはゲーム内で調整する）。**床に 2 本の溝**（x ±3.0、リフトの前の縁 z 10 から射出口まで。溝の底にレールと給電の光の線、両脇に黄黒の縞）と足元の誘導灯（x ±8）。z 158〜160 に射出口の枠（断面と同じ八角形、1.2m 内へ張り出す）。後ろの壁の高い所に給電ワイヤーの付け根の箱 2 つ。**消したもの（2026-10-15 ユーザー指示）**：黒いコの字の枠、四角い広間とその前の壁・口の黒い枠、天井の梁、壁の柱、キャットウォーク、天井の横長のネオンの板、台形の断面 |
| `CatapultExitLight` | `Catapult` と同じ | 射出口の奥（z 161）の光る八角形の板 1 枚（`Light` だけ、−Z 向き）。ID マスクの光芒（A-9）・白フェード用に分けた |
| `CatapultLcd` | `Catapult` と同じ | **左右の縦の壁の液晶の帯**（高さ 10.25〜14.75m＝4.5m、z −12〜157。上下と両端に 0.25m 張り出した縁があり、液晶の面は壁の面に置く＝壁に埋め込まれて見える（同日ユーザー指示で 1.5 倍の太さ・埋め込み）。黒い液晶の地に 5×7 ドットの文字。2026-10-15 スケッチ）。マテリアルは `LcdLeft` / `LcdRight`、既定のテクスチャは `LcdLaunchUnable`（「LAUNCH UNABLE //」赤ピンク）。発進できるようになったらエンジンで `LcdLaunchReady`（「LAUNCH READY ///」緑。同日ユーザー指示で OK から変更）に差し替え、`uvTransform` の U をずらして**進行方向へ流す**。テクスチャ 1 枚＝16 文字＝約 39.3m で横に繰り返す。**文字が左右とも鏡にならないよう U の向きが左右で逆**（右 u = −z/39.3、左 u = +z/39.3）なので、流すときの符号も左右で逆（JSON の `lcd.uPerMeterZ`） |
| `CatapultClamp` | 足の中心の上面。**(±3.0, 0, 1.2) に 2 つ**（リフトと一緒に動かす） | 両脚の下の**固定台**（2026-10-15 ユーザー決定：機体はカタパルトと両脚の下で固定する）。溝にはまる台車で上面は床と同じ y=0（**機体は HUB と同じ高さのまま立てる**）。足の前後に爪（高さ 0.5m・幅 2.2m、底は床の 1cm 上）、爪の内側に状態の光（`Neon`）と黄黒の縞。発進ではこのまま溝に沿って前へ走らせる |

| マテリアル | 中身 |
|---|---|
| Metal / MetalDark | グレーの塗装の鋼板／暗い鋼（むら・粒・縦に流れた汚れ、法線マップあり）。2026-10-15 ユーザー指示で暗めに（sRGB 0.24 / 0.10）。cook の sRGB 二重変換で明るく持ち上がらないよう、`cook_assets.py` の `SRGB_INPUT_HINTS` に `"Catapult"` を足した（2026-10-15 ユーザー指示。`Resources/Models/Catapult/` の色のテクスチャは PNG と同じ明るさ：Metal の平均 PNG (60,63,68) → DDS (60,63,68)） |
| Hazard | 黄と黒の斜めの縞（2m に 4 本） |
| Light | 白の照明（縦穴の帯・射出路の線・誘導灯・射出口の板） |
| Neon | 白一色。**色と発光はエンジンが変える**（チェック未完了＝赤ピンク、完了＝緑。プレビューだけ赤ピンクで光らせている） |
| Gold / Marble / HubFloor | リフトの縁・縦穴の上の縁（神殿の作り方と同じ）／リフトの上面 |

決まったこと（2026-10-15 ユーザー）：
- 色は**まずグレーの「いかにもカタパルト」**で作る。外（神殿）と合わなければ白と金で作り直す
- 左右に**ネオンの板**。出撃できない（チェック未完了）間は HUB のハッチが開いている時と同じ赤ピンク、チェック完了で緑。**形はユーザーのスケッチで決定**：壁に縦長の板が奥へ並び、天井に横長の板が渡る（一人称／三人称の図）。全部同じマテリアル `Neon` なので、エンジンは 1 か所で色を変えれば全部が変わる（JSON は `neonMaterial`）
- **断面と射出口は八角形**（台形から変更）。斜めの面に台形のネオン（前の辺が短い）、左右の縦の壁に液晶の帯（発進不可「LAUNCH UNABLE」赤ピンク／発進可能「LAUNCH READY」緑、進行方向へ流れる）（2026-10-15 ユーザーのスケッチ）。形は `TUN_*`・`LCD_*`・`TUN_NEON_*` で変える
- 給電ワイヤーの付け根は**機体の後ろでカメラに映らない所**。今は後ろの壁の高い所 (±3, 21, −12.8)（JSON の `cableAnchors`）

罠・注意（F2 以降へ）：
- **リフトが床の高さにある間は床に穴を開けない方がよい**。八角形は直径 20m で床の中央の大半を占めるので、穴を開けるとその中の機体の映り込みが消える。上面は床と同じ模様なので、降り始めに穴を開けても違いは映り込みだけ
- リフトの上面は Object3D の PBR、床は WaterSurface の PS なので、明るさがそろうかは実機で確かめる（そろわなければ上面のマテリアルの値をエンジンで上書き）
- cook は発光を読まない。`Light` / `Neon` を光らせるのはエンジン（C で作った emissive＋発光 RT）でマテリアル名ごとに設定する
- カタパルトは地下の閉じた空間なので、平行光源・IBL のままだと暗いか外の空が映る。ポイントライトと IBL の差し替えは F3
- **IBL は作成済み（2026-10-18）**：`gen_catapult.py -- --ibl Assets/catapult_ibl.hdr`（`--export` なしで動き、glTF・JSON は書かない）→ `convert_hdr_to_dds.py` で `Resources/Cubemaps/catapult_ibl.dds`（Neon 赤ピンク・LAUNCH UNABLE＝既定）と `catapult_ibl_ready.dds`（緑・LAUNCH READY、F4 で差し替え）。Catapult の原点＋(0, 12, 0) から機体なしで撮り、赤ピンクの平均を 0.25（地下なので神殿の 0.45 より暗く。ユーザー決定）にした。倍率は 2 枚で共通なので、差し替えても明るさは跳ねない。方位は実機の映り込みで確かめる
- **固定台と溝はリフトの一部なので HUB の神殿の床でも見える**（降りる前から機体が固定されている見た目。2026-10-15 ユーザー了承）。HubScene（F2）でもリフトと一緒に固定台 2 つを置く
- レールを床の上に出すと機体を高く置くことになり、HUB の足場と手の高さの合わせ（17 番 §2.1）がずれる。そのため溝にして、固定台の上面を y=0 にそろえた
- 雷（F5）は溝の底の給電の線・レールと固定台のあいだに走らせる想定
- 誘導灯は施設のモデルに入っているので、1 個ずつ順に光らせるなら別のモデルに分ける（F5）

### 2.2 F2 で作ったもの（2026-10-15。ビルド・実機確認済み。降下の長さ `changeSceneTime` は F3 ができてから詰める）

**2026-10-24 降下を短く（ユーザー「長いと言われた」。スキップしないとき。ビルド・実機 OK）**：約 22 秒 → 約 13 秒。HUB（`HubLiftDescent` の既定値。Hub.json はまだ無い）：切り離し `releaseTime` 1.0→0.7s・加速 `accelSeconds` 2.5→1.5s・速さ `descentSpeed` 4→6 m/s・差し替え `changeSceneTime` 8→5s。StagePlay（`StagePlay.json` の `stageStart`）：降り始め `startUnitsAboveShaftBase` 2→1 単位・減速 `brakeDistance` 14→10m・`defaultDescentSpeed` 4→6。**裏の先読みが 5 秒で終わらないと、終わるまで降り続ける**（最大 `maxPreloadWait`）ので、実機で短くならなければ scene_change の計測を見る

**エンジン（ArcanaEngine への同期が要る）**
- `WaterSurface` に八角形の穴：`SetOctagonHole(中心, H, C)` / `ClearHole()` / `HasHole()`。`Params` の末尾の `padding6[3]` を `holeEnabled / holeHalfWidth / holeChamfer` に替え、`holeCenter`（XZ）＋`padding7[2]` を足した（`WaterSurface.PS.hlsl` の cbuffer も 1:1）。PS の最初（大河モードより前）で `max(|x|−H, |z|−H, (|x|+|z|−(2H−C))/√2) < 0` を discard。**既定は穴なし**（タイトル・ボス・大河は変わらない）。ImGui は WaterSurface の「Octagon Hole」
- 同期するもの：`GameEngine/Graphics/Water/WaterSurface.{h,cpp}`・`Resources/Shaders/Water/WaterSurface.PS.hlsl`（Release は .cso を作り直す）

**ゲーム（CG2_0_1.vcxproj と .filters に追記済み）**
- `Game/Scene/StageStart/StageStartGeometry.{h,cpp}`：`StageStartGeometry`（`StageStartGeometry.json` を読む構造体。F3 も使う。読めない値は F1 の既定値）と `StageStartHandoff`（③ の切れ目で HubScene → StagePlay へ渡す値。`Store` / `Take`。値が無ければ `Take` は false ＝ HUB を通らずにステージへ来た）
- `Game/Scene/Hub/HubLiftDescent.{h,cpp}`：リフト・固定台 2 つ・床の下の縁・縦穴の単位（最大 10 個＝80m）と降下の時間軸。調整値は `Hub.json` の `"liftDescent"`、ImGui は「Hub Tuning」→ Lift Descent（Play / Reset / 「Change Scene at End」を切ると降り続けて調整できる / シーク）
- `HubScene`：`State::Descending`。ステージ選択で「ステージ1」（デモモードも）→ `StartDescent` → `changeSceneTime` 秒で `StageStartHandoff::Store` → `ChangeScene("STAGEPLAY")`。降下中もコクピットの中の視点（乗り込みの最後の姿勢）・灯り・六角形はそのまま。機体の原点を下げるので、カメラ・ハッチ・表示板も一緒に下がる（`HubMechModel::SetPosition`）
- `HubTemple::SetFloorHole`。カメラが床（y=0）より下なら床と反射 RT を描かない（縦穴の中からは床の裏しか見えない）
- `SceneManager::ChangeScene`：**覆う・開くともシーン（`kCoverByScene` / `kRevealByScene` ＝ None / None）なら暗転させず `ChangeSceneImmediate` で差し替える**（今までは黒の Fade で真っ暗のまま差し替えていた。この組み合わせを使う道は無かったので影響なし。デバッグの Scene Switch で None / None を選んだときも暗転しなくなる）

**時間軸の既定値**（決定から）：0〜0.4s ステージ選択の UI をシャットダウンと同じ形でたたむ → 1.0s リフトが切り離される（カメラが揺れる）→ 2.5s かけて smoothstep で 4m/s まで → 8.0s で差し替え（ここまで約 22m 降りる）。床の穴は 1cm 降りた所で開ける。外の光は 12m 降りるまでに 0.2 倍へ（2026-10-15 ユーザー確認で 0.35 から暗く）。縦穴の光の帯（`Light`）は発光（白 ×3）を付けて発光パスにも描く。固定台のネオンは赤ピンク ×2（チェック未完了の色。F4 で緑へ）

**縦穴の並べ方**：床の下に決まった枠（単位 k の下の端 y = −topCollarDepth − unitHeight·(k+1)）があり、毎フレーム「リフトの裏からリフトの上 `unitsAboveLift`（40m）まで」の枠にだけ単位を置く。壁の模様を流すのではなくリフトが本当に下がり、上の単位を下へ置き直すので何周でも降りられる。`StageStartHandoff::shaftPhase` は「リフトの上面が、すぐ下の単位の下の端から何 m 上にあるか」

**組み合わせ表（2026-10-15 ユーザー決定）**：F3（StagePlay の③IN）ができるまでは `HUB` / `STAGESELECT` → `STAGEPLAY` を**ストライプのまま**にする（StagePlay が縦穴を描かないうちに None / None にすると、縦穴からいきなりレールの画面に切れて見えるため）。今は降下の途中でストライプが覆う（覆っている間は HubScene の Update が止まるので降下も止まる）。**F3 で `SceneRoutes.h` の 2 行を None / None に変えるだけで暗転しない差し替えになる**

罠・注意（F3 以降へ）：
- **リフトが床の高さにある間は床に穴を開けない**（F1 の注意どおり）。`HubLiftDescent::IsHoleOpen()`（1cm 降りたら）で開ける
- リフトの上面は床と同じ高さなので、床の高さにある間は `restOffsetY`（−2mm）だけ沈めて、床（WaterSurface）とのちらつきを避けた。縁の金（上面 +5mm）と固定台の爪は床の上に出て見える。固定台は鏡の床に映す
- 差し替えは同期ロードなので、ロードの間は HubScene の最後の 1 枚が止まって見える（暗くはならない）。`ChangeSceneImmediate` は Update の中で次のシーンを作り、次のフレームの頭で前のシーンの Finalize → 次の Initialize
- `StageStartHandoff` は静的な 1 個。StagePlay は最初に `Take` して使い切る（リトライなどで残った値を拾わないように、HUB を通らない道でも `Take` して捨てるか、F3 で決める）
- ImGui の Lift Descent の Play は待機からでも押せるが、コクピットの起動を飛ばすので灯り・六角形は起動直後の見え方になる（確認用）

---

### 2.3 F3 で作ったもの（2026-10-18。**ビルド・実機確認済み**。値は StagePlay.json に保存済み）

**決まったこと（2026-10-18 ユーザー）**
- **機体の姿勢**：射出前（機体確認の間）は**直立**、射出が始まる（エンジンを吹かす）ときに**前傾**へ移る。ロボットなので**呼吸の動きは付けない**。新モデルは**反射が強すぎて表面がざらざらに見える**ので反射を抑える（2026-10-18 実機。モデルのチャットで直す）
- コクピットの共通部品は **`Game/Scene/Cockpit/`** に移した（HubMechModel を体なしで使う案は不採用）。`CockpitModel`（コクピット＋ハッチ。軸・座った目の位置もここ）と `CockpitLighting`（Hub/ から移動。引数は `CockpitModel&`）。`HubMechModel` は「本体＋CockpitModel」を持つ形。調整値は今までどおり Hub.json の `"cockpitLighting"` / `"mech"`（ハッチの角度）で、StagePlay も同じ `"cockpitLighting"` を読む
- **HUB を通らずに StagePlay へ来たとき（リトライ・デバッグの直接開始）は「雲の上」（S4）から始める**（§0 の「リトライはスタート演出を飛ばす」を変更）。ボス戦からのリトライはスタート演出なし。`StageStartHandoff` は StagePlay の Initialize で**必ず `Take` して捨てる**（古い値を拾わない）
- 三人称で映す自機は**新モデル**。カタパルトでは羽根は収納（見えない）、射出後に雲の上で展開。書き出し（射出の前傾姿勢・雲の上の飛行姿勢＋羽根）は別セッションで済み（`Resources/Models/Player/PlayerModel`・`PlayerWings`、使い方はメモリ player_mech_model）。**StageStartPart が演出専用の機体として体を持ち**（拡大 10.625、クリップ `PlayerModel_Catapult.anim` のループ）、ゲームの自機（player_）は演出の間は隠す。羽根はカタパルトでは収納＝読み込まない（雲の上の F6 で付ける）
- カタパルトの IBL は別セッションで作成済み：`Resources/Cubemaps/catapult_ibl.dds`（チェック未完了・赤ピンク）／`catapult_ibl_ready.dds`（完了・緑、F4 で差し替え）。撮影位置はカタパルトの原点＋(0, 12, 0)、平均の明るさ 0.25

**ゲーム（CG2_0_1.vcxproj と .filters に追記済み。フィルター `DirectXGame\Game\Scene\Cockpit` を新設）**
- `Game/Scene/StageStart/StageStartPart.{h,cpp}`＋`IStageStartHost`：スタート演出の段階 `Descent / Inspection / Launch / WhiteOut / CloudTop / Finished` と視点（一人称 / 三人称）。StagePlayScene が `private IStageStartHost` で実装（`SetStageStartPlayerPose`・`RestoreStageEnvironment`）。中身が無い段階は仮：機体確認は**決定キー（Enter）**で先へ、発進・白・雲の上はそのまま素通りしてレールへ（F4〜F6 で作る）
- `Game/Scene/StageStart/CatapultFacility.{h,cpp}`：カタパルト・液晶・射出口の光・リフト・固定台・縦穴の単位・ポイントライト 4 個・発光（Light 白 ×3、射出口 ×6、Neon 赤ピンク ×2、液晶は文字だけ光らせて進行方向へ流す）
- `Game/Scene/Cockpit/CockpitModel.{h,cpp}`（新規）・`CockpitLighting.{h,cpp}`（Hub/ から移動）
- `StagePlayScene`：`Phase::StageStart`（名前の表の都合で enum の最後）。演出中は `UpdateStageStart` / `DrawStageStart` だけ（レール・自機の操作・HUD・ステージの物は動かさず描かない。ポーズは効く）。終わったフレームはそのままレールへ進む。`HasBloomSources` / `DrawBloomSources` を足した。F4（デバッグのフェーズ送り）・シークは演出を打ち切る
- 入力アクション `ViewToggle`（V / パッドの Back）。`GameActions.h`・`KeyConfig.cpp`・`keyconfig.default.json`
- `StageStartHandoff` に目の位置・yaw・pitch・画角・平行光源（向き・色・強さ）・IBL のパスを足し、HubScene が切れ目のフレームの値を詰める
- `SceneRoutes.h`：`HUB` / `STAGESELECT` → `STAGEPLAY` を **None / None**（暗転しない差し替え）
- 調整値は StagePlay.json の `"stageStart"`（施設は `"facility"`）。ImGui は「StagePlay Tuning」→ Stage Start（Play From Descent (Phase) / Next State / Save Stage Start）

**③IN の降下**：カタパルトの縦穴の枠（単位 k の下の端 y = shaftBaseY 26 + 8k）でも、リフトの上面が枠の境目から `shaftPhase` 上にある高さから始める（既定は付け根から 2 単位上＝y 42〜50）。HUB と同じ位相なので板と光の帯の見え方がそろう。HUB から渡された速さのまま降り、最後の `brakeDistance`（14m）を smoothstep の形で減速して床（y=0）で止まる（速さ v·(1−smoothstep(u))、減速の秒 = 2·距離/v）→ 揺れ → `settleSeconds` で機体確認へ。目がカタパルトの天井（y 25）より下へ出たら IBL を縦穴の神殿の IBL からカタパルトの IBL へ替え、外の光（平行光源）は天井から床までで `hallSunScale`（0）へ弱める。施設はワールドの (0, −3000, 0)

**視点**：一人称は HUB から渡された目の位置・向き・画角のまま（機体は描かず、コクピットの内装と灯りだけ。ハッチは閉じ、六角形は晴れた状態＝Handoff の revealAmount）。三人称は機体の原点から `thirdPersonEye` (−9, 1.5, 24)（機体の右下前方の床近く。※機体の右は +X が正しい＝§2.5 の罠）→ `thirdPersonTarget` (0, 8, 0) を見上げる（2026-10-18 ユーザー指示で後方・左下から変更。発進で機体を追う向きの補間は F5）。降下中は一人称のまま、止まってから V で切り替え（切り替えは瞬時）。近いクリップ面は演出中 0.1（ステージは 0.5）

罠・注意（F4 以降へ）：
- **同期ロードの直後のフレームは dt が大きい**（ロードの間 HUB の最後の 1 枚が止まっている）。StagePlay の演出は dt を 1/30 秒で切り詰めている。切り詰めないと降下が飛んで切れ目で見え方がずれる
- **SetEnvironmentTexture は読み込まない**ので先に `TextureManager::LoadTexture`。カタパルトの IBL は Initialize で読んでおく（降下の途中で読むとカクつく）。有無は `AssetLocator::Exists`（pack の中にしか無い配布物があるため）
- ポイントライトは演出の間だけ借りる（カタパルト 4・コクピット 2）。終わったら返す（レールのエフェクトの分を残す）。共有の ModelInstance（コクピット・液晶の UV・縦穴の単位・固定台）は毎フレーム書き直し、終わりに元へ戻す
- HUB の降下中は機体の本体（HubMech）も描いているが、StagePlay の一人称では描かない。前を向いている限り本体は画角の外のはず（差し出した手は目から約 43° 下）だが、切れ目で何か消えて見えたら HUB の降下中も本体を隠す
- IBL を天井で切り替えるので、金属の映り込みが一瞬で変わる。目立つなら HUB の降下中からカタパルトの IBL にする
- Hub.json はまだ保存されていない（コードの既定値）。HUB の「Hub Tuning」で保存すると StagePlay のコクピットの灯りもその値になる
- 三人称の機体は player_ ではなく StageStartPart の `AnimatedObject3DInstance`（Draw の中でスキニングの CS を回すので、シーンの dynamicAnimated_ に入れなくても描ける）。ファイルが無ければ描かない。雲の上（F6）でゲームの自機へどう渡すか（自機のプレハブを新モデルにするか）は F6 で決める
- **2026-10-18 実機：三人称のカメラ (−9, 3, −22) が後ろの壁（z −14）の外に出て、壁の外側の面しか見えなかった** → `gen_catapult.py` の `BACK_Z` を −32 にして書き出し・cook・IBL を撮り直した（液晶の帯・給電ワイヤーの付け根も一緒に下がる。`StageStartGeometry.json` の cableAnchors z は −30.8）
- 縦穴は付け根から上 40m までしか置かないので、真上を見ると縦穴の上に StagePlay の空が見える（前を向いていれば見えない）
- 機体確認の入力（決定キー）は仮。F4 で機体確認の項目と入力アクションに置き換える
- `AnimatedObject3DInstance` を unique_ptr で持つ .cpp は `Primitive/PrimitiveMesh.h` を include する（暗黙のデストラクタが PrimitiveMesh の完全型を要る。無いと C2338 / C2027）

**F3 の続き（2026-10-18、実機で詰めた）**
- **機体の姿勢**：モデルのチャットが書き出し直したクリップ（`PlayerModel_Stand / Ignite / Catapult.anim`、呼吸なし。共有ノート player_model_export.md）を使う。降下・機体確認は `Stand`（ループ）→ `Enter(Launch)` で `Ignite`（0.5 秒・1 回）→ 止まったら `Catapult`（前傾の保持のループ）。最初と最後のコマを前後とそろえてあるのでフェードなし（`StageStartPart::PlayMechPose` / `UpdateMechPose`）。注意：`ReplaceAnimation` は呼ぶたびに .anim をファイルから読む（数十 KB）。カクつけば F5 で先読み
- **機体の前進量 `mechTravel_`**（+Z、m）：機体・コクピット（一人称の目も）・固定台（`CatapultFacility::SetClampTravel`）がこの分だけ前へ出る。**F5 は発進でこの値を増やすだけでよい**
- **三人称カメラ**：目 `thirdPersonEye` はカタパルトに固定（リフトの中心から）、注視点は機体から見た点を 3 つのキーで変える：始め（前進 0）`thirdPersonTarget` 見上げ → 真横（機体がカメラの z を通る＝前進量が目の z）`thirdPersonPassTarget` 足元 → 奥（真横から `thirdPersonFarDistance` 先）`thirdPersonFarTarget`。あいだは smoothstep。`thirdPersonTargetLag`（遅れ、既定 0。入れると機体が画面の進む側へずれる）。実機で詰めた値は StagePlay.json
- ImGui（Stage Start → View）：`Preview Travel (m)`（保存しない。F5 の前に見送りの画角を確かめる）・`Pose: Stand / Ignite`
- **射出口は空に開ける**（ユーザー決定。白い板＋ブルームだと機体が光に埋もれた）：施設の `exitOpenToSky`（既定 on）で `CatapultExitLight` を画面に描かない。奥に StagePlay の skybox が見える。穴のまわりは板を発光 RT にだけ弱く描いてにじませる（`exitSkyBloom` 0.15 倍）。白い板の版に戻すときのために、機体が近づくと板を弱める `exitDimNear` / `exitDimDistance` も残してある
- **射出口の向こうの雲海**（一人称だと空だけでは水色の板に見えたため）：`StagePlayScene::DrawStageStart` で、カタパルトを描いた後に**今のカメラを位置だけずらした仮のカメラ**で雲のレイマーチ（`StageEnvironment::DrawRaymarchClouds`）を描く。ずらす量は「射出口の床の中心 → レールの t=0 のカメラ位置（`RailStagePart::SampleCameraPathAtSec(0)`）＋ `skyAnchorOffset`」（`StageStartPart::GetSkyViewOffset`）。向き・画角が同じなのでトンネルの壁の深度で雲が止まり、穴からだけ見える。雲の流れも同じ仮の目の位置で `UpdateClouds`。**射出口の向こうは雲の上の場面（S4）と同じ景色**なので、F5・F6 で飛び出す先とそろう。`cloudsThroughExit` で切れる
- **HUB のコクピットの中では機体の本体を描かない**（全天周のモニターが外を映すと左右に腕・脚が映り込んだ。StagePlay の一人称も本体を描かないので切れ目でそろう）：`HubMechModel::SetBodyHidden`、`HubScene::ApplyPose` で `Cockpit` / `Descending` の間。その後 HUB の本体は新モデル＋胸の六角形のディゾルブに替わった（別セッション。17 番・18 番）
- 実機：切れ目の見え方は気にならない。**差し替えの同期ロードでカクつく**のだけが目立つ → F7

### 2.4 F4 で作ったもの（2026-10-19。**ビルド・実機確認済み**。表示板の UI もユーザー OK）

**決まったこと（2026-10-19 ユーザー）**
- 項目は **3 つ**：**照準**（マウス／右スティックを動かす）・**スラスター**（W/A/S/D の 4 方向を 1 回ずつ）・**武装**（射撃）。**POWER CABLE** は操作しない行で、最初から黄色の「ON-LINE」。F5 の切り離しで赤の「PURGE」にする（`LaunchControlBoard::SetState` の `cablePurged`）
- **翼は機械ではないので、翼にスラスターは付けない**。今の機体にスラスターが無いので、F4 では表示板のランプだけ反応する。**どこから噴かすか（背中・脚など）とエフェクトは F5 で決める**
- 表示先：**一人称はコクピットの中の宙に浮く板**（HATCH の表示板と同じ作り）、**三人称はカタパルトの中に立てたパネル**（画面の左側に見える所。最初は画面の右側の UI にしたが、機体と重なったので 2026-10-19 に変更）
- 3 つとも CLEAR → **液晶はパッと LAUNCH READY** に替わる → **ネオンは一度全部消え、機体の位置から射出口へ 1 列ずつ緑で点き直す**（固定台と機体より後ろの列は最初に点く）→ **奥まで点き切ったらブースト（エンジンを吹かす）の許可**＝表示板に LAUNCH READY と [SPACE] BOOST → SPACE で発進（Launch）。IBL は点き切ったときに `catapult_ibl_ready.dds` へ替える

**モデル（`gen_catapult.py`）**
- 斜めの面のネオンを**列ごとのマテリアル `NeonRow00`〜`NeonRow22`**（23 列、8m おき）に分けた。固定台は `Neon` のまま。中身は Neon と同じ（.mat も同じ）。`StageStartGeometry.json` の `catapult.neonRows`（`materials` と列の中心の `z`）に書く。書き出し → Catapult.gltf だけ cook。IBL は見た目が変わらないので撮り直していない。Catapult の描画は submesh 27（22 回増えた）
- 使わなくなった `Resources/Models/Catapult/Catapult_Neon.mat` が残っている（害はない）

**エンジン（ArcanaEngine への同期が要る）**
- `ModelInstance::SetTextureByMaterialName(マテリアル名, テクスチャ)`：.mat のパスにその名前を含む submesh のベースカラーを差し替える（読み込みもする。GPU の準備前は 0 を返す）。液晶の LAUNCH UNABLE ↔ READY に使う

**ゲーム（CG2_0_1.vcxproj と .filters に追記済み）**
- 入力アクション `Launch`（SPACE／パッドの A。回避と同じキーだが機体確認の間しか読まない）。`GameActions.h`・`KeyConfig.cpp`・`keyconfig.default.json`
- `Game/Scene/StageStart/LaunchChecklist.{h,cpp}`（新規）：項目の判定。照準＝マウスの移動量の合計（`aimDistancePx` 400px。2026-10-19 に 600 から）＋右スティック、スラスター＝W/A/S/D・左スティックの 4 方向、武装＝`Action::Fire` を `weaponShots`（1）回（2026-10-19 に 3 から）。**移動と照準は入力アクションを通さず直接読む**（ゲーム本体と同じ。Action はボタン入力だけ）。デモモードは `autoStartDelay`（1.2s）から `autoInterval`（0.9s）おきに 1 つずつ自動で進める（照準のゲージ・4 方向・射撃の数も途中を見せる）
- `Game/Scene/StageStart/LaunchControlBoard.{h,cpp}`（新規）：表示板。中身は RenderTexture（940×720。項目名とゲージの列の空きを詰めて幅 1024 → 940、2026-10-19 に縦を 640 から少し大きく、主な文字も 1〜2 割大きく）に 1 回だけ描き、同じ絵を `logo_plane.mesh`（タイトル・HatchSign と共有）の板 2 枚に貼る（文字だけ光る）。一人称は座った目からの宙に浮く板（`offsetFromEye` (0.12, −0.15, 0.62)・幅 0.62m）、三人称はカタパルトの中に据え付けたパネル。**置き場所は三人称のカメラ（前進 0 の構え）から見た画面の位置と距離で決める**（2026-10-19 ユーザーのスケッチ：画面の左上に余白を残して UI、右に機体。`panelScreenAnchor` (−0.36, 0.40)・`panelDistance` 20m・幅は画面の割合 `panelScreenWidth` 0.385（距離と画角からワールドの幅を出す））。向きは**カメラの目の位置へ向けて** `panelAngleOffsetDegrees` (0, −10, 0) ずらす（ユーザーが選んだ斜めの見え方。`panelFaceEye` を切ると画面と平行）。カメラは固定なのでパネルは動かない。行：00 POWER CABLE / 01 AIM CONTROL（MOUSE・ゲージ）/ 02 THRUSTER（W A S D のランプ：押している間は白、済んだら緑）/ 03 WEAPON（L-CLICK・回数）。右の箱は未完了が赤の CHECK（点滅）、CLEAR は**白地**に暗い文字（チラついて変わる）。下の段は SYSTEM CHECK n/3（黄）→ COURSE CLEAR（点け直し中）→ LAUNCH READY（緑地）＋ [SPACE] BOOST（黄地・点滅）。各行に日本語の小さい操作説明
- `CatapultFacility`：`ResetLaunchState` / `BeginReadySequence` / `AdvanceReadySequence` / `IsLaunchReady`。点け直しは 消える `neonOffSeconds`（0.4s）→ 列 z の点く時刻 = (z − `neonSweepOriginZ`(0)) / `neonSweepSpeed`(60m/s) で、`CockpitReveal::Flicker`（`neonFlickerSeconds` 0.25s）でチカチカして点く。消えている間はネオンの板の色を `neonOffColor`（0.06）まで暗くする（白の地が灯りで光って見えないように）。終わり（`Finalize`）で液晶のテクスチャ・ネオンの色を元に戻す（共有の ModelInstance）
- `StageStartPart`：機体確認の中の段階 `Checking → PowerUp → Ready`。表示板は機体確認に入って `boardAppearDelay`（0.3s）で出て、それまで入力を読まない。Ready で `Action::Launch` → `Enter(Launch)`。**決定キー（Enter）で進む仮の作りは消した**。デモモードは Ready から `attractLaunchWait`（1.5s）で自動で発進。`Update` は `InputActionMap*` ではなく `InputManager*` を受け取る。IBL はネオンが点き切ったら `catapultReadyIblPath`
- `StagePlayScene`：`DrawStageStart` の頭で表示板の RT を描く（その後ビューポートを戻す）。**デモモードの時間（`attractTime_`）をスタート演出の間は数えない**（数えるとカタパルトの上で HP 0・ポーズが走り、止まっていた）
- 調整値は StagePlay.json の `"stageStart"` の `"checklist"` / `"board"` / `catapultReadyIblPath` / `boardAppearDelay` / `attractLaunchWait`、`"facility"` の `readyNeonColor` / `readyNeonScale` / `neonOffColor` / `neonOffSeconds` / `neonSweepOriginZ` / `neonSweepSpeed` / `neonFlickerSeconds`。ImGui は Stage Start の「Inspection (F4)」・Checklist（Clear All）・Launch Control Board（RT の中身の小さい絵）・Facility の「Ready Sequence (F4)」（Begin / Reset）と、上の「Restart Inspection」

**実機で直したこと（2026-10-19）**
- 一人称の板が小さくて読めない → 幅 0.42 → 0.62m、目の前 0.62m のやや右下へ
- **ブルームで文字がつぶれた**（板全体を発光 RT に ×6 で書いていたので、白地・緑地・黄地の箱がにじんで文字が消えた。三人称の画面の UI も塗りの箱を光らせていて、さらにネオンのにじみが上から足された）→ 板の発光 RT の倍率 ×1.2・文字に足す明るさ 0.06、板の地の濃さ 0.85。三人称は画面の UI をやめてワールドのパネルにしたので、発光の層（`DrawTextGlow`）は使っていない
- 三人称の画面の UI が機体と重なった → カタパルトに立てたパネルへ（上）。最初はカメラの目へ自動で向けたが、小さく（幅 5m・遠い）、ビルボードのようで不自然だった → 向きを固定・幅 10m・より左（画面の左側）へ
- 向きを固定・幅 10m でもまだ小さく、画面の中ほどに見えた → 置き場所を画面の位置（左上）から計算する作りに（上）。幅 14m・−30° だと大きすぎて左が見切れた → 幅を画面の割合に、斜めを −10° に。それでも見切れて文字も小さかった（原因：カメラの目の位置へ向けると画面の端では透視で台形に歪む）→ 画面と平行に・幅 0.42・中心 (−0.48, 0.40)。見比べてユーザーは**目へ向けた斜めの角度（yaw −10°）の方を選んだ**ので戻し、見切れないよう中心を (−0.42, 0.40) に・パネルを縦長（1024×720）に・主な文字を大きく
- **Debug の始め**：HUB を通らずに来たとき（Debug の初期シーン STAGEPLAY）の始め方を `debugStart`（`cloudTop` / `descent` / `inspection`）に。**スタート演出を作っている間の既定は `inspection`**（降下を飛ばしてカタパルトで止まった所＝機体確認の頭。`StageStartPart::BeginInspection`）。**作業が終わったら `cloudTop` に戻す**。ImGui の Stage Start の「Debug Start (no HUB)」。Release と HUB から来たときは効かない（それまでの `debugDescentWithoutHandoff` は廃止）

罠・注意（F5 以降へ）：
- **三人称のパネルは画面の左上＝機体の頭の前方の高い所（カタパルトの座標でおよそ x 7・y 12・z 10）にある**。発進で前へ走る機体の肩・頭と重なるかもしれないので、F5 で発進の頭にパネルを消す（チラついて消える等）か確かめる
- 画面の UI にネオンのにじみをかぶせたくないときは、ポストエフェクトの後に描く口（`Scene::DrawAfterPostEffect`。崩壊の破片が使っている）がある。TextRenderer は深度を使わず出力も sRGB なので、そこで Flush できる
- ネオンの色は `SetEmissiveByMaterialName` の部分一致で付けるので、**`"Neon"` は `NeonRow00`… にも当たる**。列ごとに付ける今のコードでは問題ないが、`neonMaterial` を全体にまとめて付け直すと点け直しが消える
- 共有の ModelInstance（液晶・ネオンの色・表示板の板）は終わりに戻している。表示板の板は `logo_plane.mesh` で、テクスチャは使う側（タイトル・HatchSign・この板）が毎フレーム貼り直す前提
- 表示板の文字（日本語）は `TextRenderer` がその場でアトラスに焼く。初めて出る字があるフレームは少し重いかもしれない
- Launch に入ると表示板は Status::Launch（BOOST の黄地を点けたまま）で出し続ける。今は F5 が無いので次のフレームで消える
- **表示板の UI は 2026-10-19 にユーザー OK**
- 武装の確認で射撃しても弾は出ない（演出の間は自機を動かしていない）。弾やマズルの光を出すなら F5 と一緒に

### 2.5 F5 で作ったもの（2026-10-19。**ビルド・実機確認済み**。値は StagePlay.json の "stageStart"）

**決まったこと（2026-10-19 ユーザー）**
- **給電ケーブル**：太い赤の 1 本。付け根は今の箱のまま（`cableAnchors` の 1 つ目）、機体側は背中の金の丸い部品（`mixamorig:Spine2`＋ずらし）。**射出の途中（射出口までの 7 割）までつないだまま、伸びるゴムひものように機体についていき**、そこでパージ（表示板の POWER CABLE が PURGE）→ **螺旋にうねりながら・三人称のカメラの目の前を横切って**付け根の方へ縮む（参考：アニメのカタパルト発進のケーブル）
- **カタパルトの電気と SPACE は別のもの**：ネオンの点け直しと同時にカタパルトを充電（済んだら表示板に CHARGED と出すだけ。ゲージなし）。**SPACE はスラスターの出力**で、充電が済んでから受け付ける。長押しの間タコメーターが上がり、離すと下がる。100% で射出。充電が済んだらすぐ前傾（SPACE を待たない）
- **タコメーター**：一人称は確認パネルを左へ移して右に浮く板、三人称は画面の右下（スケッチ）
- **スラスター**：背中 2 基・ふくらはぎ 2 基。エフェクトは大・中・小の 3 つを Claude が JSON で作り、ユーザーが EffectEditor で直す流れ。**ポイント制**：ニュートラルは全基 1（中）、W は背中 2 基 +1、S は全基 −1、A は右 2 基 +1・左 2 基 −1、D は左 2 基 +1・右 2 基 −1、0（小）〜 2（大）でクランプ（斜めの入力が組み合わさる）。機体確認の間も噴かす。射出の SPACE は出力に合わせて小 → 中 → 大、射出中は大。一人称では噴かさない
- **電磁カタパルトの雷**：射出許可の前、緑のネオンの点け直しと一緒に溝に沿って射出口へ伸びる。点き切った後は溝で放電し SPACE で強く、射出中は固定台の足元。**漏電しているくらい大げさに・レール全体に電気が走っている感じ**。色は青白。機体が通り過ぎた所から速めに収まっていく（射出後にパッと消えない）。溝の底の給電の線は光らせない（雷が見えにくかった）
- **けり出し**：射出口に着く瞬間に `PlayerModel_Launch.anim`（沈む → 脚を伸ばしてけり出す）を 1 回、最後のコマ（飛ぶ姿勢）で止める。**Fly は使わない**。固定台はレールの終わりで止まり機体だけが飛び出す（前傾のままだと空気椅子に見えた）
- **射出口を出た後**：すぐ切り替えず見送る（三人称 1.8 秒＝機体とケーブル、一人称 1.0 秒＝空へ飛び出す）
- **一人称の射出口の光**：抜けた瞬間の白ではなく、**近づくにつれて全体が白っぽくまぶしく（真っ白にはしない）**、抜けたら目が慣れるように白が引いて空が見え、その後**パッと雲の上へ**。三人称は白なしでパッと切り替え。§0 の S3「白」は「まぶしさ」に変わった
- **速さの感じ**：一人称で画角を広げる（+15°）＋ラジアルブラー（**コクピットの内装にはかけない**）。射出口を抜けたら白が引くのと同じ時間で線形に戻す
- **スキップ**：HUB のリフトの降下中と StagePlay の降下・機体確認の間に **LSHIFT（パッド Y）1.5 秒長押しで雲の上へ**。UI は画面の右上に白い文字＋黒の縁取り（[LSHIFT] SKIP → 押している間は円形のゲージ＋ SKIP）。飛ぶときは白フェード
- **F6 への申し送り**：雲の上の最初のカメラは**機体から見て右上前方**から（ユーザーのスケッチ。§0 の「左上」から変更）→ カメラが回り込んでレールのカメラ → ゲーム開始

**エンジン（ArcanaEngine への同期が要る）**
- `PrimitiveMesh::UpdateVertices(const MeshVertex*, count)`：頂点数はそのまま中身だけ書き換える（ケーブル・雷）。バッファは 1 本なので同じフレームに違う形で 2 回は描けない
- `RadialBlurEffect`：深度のマスク `SetDepthThreshold`（深度がそれより手前の画素はぼかさず、平均にも混ぜない。0 で今まで通り＝HUB のブラーは変わらない）、`DepthAtDistance(距離, near, far)`、`InitializeDepth`（outline 用ルートシグネチャ＝color t0・depth t1）。`PostEffect.cpp` は RadialBlur をこれで作る（並び順は同じ）。`Resources/Shaders/PostEffect/Filters/RadialBlur.PS.hlsl`（Release は .cso を作り直す）

**モデル**：`gen_catapult.py` の `build_groove_inside` で溝の底の線を `Light` → `MetalDark`。書き出し → `Catapult.gltf` と `StartLift.gltf` だけ cook（寸法の JSON は変わらず、IBL は撮り直していない）

**ゲーム（CG2_0_1.vcxproj と .filters に追記済み）** すべて `Game/Scene/StageStart/`
- `LaunchCable`：Verlet のひも（32 点）＋筒のメッシュ（12 角）。陰影（空と床・上からの光・つや）は頂点色に焼く。長さは前進 0 のときの距離 × slack、機体が離れると距離 × stretchSlack まで伸びる（細くなる）。パージ後は曲げの硬さ（1 つ飛ばしの距離）・螺旋の打ち出しと波（ケーブルの向きに直交する面で回す）・カメラの側へ引き寄せる力（sweep）で縮む。調整値 "cable"
- `CatapultLaunch`：充電（chargeSeconds）→ CHARGED → SPACE の出力（上がる・下がる秒）→ 100% で射出。前進量＝射出口 160m ×（t / launchSeconds）^launchExponent、射出口を過ぎたら最後の速さ。cablePurgeRatio でパージ。調整値 "launch"
- `LaunchTachometer`：RenderTexture 600×600 の板 2 枚（一人称＝確認パネルの右、三人称＝画面の右下・カメラから 3m）。LED のセグメントの弧（緑 → 黄 → 赤）・点の針・回転数・%・STANDBY / HOLD [SPACE] / LAUNCH。調整値 "tachometer"
- `MechThrusters`：4 基をボーン（背中＝Spine2 ±1.3m・後ろ 2.2m、ふくらはぎ＝LeftFoot / RightFoot から上 1.5m・後ろ 1.6m）に付けて EffectManager で再生、大きさが変わったら止めて別の大きさを再生。エフェクトは `Resources/Json/Effects/Thruster_S/M/L.json`（外の炎の筒＋芯＋噴き出し口の光、Add＋ブルーム、ループの周期を長くして揺らぎは UV スクロール。作り直しは scratchpad の gen_thruster_effects.py 相当）。調整値 "thrusters"
- `CatapultLightning`：雷 1 本＝折れ線（12 区間、0.035 秒ごとに描き直し）をカメラへ向けた帯（芯だけ不透明）にし、最大 600 本を 1 つの動的メッシュ・加算で 1 回で描く（発光パスにも）。溝の底を縦に走る長い雷（4〜14m）・溝から跳ね上がる弧・点け直しの先頭・固定台の足元・後ろに残る放電。射出後は溝を 96 に区切って固定台が通った時刻を覚え、時定数 0.35 秒で間引く。調整値 "lightning"
- `StageStartSkip`：長押しの判定と右上の UI。HUB と StagePlay で共有するので調整値は `Resources/Json/Tuning/StageStartSkip.json`
- `LaunchControlBoard`：下の段の右に CHARGING… / CHARGED、一人称の板を左へ、WEAPON の L-CLICK を大きく・ランプを横に、パネルを画面の位置から置く `PlaceOnScreen` を共有
- `CatapultFacility::GetSweepFrontZ`（点け直しの先頭）、`StageStartGeometry` に溝の寸法（railX・grooveHalfWidth・grooveDepth・liftGrooveStartZ）と Handoff の `skipToCloudTop`
- `StageStartPart`：`Update`（進行とカメラの構え）と `LateUpdate`（物の行列。シーンがカメラの行列を作った後）に分けた。三人称のパネルは射出の 0.15 秒後に消す。一人称ではケーブル・スラスターを描かない。`DrawScreenOverlay`（まぶしさ・スキップの UI と白）・`UpdateOverlay`
- 入力アクション `SkipIntro`（LSHIFT / パッド Y）。`HubScene` は降下中のスキップで Handoff に印を付けて白フェード（`ChangeScene(..., Fade, Fade)`）で StagePlay へ。`StagePlayScene` は演出の間も `UpdateGlobalEffects` を回す
- ImGui（Stage Start）：Launch (F5)（充電・出力・加速・パネル・見送り・画角・ブラー・まぶしさ・けり出し・固定台・Thrusters・Lightning・Tachometer）、Skip、Power Cable（Purge / Reconnect）、Inspection の **Hold Checking**（全部 CLEAR でも先へ進めない。スラスターの確認用・保存しない）、View の Pose: Launch
- Debug の始め（`debugStart`）は cloudTop に戻した（コードの既定値と StagePlay.json）

罠・注意（F6 以降へ）：
- **機体は +Z を向き、左手系なので機体の左は −X・右は +X**（§2.3 の「機体の右は −X」は誤り。背中のスラスターの左右がこれで逆になっていた）
- **Object3DInstance::Update はその時のカメラで WVP を作る**。カメラの行列を作る前に物を Update すると 1 フレーム前のカメラになり、速く動くと一人称のコクピット（椅子）が前へずれて描かれた → `LateUpdate`
- 一人称でケーブルを描くと、前傾で背中の付け根が目の位置に入り込み、グレーの差し込み口が画面を覆ってちらついた
- 三人称のカメラは床から 1.5m なので、画面の下に置くパネルは遠いと床に埋まる（タコメーターはカメラから 3m）
- ボーンからのずらしは 18m に拡大した機体の表面より外へ（背中 Spine2 から後ろ 1.3m・ふくらはぎ 0.8m では胴体・脚に埋もれて光が隠れた）
- **エフェクトの粒子はループの頭に 1 回しか出ない**（EffectInstance のループは周期ごとにレンダラを作り直す）。続けて噴く物は粒子に頼らず、長い周期＋UV スクロールで揺らす
- `PlayAnimation` は呼ぶたびに .anim を読む（数十 KB）。けり出しでカクつけば先読みを足す（今は目立たないので未対応）
- 板のモデル（logo_plane.mesh）は確認パネル・タコメーター・タイトル・HatchSign で共有。テクスチャは描く直前に貼る（描くときに引かれる）
- 雲の上の場面は F6。今は CloudTop に入った次のフレームでレールへ渡る（スキップの白フェードはレールに入っても開き切るまで StageStartPart が描く）
- WhiteOut は「パッと切り替える」区切りとして残っている（今は 1 フレームで CloudTop へ）

### 2.6 F6 で作ったもの（2026-10-19。**ビルド・実機確認済み、ユーザー OK**。値はコードの既定値と StagePlay.json の "cloudTopIntro" / "playerWings" / "player.look" / "cloudFlow" / セクションの "iblPath"）

**決まったこと（2026-10-19 ユーザー）**
- 雲の上の最初のカメラは**機体から見て右上前方**（スケッチ。§0・§3.3 の「左上」から変更）→ **機体の右側を回り込んで**レールの t=0 のカメラへ
- **ゲームの自機（player プレハブ）を新モデル（PlayerModel、大きさ 1）にした**。雲の上から先は演出の機体ではなく player_ 自身を映す（演出の機体 10.625 倍はカタパルトを片付けるときに消える＝「白が開けたらゲームの大きさに戻す」は、カットでモデルごと替わる形になった）。姿勢はレールでは **Launch の最後のコマ（飛ぶ姿勢）で止める**（演出の機体の最後の姿勢と同じ。Fly は使わない）。**ボス戦は Stand**
- **羽根は player_ の mixamorig:Spine2 に付ける**（PlayerWings。BoneSocket のずらしは player_model_export.md）。雲の上で **Deploy＋付け根から現れるディゾルブ**（HUB のセッションで入った `kDissolveSphereGrow`。Spine2 を中心に半径を広げる。Material は広げていない）。縁は発光パスで光らせる。**ボス戦に入ったら Stow＋先から消えるディゾルブ**で収納（見えない）。ボス戦からのリトライは最初から収納
- §1 の既定どおり：回り込みの間も**レールは t=0 から進め**、**操作を受け付けるのは回り込みが終わってから**

**流れ**：射出の後（WhiteOut）・スキップ・HUB を通らずに来たとき（リトライ・デバッグの直接開始）は `StageStartPart` の CloudTop → `Finish()`（カタパルトを片付けてステージの環境へ）→ **`IStageStartHost::BeginCloudTop()`**（新設）→ StagePlayScene が自機の姿勢・羽根の展開・回り込みを始める。**雲の上の場面は Phase::Rail で演じる**（レール・自機の配置・空・雲はいつもの道中と同じ処理）。一人称で来ても雲の上は三人称（ゲームのカメラ）

**ゲーム（CG2_0_1.vcxproj と .filters に追記済み）**
- `Game/Scene/StageStart/CloudTopIntro.{h,cpp}`（新規）：回り込みのカメラ。毎フレーム、レールのカメラ（位置・向き・画角）が決まり自機をその前に置いた後で `Apply` → **レールのカメラの向きの空間**（右・上・前。カメラと同じ Rx·Ry·Rz）で、自機の胴（`focusHeight` 0.9m 上）を中心に方位・仰角・距離を補間してカメラを上書きする。始め＝方位 35°（正が右）・仰角 20°・6m・画角 50°、終わり＝そのフレームのレールのカメラを同じ注視点から見た方位・仰角・距離（右側を回るので方位を増やす向きに合わせる）。位置は smootherstep、距離は比で補間。向きは注視点を見る → 回り込みの `lookBlendStart`（0.55）から後でレールのカメラの向きへ。**終わりはレールのカメラと位置・向き・画角が一致**するので切れ目なし。`hold` 0.6s（始めの構えで羽根が開き始める）＋ `orbit` 3.0s。羽根は入って `wingDeployDelay` 0.2s で展開。調整値 "cloudTopIntro"
- `Game/Scene/StageStart/PlayerWingUnit.{h,cpp}`（新規）：羽根のモデル・ソケット・Deploy / Stow・ディゾルブ（`dissolveInSeconds` 1.0・`dissolveOutSeconds` 0.8・`radiusMax` 1.4m×体の拡大率・縁 0.06m・縁の色 (1.6, 2.2, 3.0)）。状態 Hidden / Deploying / Deployed / Stowing。調整値 "playerWings"
- `StagePlayScene`：`BeginCloudTop`・`ApplyPlayerPose`（レール＝Launch の最後のコマ、ボス戦＝Stand。Initialize の終わり・OnAfterSceneLoad・ボス戦の出入りで呼ぶ）。回り込みの間は**入力を止める**（`actions` をバインドの無い入力マップに差し替え・移動 0・`IsActionLocked`・レティクルは中央で描かない・自機はレールの前を向く）。**敵の出現位置はレールのカメラで決める**（`UpdateWaveAndEnemies` の間だけ `UseRailPose` → `UseIntroPose`）。羽根は武器の後で Update、`DrawDynamicAnimated` の後で Draw、ディゾルブの縁は `DrawBloomSources`。レールで羽根が Hidden なら開いた形で付ける（F4・シークで演出を飛ばしたとき）。デモモードの時間は回り込みの間も数えない。シークで回り込みを打ち切る
- `StageStartPart`：CloudTop で `Finish()` の後に `host_->BeginCloudTop()`
- `Resources/Json/Prefabs/player.json`：モデルを `Resources/Models/Player/PlayerModel/PlayerModel.mesh` に（コライダー・武器のボーン mixamorig:RightHand はそのまま）
- ImGui（StagePlay Tuning）：**Cloud Top Intro (16 F6)**（Play From Cloud Top＝シーク 0 → 雲の上から、Save Cloud Top、調整欄、Player Wings の Deploy / Stow / Show Deployed / Hide）

**エンジン（ArcanaEngine への同期が要る）**
- `AnimatedObject3DInstance::SetWorldMatrixOverride` / `ClearWorldMatrixOverride`（Object3DInstance と同じ）。`Update` と `GetJointWorldMatrix` が上書きを使う。羽根を `BoneSocket::World()` にそのまま置くため

**実機で見てほしい所**
- 始めの構え（右上前方・6m・50°）と回り込みの速さ・向きの移り方。終わりでレールのカメラへつながるか（画角 50° → レールの狭い画角へ同時に寄る）
- 羽根の付き方（Spine2 のずらし）・ディゾルブの半径（全部が出切るか）・縁の色
- 自機の大きさ（walk.mesh とほぼ同じ 1.69m）と飛ぶ姿勢（40° 前傾）がレールで見やすいか。Launch の最後のコマの Hips のずれでコライダーと見た目がずれていないか
- ボス戦の Stand と羽根の収納

**質感の解き方（まとめ。2026-10-19 F6 で決着。雲の上・道中で PBR の物の色がおかしいときはまずここを読む）**

| 症状 | 原因 | 解き方（決定） |
|---|---|---|
| 金・白・羽根が青くつぶれる | **IBL が景色と合っていない**。背景用の空（title_clear_sky.dds）は水平線より下も濃い青なのに、雲の上では下は白い雲。金属は「視線を反射した向き」を映すので、上から見ると天頂の濃い青、下から見ると下の青を映す | **映り込み専用の IBL を景色に合わせて作る**（タイトルの title_clear_sky_ibl と同じ考え方）。`gen_title_sky.py --ibl --ground 0.78,0.8,0.84 --ground-blend 0.05` → `stage_cloudtop_ibl.dds`（下が雲の白）。セクションに**背景の空と別の `iblPath`**（0 秒＝cloudtop、66 秒＝title_clear_sky_ibl、120 秒は夜空を引き継ぐ） |
| IBL を切る／下げると暗い・平行光源を上げると質感が悪い | 金属（金属度 0.976）は IBL の映り込みが見た目のほとんど。IBL なしでは拡散が無く黒い。平行光源を上げると他の物も明るくなり、ハイライトだけ立つ | **光を足して直さない**。体は IBL を残して 0.5（`player.look.environmentCoefficient`）・質感は .mat のまま |
| IBL を白一色にすると金属感が消え、黒い関節が真っ白 | 金属は映った物がそのまま色になる。一色の IBL は濃淡が無い | 白一色は不採用（`stage_white_ibl.dds` は ImGui の候補に残しただけ） |
| 羽根だけ青い・暗い | 羽根のテクスチャは平均 0.5 の灰色で、金属度 0.45 だと空を鏡のように映す | **羽根だけ環境光を受けにくく**：金属度 0（上書き）・粗さ 0.6・環境光 0.3。明るさは**地の色の倍率 `albedoGain` 3.2**（テクスチャの色×倍率。陰影と模様が残る。PBR の albedo は飽和させていない）＋**少しだけ下地の発光 0.08**（発光は光の向きもテクスチャも関係なく同じ白を足すので、上げすぎると陰影・模様が平らになる） |
| 被弾の赤点滅が青く見える | 点滅が色を**掛ける**作り。青い新モデルに赤を掛けるとほぼ黒になり、白のコマ（素の青）だけが見えた。しかも部位 0 しか変えていなかった | 色のコマは**発光を足す**（被弾＝赤・回避無敵＝水色、`damage.blinkEmissive` / `dodgeBlinkEmissive`）。色・発光・環境マップ・金属度の設定は**全部の部位**に（エンジン） |

調整場所：StagePlay Tuning → Player の「Look (material)」（体）、Cloud Top Intro (16 F6) → Player Wings（羽根）、Stage Environment のセクションの「IBL」。

**F6 の続き（2026-10-19、ビルド・実機を見て直した経過。結論は上の表）**
- **雲が止まって見えて、自機が静止したまま羽根を開いて始まるように見えた** → 雲海を**自機の最初の進行方向と逆へ流す**（ユーザー指示）。エンジンの `CloudRaymarcher::SetExtraWind`（Params の風に足す。大きい形・もこもこ・マスクを同じだけ流す＝形を保ったまま動く）。`StageEnvironment` の `"cloudFlow"`（speed 60m/s、ステージ fadeStartSec 40〜fadeEndSec 48 秒で 0 へ＝縦穴の降下の前に止める）と `SetCloudFlowDirection`（StagePlayScene の `RebuildCloudShaft` でレールの 0 秒 → 5 秒の XZ の向き）。ImGui は Raymarch Clouds の「Flow」。カタパルトの射出口から見える雲も同じく流れる。遠景の雲（CloudLayer）と 3D ノイズの侵食（erosionWind×時間）は流していない
- **被弾のときに古い人型（walk.mesh）が出た**＝ジャスト回避の分身（水色の半透明）が walk.mesh のままだった → 分身を `AddDynamicAnimated` の新モデルに（自機と同じ Launch の最後のコマ・向き・大きさ）。`jdClonePath_` の既定と StagePlay.json の `clonePaths` を PlayerModel に
- 同時に**点滅（SetMaterialColor）が部位 0 しか変えていなかった**のを直した（エンジン：`AnimatedObject3DInstance` の `SetMaterialColor` / `SetEnvironmentCoefficient` / `SetUseEnvironmentMap` を全部の部位に。新モデルは 12 部位）
- **羽根が真っ青**（金属度 0.45 で青空の cubemap を強く映す）→ 羽根の `environmentCoefficient` 0.35（"playerWings"、ImGui の Player Wings）
- エンジン（ArcanaEngine への同期が要る）：`CloudRaymarcher.{h,cpp}`・`AnimatedObject3DInstance.{h,cpp}`（全部位の色・環境マップ・発光）
- **羽根が黒くなった**（環境光 0.35 倍で空からの光ごと消えた）→ 環境光は 1.0 に戻し、**羽根の金属度を 0.1・粗さ 0.45 に上書き**（"playerWings" の metallic / roughness / environmentCoefficient。青かったのは金属度 0.45 で青空を鏡のように映していたため）
- **被弾の点滅が青く見えた**（色を掛ける作りなので、青い新モデルに赤 (1,0.3,0.3) を掛けるとほぼ黒になり、白のコマ＝素の青だけが見えた）→ 色のコマは**発光を足す**：被弾＝赤 (0.9,0.08,0.05)、回避無敵＝水色 (0.15,0.55,0.9)。StagePlay.json の "damage" の blinkEmissive / dodgeBlinkEmissive、ImGui は Damage / Invincibility。エンジンに `AnimatedObject3DInstance::SetEmissive` / `GetEmissive`（全部の部位）
- **羽根も点滅**：羽根は毎フレーム体の色（半透明）と発光を写す
- **それでも羽根が青く、体の金も青でつぶれていた**（空の cubemap は水平線より下も濃い青。テクスチャは羽根の平均 RGB 128/131/140 のほぼグレー）→ **ユーザー案：自機と羽根の IBL を切り、平行光源（雲の上は白）で照らす**。IBL なしでは金属度 0.976 の拡散が無く黒くなるので、体の金属度 0.5・粗さ 0.4 に上書きし、影の側が真っ黒にならないよう弱い白の下地（発光）0.06 を足す。羽根は IBL 0・金属度 0.1・粗さ 0.45・下地 0.12。点滅の発光は下地に足す（羽根にも `SetBlinkGlow` で渡す）。調整値は StagePlay.json の `player.look` と "playerWings"、ImGui は Player の Look と Player Wings。エンジンに `AnimatedObject3DInstance::SetMetallicRoughness`（全部位）
- **IBL を切ると平行光源 1 では暗く、5 に上げても質感が悪い・IBL を付けると金と白が青でつぶれる**（2026-10-19 実機）→ 根は「IBL が景色と合っていない」こと（雲の上なのに水平線より下が濃い青の背景用の空をそのまま映している）。**タイトルの IBL 専用版（gen_title_sky.py --ibl）と同じやり方で、雲海用の IBL を作った**：`gen_title_sky.py` に `--ground R,G,B` / `--ground-blend Z` を足し、`--ibl --ground 0.78,0.8,0.84 --ground-blend 0.05 --export Assets/stage_cloudtop_ibl.hdr`（Blender 4.4）→ `convert_hdr_to_dds.py` で `Resources/Cubemaps/stage_cloudtop_ibl.dds`。**ステージのセクションに背景の空と別の `iblPath`**（空なら前のセクションを引き継ぐ、空を替えたセクションでは空と同じ）を足し、StagePlay.json の 0 秒＝`stage_cloudtop_ibl.dds`、66 秒（雲の下・大河）＝`title_clear_sky_ibl.dds`（下が暖色の灰色）。IBL は `StageEnvironment::Initialize` で先に読む。`Reset` は同じでも貼り直す（スタート演出がカタパルトの IBL に替えた後に呼ばれるため）。ImGui はセクションの「IBL」
- それに合わせて自機・羽根は **IBL 1・モデルの元の質感（上書きなし）・下地 0 に戻した**。金属度・粗さの上書き（`overrideMaterial`）と下地（`baseGlow`）は調整用に残す
- **上から見ると体も羽根も真っ青のまま**（金属は視線の反射の向きを映す。上から見ると天頂の濃い青を映す）、低空でも羽根が青い → **ユーザー指示で、道中を通して IBL を真っ白（線形 1.0 一色）に**：`Assets/stage_white_ibl.hdr`（Python で RGBE を直接書いた 2048×1024）→ `Resources/Cubemaps/stage_white_ibl.dds`。StagePlay.json のセクション 0・66・120 秒の `iblPath` を白に（54 秒は引き継ぎ）。ボス戦は道中の IBL のまま（空のクロスフェードは IBL を替えない）。`stage_cloudtop_ibl.dds` は ImGui の候補に残した
- **白一色の IBL は IBL なしとほぼ変わらず、金属感が消え、関節（黒い金属）が真っ白になった**（金属は映った物がそのまま色になる。白一色だと濃淡が無い）→ **IBL は雲海用に戻した**（0 秒＝stage_cloudtop_ibl、66 秒＝title_clear_sky_ibl、120 秒は夜空を引き継ぐ）。**羽根だけ環境光を受けにくく**：金属度 0（上書き on）・粗さ 0.6・環境光 0.3・下地の白 0.1（"playerWings"、2026-10-19 ユーザー了承）。体は IBL 1・元の質感。`stage_white_ibl.dds` は ImGui の候補に残した
- 体の IBL を 0.5 に（ユーザー）。羽根は平行光源 1 では暗い → **下地（発光）は光の向きもテクスチャも関係なく同じ白を足すので、陰影が薄く模様も白で飛ぶ**。代わりに**地の色の倍率 `albedoGain` 1.6 → 3.2（ユーザー）**（Material の color に掛ける＝テクスチャの色×倍率。PBR の albedo は飽和させていないので 1 を超えて効く。陰影と模様は残る）。それでも暗いので下地を少し（0.08、ユーザー指示）。点滅の半透明は体の色の α を写す
- 罠：`convert_hdr_to_dds.py` は最後に `input()` で止まる（パイプで回すと終わらない。DDS はできている）
- 罠：配布物（Release の pack）に `stage_white_ibl.dds` / `stage_cloudtop_ibl.dds` を入れるには pack を作り直す（メモリ release_packaging）
- 罠：分身はジャスト回避のたびに PlayerModel を 4 つ読み込む（.mesh の読み込み。テクスチャは自機と共有のはず）。スローの間なので目立たなければよいが、カクつけば先読み（使い回し）にする

罠・注意（F7 以降へ）：
- **回り込みの間の camera_ は回り込みのカメラ**。レールのカメラで決めたい物（敵の出現位置＝`CameraOffsetToWorld`）は `UseRailPose` で一時的に戻す。他にレールのカメラを前提にする処理を足したら同じようにする
- 自機の配置（カメラの前の `playerLocalOffset_`）はレールのカメラで済ませてから上書きしている。上書きは Apply*Camera（精密・ジャスト回避・必殺技）の後。回り込みの間は入力を止めているのでそれらは動かない
- **ジャスト回避の分身は walk.mesh のまま**（StagePlay.json の `clonePaths`）。自機と見た目が違う → 新モデルにするか決める（別の作業）
- 羽根は 33 万頂点のスキニングを毎フレーム回す（開き切った後も）。重ければ ArcanaProfiler で測ってから、止まっている間はスキニングを飛ばす・頂点を減らす（rig_player_mech.py の --wings に Decimate）
- 羽根はシャドウ・大河の反射（`RiverWater::RenderReflection` は dynamicAnimated_ だけ）に入っていない
- 羽根の発光（縁）はディゾルブの間だけ。`HasBloomSources` はその間 true になる
- 新モデルはクリップが複数あり既定のアニメが付かない → player_ を作り直したら `ApplyPlayerPose` を呼ぶ（呼ばないと T ポーズ）
- debugStart は cloudTop のまま

### 2.7 ゲーム中の自機のスラスター（2026-10-20。**コードまで・ビルド未確認**。値はコードの既定値と StagePlay.json の "playerThrusters"）

**決まったこと（2026-10-20 ユーザー）**
- カタパルト（§2.5）と**同じ 4 基・同じポイント制**をゲーム中の自機（player_）にも付ける。ゲームでは W が「画面の上へ」だが、**割り当てはカタパルトと同じ**（W＝背中 2 基 +1、S＝全基 −1、A＝右 2 基 +1・左 2 基 −1、D＝その逆）
- **ボス戦も同じ**ように噴かす（地上で向きや動きが違うので、ボス戦をちゃんと作るときにスラスターも一緒に直す）

**作り**（新しいファイルなし）
- `MechThrusters` をそのまま使う。`Preset::Player`（コンストラクタの引数）で既定値を変える：エフェクトは `PlayerThruster_S/M/L`、ずらしは演出の機体の 1/10.625、`followBody` on
- `followBody`：ずらしと噴く向きを機体の回転（`GetRotate`、インスタンスの世界行列と同じ作り方）で回す。噴く向きは「ずらしの角度で回した -Y → 機体の回転」の向きへ、エフェクトの -Y を最短の回転で向けたオイラー角（筒は Y まわりに対称なのでロールは問わない）。カタパルトは off のまま（今までと同じ）
- `FromMoveAxis(x, y)`：移動の量（WASD＋左スティック、-1..1）の各軸が `moveThreshold`（0.3）を越えたらその向きを押したとみなして `FromMove` へ
- エフェクト `Resources/Json/Effects/PlayerThruster_S/M/L.json`：Thruster_S/M/L の筒の半径・長さ・ずらし・噴き出し口の光の大きさを 0.12 倍（scratchpad の gen_player_thrusters.py 相当）。見え方は EffectEditor で直す
- `StagePlayScene`：`playerThrusters_` を値のメンバーで持つ（Initialize の前に LoadTuningFromJson が読むため。Initialize は触っていない）。移動の入力（必殺技・回り込みの間は 0）を `playerMoveInput_` に覚え、羽根の Update の後で `Update`。**自機を描かない間（スタート演出・ジャスト回避の分身）は止める**。雲の上の回り込みの間は入力 0＝ニュートラル（全基が中）。リトライ・シーン切り替えは Finalize の `EffectManager::StopAll` で止まる。デモモードは入力が無いのでニュートラル
- ImGui（StagePlay Tuning）：**Player Thrusters**（今の入力・噴いている大きさ・しきい値・Follow Body・ずらしと角度）。Save で StagePlay.json の "playerThrusters" に書く

**実機で見てほしい所**
- 大きさ（0.12 倍）と付く位置（背中 ±0.12m・後ろ 0.21m、ふくらはぎ 後ろ 0.15m）。体に埋もれていないか
- レールで機体が向きを変えたときに噴く向きが付いてくるか（後ろ下へ）
- ボス戦の Stand の姿勢での見え方

### 2.8 F7 裏でのロード（2026-10-20 完了。**ビルド・実機確認済み、ユーザー OK「ほぼ気づかなくなった」**）

**測った値（差し替えで画面が止まっていた時間。`profile.log` の `LOAD kind=scene_change`）**

| 構成 | 止まった時間 | うち Initialize | CPU が動いていた時間 | 備考 |
|---|---|---|---|---|
| Debug（2026-10-20_001415） | 2,647 ms | 2,546 ms | 2,391 ms | FS・デバッグレイヤー。シェーダの実行時コンパイルが約 1.3 s（WaterSurface.PS を 3 回 ≈1.0 s、CloudRaymarch.PS ≈0.3 s。ログの時刻から） |
| Development（2026-10-20_001557） | **447 ms** | 433 ms | **188 ms** | pack＋DirectStorage・.cso。残りの約 260 ms は待ち（ファイル・DirectStorage・転送） |

- Debug の起動は StagePlay から始まるので、HUB → StagePlay の時はテクスチャ・モデルがもう読まれている。タイトル → HUB → StagePlay（Development）が本番と同じ「初めて読む」状態
- 内訳を見るための区間を入れた（下の「計測」）

**段階A の後（2026-10-20 実機。Development、タイトル → HUB → 降下）**：止まる時間 410 → **305 ms**（まだ一瞬カクつく）。先読みは 235 ms（シェーダ 8・テクスチャ 37・モデル 13）で降下中に終わり、差し替えのシェーダは全部キャッシュ。残りの内訳（ms）：

| 区間 | 段階A の前（114639） | 段階A の後（120823） |
|---|---|---|
| StagePlay/StageStart | 86 | 60 |
| StagePlay/PlayerWings | 64 | 57 |
| StagePlay/SceneJson | 97 | 71 |
| SceneLoad/DStorageWait | 62 | 21 |
| StagePlay/RaymarchClouds | 12 | 2 |
| そのほかの区間の合計 | 約 50 | 約 25 |
| 最初のフレームの描画 | 10 | 31 |

残りは**アニメーションするモデルを作る 3 区間**（カタパルトの機体・羽根・自機・分身）。かかった時間のわりに CPU が少なく、リソースの作成が多い形 → 次の 2 つを直した（2026-10-20、コードまで・ビルド未確認）：
- **`AnimatedObject3DInstance::Initialize` が骨のデバッグ表示の球を関節の数だけ作っていた**（球 1 つに GPU バッファ 4 つ。`USE_IMGUI` は Development でも定義されるので、表示を付けなくても毎回）→ 表示を付けた最初のフレームに作る（`EnsureDebugSpheres`。エンジン、ArcanaEngine への同期が要る）
- マニフェストを読むたびに上書きしていた（雲の上から始めた時と HUB から来た時で読む物が違い、最後の方だけ残る）→ 今のファイルに無い物だけ足す。作り直すときはファイルを消す
- **その後（2026-10-20 実機、Development、121951）**：止まる時間 305 → **183 ms**（Initialize 130・最初のフレームの描画 32・残り）。PlayerWings 57 → 6、StageStart 60 → 29、SceneJson 71 → 42、DStorageWait 21 のまま、そのほかの区間は合わせて約 25。デバッグの球が大きかった
- まだ 183 ms（60 fps で約 11 フレーム）止まる。残りはアニメーションするモデルの作成（StageStart・SceneJson の自機と分身）と、その頂点・スキンを DirectStorage で読む待ち（DStorageWait）、最初のフレームの描画 → **段階B**（アニメーションするモデルのデータのキャッシュと先読み）で減らせる見込み

**決まったこと（2026-10-20 ユーザー）**
- 雲抜け中のストリーミング（11 番 L9）でも裏で読むので、今ここで裏で読む仕組みを作る
- 何を読むかは手で書かず、**シーンを読んだときに実際に読まれた物を記録して（マニフェスト）先読みに使う**
- HUB は先読みが終わるまで縦穴を降り続け、終わったフレームで差し替える（位相はそのフレームの値を `StageStartHandoff` で渡す）。待つのは `changeSceneTime` から `maxPreloadWait`（10 秒）まで。過ぎたら同期ロードで差し替える

**作り（段階A）**
- 計測：`StagePlayScene::Initialize` を `LOAD_PHASE("StagePlay/…")` で 13 区間（Tuning / Disruptor / SkyEnv / RailStage / RaymarchClouds / BossStage / BossWater / RiverWater / StageStart / PlayerWings / UI / SceneJson / PlayerWeapon）に区切った。`SceneManager::LoadCurrentScene`（即時切り替えとトランジションの 2 か所の読み込みを 1 つにまとめた）が、読み込みの間に閉じた区間を `LOAD kind=scene_phase scene=… name=… wall_ms= cpu_ms=` で、シェーダの取得を `LOAD kind=scene_shaders loaded= cache_hits= load_ms=` で profile.log に出す。`SceneLoad/PreloadRemainder`（先読みの残り）・`SceneLoad/DStorageWait`（バッチの待ち）も出る。区間の外（ハンドオフ・`ApplyPlayerPose` など）は `SceneLoad:STAGEPLAY` との差
- **シェーダのキャッシュ**（エンジン）：`DirectXCore::LoadShaderBlob` が「.hlsl のパス｜プロファイル」でバイナリを持ち、シーンをまたいで使い回す（mutex つき）。Debug は .hlsl の更新時刻が変わったらコンパイルし直す。作り直した古い blob は終了まで持つ（呼び出し側が持ち続けていても壊れない）。累計 `GetShaderLoadStats`
- **`ScenePreloader`**（エンジン・新規 `GameEngine/Scene/ScenePreloader.{h,cpp}`、シングルトン）：
  - 記録：Debug で `SceneManager::LoadCurrentScene` がシーンの Initialize を `BeginRecording` / `EndRecording` で囲む。`TextureManager::LoadTexture(Linear)`・`ModelManager::LoadModel`・`DirectXCore::LoadShaderBlob` の「読んだら知らせる」関数（`SetLoadObserver` / `SetShaderLoadObserver`）で集め、`Resources/Json/Preload/<シーン名>.json` に書く（手で直さない）。**マニフェストが無いシーンは先読みしない＝今までどおり同期**。一度 Debug で StagePlay を読むと作られる
  - 先読み：①別スレッドでシェーダ（キャッシュへ）・テクスチャの CPU フェーズ → ②メインで 1 フレーム 3 ms までテクスチャの GPU フェーズ（DirectStorage 経路は登録だけして `SubmitWithFence` で待たずに送り、fence が終わった物から仕上げ）→ ③テクスチャが全部そろってから別スレッドでモデルの CPU フェーズ（`ModelManager::PreloadCPU`）→ ④メインで 1 フレーム 3 ms まで `FlushGPUUpload`。終わると `LOAD kind=preload scene= shaders= textures= models= wall_ms=`
  - `CompleteNow`：残りを今すぐ全部済ませる。**`SceneManager::LoadCurrentScene` の最初で必ず呼ぶ**（スキップの白フェードなど、先読みの途中で差し替わる道でも壊れない）
- `DStorageManager::SubmitWithFence` / `IsFenceComplete`（エンジン）：待たない送出。L9 でもこれを使う
- `TextureManager`（エンジン）：状態 `GPUPending`（DirectStorage へ送ったが完了を待っていない）、`BeginTextureGPUAsync` / `FinishTextureGPU`。DirectStorage 経路の GPU フェーズを「リソースの作成・登録・SRV」と「完了後のバリア」に分けた（同期の `LoadTextureGPU` も同じ部品を使う）。`GPUPending` の物を `LoadTextureGPU` すると DirectStorage を待ってから仕上げる
- `ModelManager::GetPendingGPUCount`（エンジン）
- ゲーム：`SceneManager::PreloadScene` / `IsPreloading`、毎フレーム `ScenePreloader::Update`、Finalize で先にスレッドを止める。`HubScene::StartDescent` で `PreloadScene("STAGEPLAY")`、`UpdateDescending` は先読みの途中なら差し替えを待つ。`HubLiftDescent` に `maxPreloadWait`（Hub.json の "liftDescent"、ImGui の Lift Descent）

**案C'：StagePlay の初期化を ③IN の降下のフレームに分ける（2026-10-20 ユーザー決定「一旦 C' をやって、気になったら B も」。コードまで・ビルド未確認。ゲーム側だけ）**
- 段階B（アニメーションするモデルのメッシュのキャッシュ `AnimatedMeshCache` と先読み）と比べて決めた。B は 183 → 100 ms 前後の見込みで、エンジン全体に効き L9 にも使える。C' は ③IN にしか効かないが 183 → 50 ms 前後の見込み。B は C' の後、気になったらやる（HubMech・StageStart の機体・自機が同じ PlayerModel なので、B なら StageStart の分も消える）
- `StagePlayScene::Initialize`：HUB から降下の続きで来たとき（`fromHub` かつスキップでない・ボス戦からのリトライでない・`--bench-hold` なし）だけ、Disruptor / BossStage / BossWater / RiverWater / PlayerWings / UI（暗幕・ボスの HP・レティクル）/ SceneJson（配置・自機・武器・HP の UI）/ PlayerPose（射出口の向こうの雲の上の位置を取り直す＋`ApplyPlayerPose`）を `deferredInit_` に積み、降下中に 1 フレーム 4 ms まで（最低 1 段）進める。それ以外の始まり方は Initialize の中で全部済ませる（今までと同じ順番）。`StageStartHandoff::Take` は Initialize の最初へ移した
- 降下（`StageStartPart::State::Descent`）以外の段階へ進んだら残りを全部済ませる。ポーズ・シーク・調整の画面（StagePlay Tuning）・`BeginCloudTop`・`RestoreStageEnvironment`（降下中の LSHIFT スキップ）でも先に済ませる
- profile.log：`LOAD kind=deferred_step scene=STAGEPLAY name= frame= wall_ms=`（段ごと）と `LOAD kind=deferred_init frames= wall_ms=`（終わり。途中で済ませたら completed_early=1）
- Debug では後回しの段で読んだ物も先読みのマニフェストに足す（段ごとに `BeginRecording` / `EndRecording`）
- 罠・注意：
  - 1 つの段は途中で切れないので、**SceneJson（約 40 ms）の段のフレームはその分だけ伸びる**（183 ms 止まるよりは短い。気になれば B で減らす）。後回しの段はシーンのバッチの外なので、DirectStorage を 1 件ずつ待つ
  - 後回しの間は `player_`・`bossStage_`・`reticle_` などが null。降下中に動く所（`UpdateStageStart` / `DrawStageStart` / `HasBloomSources` / `DrawAfterPostEffect` / `SetPlayerHidden`）は null を見ている。**降下中に新しく何かを動かすときは null を見るか、`CompleteDeferredInit` を先に呼ぶ**
  - Debug で「StagePlay Tuning」の窓を開いたままだと、毎フレーム済ませるので後回しにならない（測るときは閉じる）
  - 配置（SceneJson）がレールを本物に差し替えるので、射出口の向こうの雲の位置（`SetSkyAnchor`）は最後の段で取り直す

**C' の実機（2026-10-20、Development、123408）**：差し替えのフレームは **79 ms**（Initialize 62・うち StageStart 30）。降下中の 6 フレームに分けた残りは PlayerWings 31 / UI 13 / SceneJson 45 / PlayerPose 7 ms（1 つの段は途中で切れないので、そのフレームが伸びる）。最初の描画は 8 ms（前の 30 ms は描画ではなく、まとめて読んだ後始末がそのフレームに乗っていた）。ユーザー：「だいぶ良くなったがまだカクつくのは分かる。ゲーム中に起こるとうざい」→ 段階B

**段階B：アニメーションするモデルのキャッシュと先読み（2026-10-20 ユーザー OK。コードまで・ビルド未確認。エンジン）**
- 残りの重さはどれも**アニメーションするモデルの読み直し**だった：インスタンスごとに .mesh / .skel / .anim / .mat を読み、頂点・インデックス・影響度のバッファを作って DirectStorage を待つ。HUB の機体・カタパルトの機体・ゲームの自機は**同じ PlayerModel**、分身は walk.mesh を複数。`ReplaceAnimation` は呼ぶたびに .anim をファイルから読む
- 新規 `GameEngine/Graphics/Object3D/AnimatedMeshCache.{h,cpp}`（シングルトン。ArcanaEngine.vcxproj と .filters に追記済み）：.mesh のパスをキーに `AnimatedMeshData`（頂点・インデックス・影響度の GPU バッファ、骨の木・逆バインド行列・関節名、部位の表、包む球、既定の .anim、FS 経路は CPU の頂点とスキン）を共有。.anim のクリップもパスでキャッシュ（`GetAnimation`）。`AnimatedModelInstance::LoadModelV2` と .skel / .anim / .mat を読む関数はここへ移した
- `AnimatedModelInstance`：.mesh 経路は `AnimatedMeshCache::Acquire` → `AttachSharedMesh` で共有の物を写し、マテリアルの CB・テクスチャだけインスタンスごとに作る。`GetModelData()` は共有の `modelData` を返す（assimp 経路は今までどおり自分の `modelData_`）。`ReplaceAnimation` はキャッシュから
- `CreateSkinCluster`：DirectStorage 経路で共有の影響度バッファがあればそれを使う（パレット・スキニングの出力・SRV はインスタンスごと）。CPU 経路（FS・Debug）の影響度は骨の並びに合わせて詰めるので今までどおりインスタンスごと
- `ScenePreloader`：マニフェストに `animatedModels`（dir / file）と `animations`（.anim のパス）を足した（記録は `AnimatedMeshCache` の `SetLoadObserver` / `SetAnimationObserver`）。別スレッドで `LoadCPU`・クリップの読み込み、メインでテクスチャと同じバッチで `CreateGPU(wait=false)` → fence の後に `FinishGPU`（インデックスのバリア）→ `Insert`。もうキャッシュにある物（HUB で読んだ PlayerModel など）は飛ばす
- `Framework` の終わりで `AnimatedMeshCache::Finalize`（DirectXCore より先にバッファを手放す）
- C' の UI の段を UI（暗幕・ボスの HP）と Reticle に分けた（合わせて 13 ms だった）
- 罠・注意：
  - **一度読んだアニメーションするモデルは終了まで VRAM に残る**（テクスチャ・静的モデルと同じ扱いになった。今までは使うインスタンスと一緒に消えていた）
  - 共有のバッファは書き換えない（頂点を直接いじる処理を足すなら、インスタンス側に複製を持つ）
  - マニフェストが古くてファイルが無いメッシュは、先読みでは読まずに飛ばす（`LoadCPU` が nullptr）。`Acquire` で読めなければ `AnimatedModelInstance` が assert

**段階B の実機（2026-10-20、Development、125856・130041。マニフェストは Debug で一度降りて書き足した）**：差し替えのフレーム **53〜62 ms**（StageStart 19〜22 ms・最初の描画 8 ms ほか）。後回しの段は PlayerWings 24 → **4 ms**（先読み済み）・UI 4〜5・Reticle 5・**SceneJson 31 ms**・PlayerPose 0.4 ms。先読みは `animated_models=1`（羽根。PlayerModel は HUB で読み済み）・`animations=4`。最初の同期ロード（447 ms）から、**止まるのは差し替えの約 55 ms と降下中の SceneJson の 31 ms の 2 か所**になった
- 次：StageStart（`StageStart/Geometry / Facility / Cockpit / Board / CableTachoLightning / Mech`）と SceneJson（`SceneJson/Read / Clear / Apply / AfterLoad`、`LOAD kind=scene_entities` に種類ごとの数と ms）の中に計測の区間を入れた（後回しの段の中で閉じた区間は `LOAD kind=deferred_phase` で出る）。`StagePlay/StageStartBegin`（降下の始まり）も足した。測ってから (a) StageStart の重い所を直す・(b) 配置を何フレームかに分けて作る、を決める

**内訳（2026-10-20、Development、134454）**：差し替え 63 ms＝StagePlay/StageStart 24（Mech 9・CableTachoLightning 6・Facility 5・Board 1・Cockpit 1）＋Initialize の残り約 10＋同じフレームで走った後回しの段 6＋最初の Update 6・描画 8＋HUB の Finalize 2。SceneJson 37 ms＝Read 2.8＋**Apply 19.6（Plane 11 個で 17.9＝1 個 1.6 ms）**＋AfterLoad 12.9（自機・UI・雲の縦穴）。Plane が重いのは 1 個ごとに小さな GPU バッファを 4 つ `CreateCommittedResource` するため

**(a)(b)（2026-10-20 ユーザー OK。コードまで・ビルド未確認。ゲーム側だけ）**
- (a) SceneJson の段を SceneJsonRead（読む・消す）→ SceneJsonApply（1 フレーム 4 ms まで数個ずつ作る。終わるまで同じ段を毎フレーム呼ぶ）→ SceneJsonPlayer（自機の貼り直し・武器）→ SceneJsonRail（レール・雲の縦穴）→ SceneJsonUI（HP・ゲージ）に分けた。`GameScene` に `BeginSceneLoadFromJson` / `ApplySceneLoadStep` / `ApplySceneEntity` を足し（`LoadSceneFromJson` と同じ順）、`StagePlayScene::OnAfterSceneLoad` を 3 つの関数に分けた（エディタの読み込みは今までどおり 3 つを続けて呼ぶ）。後回しの段は `std::function<bool()>`（false＝次のフレームにもう一度）
- (b) カタパルトの機体（三人称でしか映らない、9 ms）を `StageStartPart::InitializeMech` に分け、後回しの最初の段にした（`mech_` は元から null を見ている。後から作ったときは今の姿勢 `mechPose_` を差す）。ケーブル・タコメーター・雷（6 ms）は使う所が多いので今は分けていない
- 差し替えのフレーム（Initialize と同じフレーム）では後回しの段を進めない（`deferredInitSkipFrame_`）
- (c) 小さな GPU バッファを大きなヒープから切り出す（`CreateBufferResource`）はエンジン全体に効くが大きいので別の作業（14 番に書く）

**最終（2026-10-20、Development、135926）**：差し替えで止まるのは **51 ms**（Initialize 40・最初の描画 8・HUB の Finalize 2）。始めは 447 ms（Debug は 2.6 s）。降下中の後回しは 16 フレームに分かれ、1 フレームの最大は 9.8 ms（カタパルトの機体）、SceneJsonApply は 3〜9 ms × 8 フレーム、合計 98 ms。先読みは降下中に 264 ms で終わる（シェーダ 8・テクスチャ 55・静的モデル 13・アニメのモデル 1・.anim 4）

| 段階 | 差し替えで止まる時間（Development） |
|---|---|
| 同期ロード（F7 の前） | 447 ms |
| A：シェーダのキャッシュ＋ScenePreloader（テクスチャ・静的モデル） | 305 ms |
| ＋骨のデバッグの球を表示時に作る | 183 ms |
| ＋C'：降下に要らない初期化を後回し | 79 ms（降下中に 31〜45 ms の山） |
| ＋B：AnimatedMeshCache（アニメのモデルの共有と先読み・.anim のキャッシュ） | 55 ms（降下中に 31 ms の山） |
| ＋(a)(b)：SceneJson を数個ずつ・機体を後回し・差し替えのフレームで段を進めない | **51 ms**（降下中は 1 フレーム 10 ms まで） |

残り（やるなら別の作業）：差し替えの 51 ms の中身は StageStart（ケーブル・タコメーター・雷 6 ms、施設 5 ms）と Initialize の小物。小さな GPU バッファの作成（`CreateCommittedResource`）を軽くする (c) は別のタスクとして提案済み

新規 `GameEngine/Graphics/Object3D/AnimatedMeshCache.{h,cpp}`・`GameEngine/Graphics/Object3D/AnimatedModelInstance.{h,cpp}`・`GameEngine/Graphics/Object3D/SkinCluster.cpp`・`GameEngine/Framework.cpp`・`GameEngine/Graphics/Object3D/AnimatedObject3DInstance.{h,cpp}`・`GameEngine/Core/DirectXCore.{h,cpp}`・`GameEngine/Core/DStorageManager.{h,cpp}`・`GameEngine/Graphics/TextureManager.{h,cpp}`・`GameEngine/Graphics/Object3D/ModelManager.{h,cpp}`・新規 `GameEngine/Scene/ScenePreloader.{h,cpp}`（ArcanaEngine.vcxproj と .filters に追記済み）。2026-10-25 に 11 番 L9 S2 で `GameEngine/Graphics/Object3D/ModelInstance.{h,cpp}`・`ModelManager.{h,cpp}`・`ScenePreloader.{h,cpp}` を変更（静的モデルの GPU フェーズを待たずに送る。11 番 §6）

罠・注意：
- **先読みの途中の物をシーンの Initialize が同期で読むと壊れる**（テクスチャは CPU フェーズ中のエントリがあると `LoadTextureCPU` が素通りし、`LoadTextureGPU` が CPUReady でないと assert）。だからシーンを読む前に `CompleteNow`。モデルの CPU フェーズをテクスチャの後にしているのも同じ理由（モデルの GPU フェーズが `LoadTexture` を呼ぶ。HUB の `Scene::ProcessAsyncLoads` も 1 フレーム 1 件 `FlushGPUUpload` するので、先に積むと勝手に GPU フェーズが走る）
- **DirectStorage へ待たずに送ったテクスチャは、完了するまで COMMON → GENERIC_READ のバリアを積まない**（転送とグラフィックスキューが重なる）。グラフィックスキューで fence を Wait する手もあるが、その分 GPU が止まるので使わない
- WIC（png）のデコードはスレッドごとに COM の初期化が要る（先読みのスレッドで `CoInitializeEx`）
- Debug で先読みのスレッドがシェーダをコンパイルしている間（1 本 最大 0.3 s）、メインがシェーダを取りに来るとキャッシュの mutex で待つ（HUB の降下中は取りに来ないはず）
- マニフェストは Debug で最後に読んだときの中身。`--scene-json` で別の配置を読むとそれで上書きされる
- **アニメーションするモデル（`AnimatedModelInstance`）はキャッシュが無く、インスタンスごとに .mesh / .skel / .anim を読み直す**ので先読みに入っていない（段階B）。PSO の作成も入っていない（段階C）

**段階B・C（測ってから決める）**：B＝アニメーションするモデルの CPU のデータのキャッシュ＋先読み（PlayerWings / StageStart / PlayerWeapon が重ければ）。C＝PSO が重ければパイプラインのキャッシュか別スレッドでの作成

## 3. カタパルト

- 施設は Blender のスクリプトで作る（扉・神殿と同じ流儀。仮名 `gen_catapult.py`、**GUI から書き出さない**）。スケッチ：床の中央にレール、両側の壁に縦長のパネルが並び、天井に梁（給電ワイヤーを垂らすアームを付けるか決める）、先に射出口
- 参考画像の紫の窓明かりは使ってよいが、色は世界観（外は白と金、機体の中の UI は緑のネオン）と合わせて F1 で決める
- 雲の上（レール t=0）とは白で区切られるので、**ワールドの離れた所に置いてよい**（雲・フォグ・地形のロードの範囲に入らない所）

### 3.1 機体確認（S1）

- 表示板は**緑のネオン**（黄・赤を差し色に。参考画像の LAUNCH CONTROL の表示板）。C で作った `TextRenderer` の発光の層・発光パスを使う
- 項目（2026-10-19 決定、§2.4）：照準（マウス）／スラスター（W/A/S/D の 4 方向。翼には付けない。噴く場所とエフェクトは F5）／武装（射撃）＋ POWER CABLE ON-LINE（表示だけ）
- 各項目は操作すると CLEAR（白地）に変わる。全部 CLEAR → COURSE CLEAR → カタパルトのネオンが機体の位置から射出口へ緑で点き直す → LAUNCH READY / [SPACE] BOOST で SPACE を受け付ける
- 一人称のときはコクピットの中の宙に浮く板、三人称のときは画面の UI に出す（2026-10-19 決定）

### 3.2 発進（S2・S3）

- SPACE → スラスター・エンジンの点火（エフェクトは EffectEditor／`/effectgen`）→ カタパルトで加速 → 射出口へ
- 一人称：コクピットのまま、トンネルの先（射出口の白）が迫ってくる
- 三人称：カメラは右下前方の床近くに残り、向きだけ機体を追う（前から来て横を通り過ぎ、射出口の光へ遠ざかるのを見送る）。足元のレールとの間に火花（雷と一緒に F5）
- 射出口の光：タイトルの扉の `LightShaftEffect`（ID マスクの放射サンプリング）＋ポイントライト → 白フェード（`FadeTransition::SetNextFade(白)` と同じ見た目を StagePlay の中で出す）

#### 電磁カタパルトの雷（2026-10-15 追加）

- カタパルトは**電磁カタパルト**のイメージ。発進のとき、レールと機体の足元（射出台）のあいだに**雷のエフェクト**を走らせる
- 加速に合わせて、雷が射出台について走る／レールの両側に沿って光が先へ伸びる、など（形は F5 で決める）。点火の前から細かい放電を出し、SPACE で一気に強くすると「溜めて撃つ」感じになる
- 作り方の候補：EffectEditor（`/effectgen`）のパーティクル。雷の線を折れ線のメッシュ（毎フレーム頂点をずらす）で出すかは F5 で決める。発光（ブルーム）に乗せる

#### 給電ワイヤーと切り離し（2026-10-15 追加）

参考（ユーザー提供の画像）：機体の背中に赤・緑のケーブルが何本もつながり、発進の瞬間に外れてしなりながら後ろへ残る／天井のアームから垂れたケーブルが機体につながっている。

- カタパルトにいる間、**エネルギーを供給するワイヤー**が機体（背中など）につながっている。床か天井のアームから何本か（色は F1・F5 で決める）
- **発進のギリギリまで給電し、切り離す**。切り離したワイヤーは、しなりながら落ちて揺れる（機体は前へ、ワイヤーは後ろへ残る）
- 機体確認（§3.1）の項目「POWER CABLE ON-LINE」とつなげる。たとえば SPACE を押すと「POWER CABLE → 切り離し」の表示 → ワイヤーが外れる → 雷 → 加速、の順
- 作り方の候補：ワイヤーは**点を並べた簡単なひもの物理（Verlet）**で動かし、点をつないだ筒のメッシュを毎フレーム作り直す（Primitive の拡張か新しい小さな部品。置き場所は F5 で相談）。つながっている間は両端を固定、切り離しで機体側の端を離す。一人称では見えにくいので、三人称のときの見せ場にする
- つなぐ位置（機体のボーン）・本数・長さ・硬さは調整値 JSON

### 3.3 雲の上（S4）

- 白が開けると、雲の上で機体の~~左上~~**右上前方**から見るカメラ（機体は進行方向を向いている。2026-10-19 スケッチ）
- そこから機体の~~左側~~**右側**を回り込むように補間して、今のレールのカメラ（TPS）へ合わせる
- カタパルトの場面では自機を HubMech と同じ大きさで描き、**白が開けたらゲームの大きさに戻す**（白で区切られるので見えない）→ 2026-10-19：雲の上からはゲームの自機（新モデル・大きさ 1）そのものを映す（§2.6）

---

## 4. 解き方（2026-10-15 検討）

### 4.1 一人称のときのモデルの食い違い

**問題**：HUB の機体（HubMech）は、コクピットがむき出しで外が見えるように胸が開いたモデル。設定では胸は閉じていて、コクピットの中のモニターに外が映っている。StagePlay で使う自機は胸が閉じたモデルで、別のボーンが入っている。

**解き方：一人称のときは機体の外側を描かず、コクピットの内装だけを独立した部品として描く**（FPS の一人称専用の描画と同じ考え方）。
- **一人称**：自機は描かない。カメラの位置にコクピットの内装（HubMech_Cockpit の円柱＋コンソールの UI）だけを描く。壁は C で作った**六角形が晴れた状態**にし、全天周のモニターに外が映っている扱いにする（六角形の継ぎ目をうっすら残すとモニターらしい）
- **三人称**：自機を描き、コクピットの内装は描かない
- 一人称の間は機体の外が一度も映らないので、HUB と StagePlay でモデルが違っても見えない。設定とも合う
- コクピットの内装・灯り（今は `Game/Scene/Hub/` の `CockpitLighting` / `CockpitConsole` など）を **HubScene と StagePlay の両方から使える共通の部品**にする（置き場所は F3 のチャットで相談）
- 一人称の目の位置：StagePlay では「自機の胸のボーン＋オフセット」。**リフトの床から目までの高さは HUB（17 番 §5.1 の目の位置）と同じ値**にする（切れ目で縦穴の見え方がずれないように）

### 4.2 シームレスな切れ目

**HubScene と StagePlay に同じ縦穴を置き、同じ見え方になるフレームでトランジションなしに差し替える。**
- 縦穴は同じ板の繰り返しなので、HubScene は**ロードが終わるまで何周でも降り続けられる**（壁の模様を流す）
- HubScene は差し替えのときに「壁の模様の位相・降下の速さ・コクピットの灯りの状態」を StagePlay に渡す。StagePlay はその値から降下を続け、カタパルトの階で減速して止まる
- 段階を分ける：
  1. **同期ロードで差し替える**（ロードの間は画面が一瞬止まるが、暗くならず流れはつながる）。組み合わせ表は `HUB` / `STAGESELECT` → `STAGEPLAY` を「覆う＝シーンに任せる・開く＝シーンに任せる」にする
  2. **裏で StagePlay をロードする**（F7）。川のマップを別スレッドで読む仕組み（13 番）・L9 のストリーミングが土台になるが、シーン全体の Initialize（各マネージャーの登録・SRV ヒープの確保・アップロード）をスレッドに対応させる必要があり、一番重い。**コンテストに間に合わなくても 1 で見せられるよう、最後に回す**

---

## 5. 以前の案（廃止）

2026-10-11 の案「瞼が閉じた黒（FPS）→ 目を開ける → 走って光る扉へ → 扉に入って真っ白 → TPS」は、HUB を神殿に、自機を翼のロボットにした（17 番）ので廃止した。墨 → 瞼の取り決めも無い。残すもの：リトライは飛ばす／扉の光（5 番 A-9）を射出口に流用する。

---

## 6. チャットの分け方（2026-10-15）

| 順 | チャット | 範囲 | 前提 |
|---|---|---|---|
| F1 [x] | **縦穴・リフト・カタパルトのモデル**（2026-10-15 完了。§2.1） | Blender のスクリプトで八角形のリフト（神殿の床と同じ高さに置く）・縦穴の繰り返しの板・カタパルトの施設・射出口。色と飾りを決める。cook まで | なし |
| F2 [x] | **床の穴と③OUT**（2026-10-15 完了。ビルド・実機確認済み。§2.2。落ちる時間は F3 の後で調整） | `WaterSurface` に八角形の穴（エンジン）。HubScene でステージ決定 → リフトの降下 → 縦穴を降り続ける → StagePlay へ差し替え（同期ロード） | F1 |
| F3 [x] | **コクピットの共通化と③IN・骨組み**（2026-10-18 完了。ビルド・実機確認済み。§2.3） | §4.1 のコクピットの部品を共通化。StagePlay にスタート演出の専用クラス（RailStagePart / BossStagePart と同じ流儀。StagePlayScene に直書きしない）。状態：降下 / 機体確認 / 発進 / 白 / 雲の上 / 終了。縦穴の続き → カタパルトで止まる。一人称 ↔ 三人称の切り替え | F1・F2 |
| F4 [x] | **機体確認と表示板**（2026-10-19 完了。ビルド・実機確認済み。§2.4） | §3.1。項目を決め、入力アクションを足し、操作で CLEAR になる。表示板の UI（緑のネオン） | F3 |
| F5 [x] | **発進**（2026-10-19 完了。ビルド・実機確認済み。§2.5。白は「まぶしさ」に、LSHIFT 長押しのスキップも） | §3.2。SPACE → **給電ワイヤーの切り離し** → スラスターのエフェクト・**電磁カタパルトの雷** → 加速 → 射出口の光 → 白。ワイヤーと雷が重ければ F5a（ワイヤー）/ F5b（雷・スラスター・加速・光）に分ける | F3・F4 |
| F6 [x] | **雲の上 → レールのカメラ・リトライ・デモモード**（2026-10-19 完了。ビルド・実機確認済み、ユーザー OK。§2.6。質感の解き方も §2.6） | §3.3。**機体から見て右上前方**のカメラ（2026-10-19 スケッチ、§2.5）から回り込んでレールのカメラへ。リトライで飛ばす（18 番⑤）。デモモードで自動で進める | F5 |
| F7 [x] | **裏でのロード**（2026-10-20 完了。ビルド・実機確認済み、ユーザー OK。§2.8。差し替えの停止 447 → 51 ms） | §4.2 の 2。StagePlay のロードを別スレッドで進め、差し替えのカクつきを消す | F2・F3（コンテスト後でもよい） |

調整値（降下の速さ・加速・カメラのキー・各段階の長さ）はシーンの調整値 JSON＋ImGui で持ち、ハードコードしない。

---

## 7. 決めていないこと

| 項目 | メモ |
|---|---|
| 機体確認の項目 | 2026-10-19 決定：照準・スラスター・武装＋POWER CABLE（§2.4） |
| スラスターの位置 | 2026-10-19：背中 2 基・ふくらはぎ 2 基、大・中・小のエフェクト、ポイント制（§2.5） |
| カタパルトの色・飾り | 2026-10-15：まずグレー（§2.1）。外と合わなければ白と金。ネオンの板・断面（八角形）・液晶の帯はスケッチで決定（§2.1） |
| 3,2,1 / GO の表示 | 入れるか。発進管制の音声の代わりに文字（COURSE CLEAR / LAUNCH）を出すか |
| SE・BGM | 発進の音、BGM の切り替え |
| 各段階の長さ | 実機で詰める |
| 給電ワイヤー | 2026-10-19：太い赤の 1 本・背中の金の丸・射出の 7 割でパージ（§2.5） |
| 雷の形 | 2026-10-19：ネオンと一緒に溝に沿って伸び、溝全体で放電、射出中は足元（§2.5） |
| 自機の発進の姿勢 | 2026-10-18：機体確認は直立（Stand）、発進で前傾へ（Ignite → Catapult）。切り離しは Launch（§2.3） |
| 射出口の先 | 2026-10-19：一人称は近づくほどまぶしく → 抜けたら白が引いて空 → パッと雲の上、三人称は見送ってパッと切り替え（§2.5） |
| 差し替えのカクつき | 2026-10-20 F7 で 447 → 51 ms、ユーザー OK（§2.8） |
| 回り込みの間の HUD | 2026-10-19：レティクルだけ消している。HP・スコアなどは出たまま。消すかは実機で |
| ジャスト回避の分身のモデル | 自機は新モデルにしたが、分身は walk.mesh のまま（§2.6 の罠） |
