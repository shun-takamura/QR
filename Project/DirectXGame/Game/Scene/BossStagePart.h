#pragma once
#include <memory>
#include <string>
#include <vector>
#include "Vector2.h"
#include "Vector3.h"
#include "Enemy/Boss/BossRig.h"
#include "Enemy/Boss/BossPartLock.h"
#include "Enemy/Boss/BossCounter.h"
#include "Enemy/Boss/BossStunGauge.h"
#include "Enemy/Boss/BossTelegraph.h"
#include "Loot/LootDrops.h"

namespace ArcanaEngine {
class Camera;
class IImGuiEditable;
} // namespace ArcanaEngine

class GameSession;
class EnemyController;
class BossBrainCommand;

/// <summary>
/// BossStagePart が StagePlayScene / GameScene に対して必要とする操作だけを切り出した
/// ホストインターフェース。StagePlayScene が private override で実装する（RailStagePart と同方式）。
/// </summary>
class IBossStageHost {
public:
	virtual ~IBossStageHost() = default;
	/// <summary>シーンをまたいで残るプレイの状態を取得する（スコア・難易度・手に入れた物など）</summary>
	/// <returns>プレイの状態</returns>
	virtual GameSession* GetGameSession() const = 0;
	/// <summary>プレハブをスプラインなしで指定座標にスポーンする（ボス本体・手足・落とし物に流用）</summary>
	/// <param name="prefabName">プレハブ名</param>
	/// <param name="pos">置く位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	virtual ArcanaEngine::IImGuiEditable* SpawnPrefabAt(const std::string& prefabName, const ArcanaEngine::Vector3& pos) = 0;
	/// <summary>敵コントローラ（ボスの AI）を登録する</summary>
	/// <param name="ctrl">登録するコントローラ（所有権を移す）</param>
	virtual void RegisterEnemyController(std::unique_ptr<EnemyController> ctrl) = 0;
	/// <summary>敵コントローラ（ボスの AI）を更新する</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="player">自機</param>
	/// <param name="stageTimeSec">ステージの経過時間 [秒]</param>
	virtual void UpdateEnemyControllers(float dt, ArcanaEngine::IImGuiEditable* player, float stageTimeSec) = 0;
	/// <summary>HP が尽きた動的エンティティを死亡エフェクト付きで破棄する</summary>
	virtual void SweepDeadEntities() = 0;
	/// <summary>自機を取得</summary>
	/// <returns>自機（いなければ nullptr）</returns>
	virtual ArcanaEngine::IImGuiEditable* GetPlayer() const = 0;
	/// <summary>Enemy/Boss/Terrain タグの動的エンティティ＋敵コントローラを一括破棄（Reset/シーン再入用）</summary>
	virtual void ClearBossRuntimeState() = 0;
	/// <summary>実体を 1 つ消す（ボスの手足・破片・落とし物）</summary>
	/// <param name="entity">消す実体</param>
	virtual void DestroyEntity(ArcanaEngine::IImGuiEditable* entity) = 0;
	/// <summary>必殺技ゲージを溜める（上限で止める）。隙の弱点に当てた時（30_BossInteraction.md §3.1.4）</summary>
	/// <param name="amount">溜める量</param>
	virtual void AddSpecialGauge(float amount) = 0;
};

/// <summary>
/// StagePlayScene の Boss フェーズ（ボス戦・地上3Dアクション）専用ロジックを所有するコンポーネント。
/// ボス生成・ボスAI駆動・地上移動・ロックオン追従カメラを担当する。
/// 縦スライス最小構成：ボスは静止、1攻撃パターン、カメラはロックオン追従1種のみ。
/// </summary>
class BossStagePart : private IBossRigHost, private ILootDropsHost {
public:
	BossStagePart();
	~BossStagePart();

	/// <summary>ホストとカメラを受け取り、闘技場の寸法を読み、手足と落とし物を用意する</summary>
	/// <param name="host">ボス戦が頼む操作の窓口（StagePlayScene）</param>
	/// <param name="camera">ボス戦で動かすシーンのカメラ</param>
	void Initialize(IBossStageHost* host, ArcanaEngine::Camera* camera);

	/// <summary>Phase::kBoss 突入時に1回：ボス本体をスポーンし、ボスAIコントローラを登録、プレイヤーを地上開始位置へ</summary>
	void Enter();
	/// <summary>Boss フェーズ中に毎フレーム：ボスAI（敵コントローラ）更新＋撃破掃除＋ボス生存監視（倒れたボスが残っている間は回さない）</summary>
	/// <param name="worldDt">世界の経過時間 [秒]</param>
	void Update(float worldDt);
	/// <summary>時間を進めずにボスの手足を付け直す（ポーズ中も ImGui の調整を見せる）</summary>
	void RefreshRigPose();
	/// <summary>Rail の camera-local 配置の代わりに、カメラ相対の地上XZ平面をワールド空間で移動させる（闘技場の半径の内に収める）</summary>
	/// <param name="player">動かす自機</param>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="moveDelta">移動入力（x=右, y=奥。-1..1）</param>
	void UpdatePlayerGroundMovement(ArcanaEngine::IImGuiEditable* player, float dt, ArcanaEngine::Vector2 moveDelta);
	/// <summary>
	/// カメラ前方をXZ平面へ射影した地上基底（forward=奥, right=右）。地上移動・プレイヤー向き・
	/// ジャスト回避分身リングの配置など、地面と平行な方向計算をすべてここに一本化する。
	/// </summary>
	/// <param name="outForward">奥の向き（XZ・正規化）</param>
	/// <param name="outRight">右の向き（XZ・正規化）</param>
	void ComputeGroundBasis(ArcanaEngine::Vector3& outForward, ArcanaEngine::Vector3& outRight) const;
	/// <summary>自機の地上の移動の最大の速さ（入力の大きさ 1 の時）</summary>
	/// <returns>速さ [units/秒]</returns>
	float GetPlayerMoveSpeed() const { return playerMoveSpeed_; }
	/// <summary>
	/// STG の回避ダッシュ相当：移動入力方向へ地上速度の初速（dodgeDashSpeed_）を上乗せする。
	/// 入力なし（moveDelta≈0）はその場回避。ボス戦の回避は playerVelocity_ ではなくこちらへ入れる。
	/// </summary>
	/// <param name="moveDelta">移動入力（x=右, y=奥。-1..1）</param>
	void ApplyDashImpulse(ArcanaEngine::Vector2 moveDelta);
	/// <summary>
	/// 地上速度をゼロ化。近接派生でワープ／攻撃中は地上移動を止めるため、開始時に呼んで
	/// 残留速度が派生終了後に持ち越されない（勝手に滑り出さない）ようにする。
	/// </summary>
	void StopGroundVelocity() { groundVelocity_ = { 0.0f, 0.0f }; }
	/// <summary>攻撃元から自機へ向かう水平の向き（重なって取れないときはカメラの後ろ向き）。ノックバックとガードの後退で使う</summary>
	/// <param name="attackerPos">攻撃元の位置</param>
	/// <param name="outDir">向き（x=X, y=Z。正規化済み）</param>
	/// <returns>自機が無い・向きが決まらないときは false</returns>
	bool ComputeAwayFromAttacker(const ArcanaEngine::Vector3& attackerPos, ArcanaEngine::Vector2& outDir) const;
	/// <summary>被弾ノックバック。attackerPos から離れる水平方向へ飛ばし、一定時間は移動入力を無視する</summary>
	/// <param name="attackerPos">攻撃元の位置</param>
	/// <param name="heavy">true は近接系（大きく）、false は弾（小さく）</param>
	void ApplyKnockback(const ArcanaEngine::Vector3& attackerPos, bool heavy);
	/// <summary>ガードできた時の後退。attackerPos から離れる水平方向へ、決めた距離を決めた時間で下がる（その間は移動入力を無視）</summary>
	/// <param name="attackerPos">攻撃元の位置</param>
	/// <param name="distance">下がる距離 [m]</param>
	/// <param name="duration">下がり切るまでの時間 [秒]</param>
	void ApplyGuardPushback(const ArcanaEngine::Vector3& attackerPos, float distance, float duration);
	/// <summary>
	/// プレイヤー周回・yaw/pitch 駆動の三人称カメラ。生入力を受け、感度・反転は内部で適用する。
	/// reticle は画面中央固定運用のため、発射方向＝カメラ forward になる。
	/// </summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="stickX">右スティックの横（-1..1）</param>
	/// <param name="stickY">右スティックの縦（-1..1）</param>
	/// <param name="mouseDx">マウスの横の相対カウント</param>
	/// <param name="mouseDy">マウスの縦の相対カウント</param>
	/// <param name="routeLookToPartLock">true なら、部位ロック中は右スティック・マウス・ホイールをカメラではなく部位ロックへ回す（Shatterline の間は false）</param>
	/// <param name="mouseWheel">マウスホイールの回転量（部位ロックの順送り）</param>
	void UpdateCamera(float dt, float stickX, float stickY, float mouseDx, float mouseDy,
		bool routeLookToPartLock = false, int mouseWheel = 0);
	// ----- 部位ロック・狙いの遅れ（30 番 §3.1.2・§3.1.3、S4・S5）-----
	/// <summary>部位ロック中か（ロックオンのモードで、ボスがいて、部位ロックを使う設定）</summary>
	/// <returns>部位ロック中なら true</returns>
	bool IsPartLockActive() const;
	/// <summary>部位の選択・ずらし・レティクルの遅れを進める。カメラが決まった後（レティクルを置く前）に呼ぶ</summary>
	/// <param name="dt">経過時間 [秒]（自機の時間）</param>
	void UpdatePartLock(float dt);
	/// <summary>部位ロックのレティクルの画面の位置</summary>
	/// <returns>UI の仮想解像度の画面座標 [px]</returns>
	const ArcanaEngine::Vector2& GetPartLockReticlePos() const { return partLock_.GetReticlePos(); }
	/// <summary>ロックしている部位</summary>
	/// <returns>部位</returns>
	BossPart GetLockedPart() const { return partLock_.GetPart(); }
	/// <summary>ロックしている部位の狙う点（マーカーを出す所・弾の奥行きをそろえる所）</summary>
	/// <returns>ワールド位置</returns>
	ArcanaEngine::Vector3 GetLockedPartAimPoint() const { return rig_.GetPartAimPoint(partLock_.GetPart()); }
	/// <summary>部位を切り替えた知らせ（マーカーの出る動きをやり直す）</summary>
	/// <returns>切り替えた後の最初の 1 回だけ true</returns>
	bool ConsumePartRetarget() { return partLock_.ConsumeRetarget(); }
	/// <summary>
	/// 画面の向きを指定して隣の部位へ切り替える（十字キーなどへ移す設定の口。29 番 §4.8）
	/// </summary>
	/// <param name="screenDir">画面の向き（x=右, y=下）</param>
	void RequestPartSwitch(const ArcanaEngine::Vector2& screenDir) { partLock_.RequestSwitch(screenDir); }
	/// <summary>狙いの遅れに掛ける倍率（精密射撃で 3 割にする口。§3.1.4・S10）</summary>
	/// <param name="scale">倍率（0 で遅れなし）</param>
	void SetPartLockLagScale(float scale) { partLock_.SetLagScale(scale); }
	/// <summary>扇状の移動をするか（設定の口）</summary>
	/// <returns>するなら true</returns>
	bool IsOrbitMoveEnabled() const { return partLock_.IsOrbitMoveEnabled(); }
	/// <summary>扇状の移動の ON/OFF（今後作る設定画面から呼ぶ。OFF ならまっすぐ動き、カメラも回らない）</summary>
	/// <param name="enabled">するなら true</param>
	void SetOrbitMoveEnabled(bool enabled) { partLock_.SetOrbitMoveEnabled(enabled); }
	/// <summary>ターゲットカメラ：一瞬ボス方向へスナップ（短押し）。ボスが無ければ無視</summary>
	void RequestTargetSnap();
	/// <summary>カメラモード切替（Free ⇔ LockOn。長押し）</summary>
	void ToggleCamMode();
	/// <summary>
	/// camYaw_/camPitch_ を現在のカメラ実姿勢に合わせて上書きする。近接派生カメラ（乗っ取り）から
	/// 通常カメラへ制御を返す瞬間に呼ぶことで、古い角度への瞬間戻りを防ぐ（距離は camDistance_ に即切替）。
	/// </summary>
	void SyncYawPitchFromCamera();
	// ----- 着陸（Phase::kLanding）：谷の出口から海の上の闘技場へ飛んで降りる -----
	/// <summary>
	/// 着陸を始める。今のカメラと自機の位置から、ボス戦の最初のカメラ・自機の開始位置までを曲線でつなぐ。
	/// カメラと自機の位置はこのクラスが書く（自機の向きは GetLandingPlayerYaw をホストが適用）。
	/// </summary>
	void BeginLanding();
	/// <summary>着陸を進める（カメラと自機を曲線に沿って動かす）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <returns>終わったら true（ホストは Phase::kBoss へ）</returns>
	bool UpdateLanding(float dt);
	/// <summary>着陸の途中か</summary>
	/// <returns>途中なら true</returns>
	bool IsLandingActive() const { return landingActive_; }
	/// <summary>自機が足場に着いた後か（ホストは立ち姿勢にする）</summary>
	/// <returns>着いた後なら true</returns>
	bool HasLandingTouchedDown() const { return landingTouchedDown_; }
	/// <summary>足場に着いた知らせを受け取る（羽根をしまう・水しぶき）</summary>
	/// <returns>着いたフレームだけ true</returns>
	bool ConsumeLandingTouchdown();
	/// <summary>着陸中の自機の向き</summary>
	/// <returns>yaw [rad]</returns>
	float GetLandingPlayerYaw() const { return landingPlayerYaw_; }
	/// <summary>自機の開始位置（足場の上）。アリーナの前（arenaYaw_）の向きにボスと並ぶ</summary>
	/// <returns>開始位置（足元）</returns>
	ArcanaEngine::Vector3 GetPlayerStartPos() const;
	/// <summary>ボスの出る位置。アリーナの前（arenaYaw_）の向きに自機と並ぶ</summary>
	/// <returns>ボスの中心の位置</returns>
	ArcanaEngine::Vector3 GetBossStartPos() const;
	// ----- 撃破の後（23 番 §4 B。段取りは BossClearSequence、ここはボスの実体だけ）-----
	/// <summary>
	/// 倒れたボスが残っているか。HP が 0 になったボスは、すぐには消さずに AI を止めて残す（寄るカメラで見せるため）。
	/// 倒れたボスが残っている間は敵コントローラも撃破の掃除も回さない
	/// </summary>
	/// <returns>残っていれば true</returns>
	bool HasDefeatedBoss() const { return defeatedBoss_ != nullptr; }
	/// <summary>倒れたボスの体の中心</summary>
	/// <param name="out">中心の書き込み先</param>
	/// <returns>残っていれば true（残っていなければ false）</returns>
	bool GetDefeatedBossCenter(ArcanaEngine::Vector3& out) const;
	/// <summary>崩す：手足を外して落とし、本体を破棄する（死亡エフェクト＝大きな爆発はこの破棄で出る）</summary>
	void CollapseDefeatedBoss();
	/// <summary>Boss 離脱・シーン再入時のクリア（手足・落とし物・スポーン物・状態を破棄）</summary>
	void Reset();
	/// <summary>true の間、ボスは次の行動を選ばない（今の攻撃は最後までやる）。自機の死亡演出の間（19 番 G3）</summary>
	/// <param name="standDown">止めるなら true</param>
	void SetBossStandDown(bool standDown);

	/// <summary>ボスが生きているか</summary>
	/// <returns>撃破前なら true</returns>
	bool IsBossAlive() const { return boss_ != nullptr; }
	/// <summary>
	/// ボス本体への参照。ボスは Enemy タグではないため nearestEnemy_ 等の
	/// 照準トラッカーに乗らない＝ジャスト回避の攻撃元(attacker)はこちらを使う必要がある。
	/// </summary>
	/// <returns>ボス本体（撃破で nullptr）</returns>
	ArcanaEngine::IImGuiEditable* GetBossEntity() const { return boss_; }
	// ----- スタン・相殺・ダウン（30 番 §3.1.5〜§3.1.7）-----
	/// <summary>スタンを溜める（外からの口。ジャスト回避・ジャストガード・打ち返した爆弾など）。ボスがいなければ何もしない</summary>
	/// <param name="action">行動の種類</param>
	/// <param name="partScale">部位のスタンの倍率</param>
	void AddBossStun(BossStunAction action, float partScale = 1.0f);
	/// <summary>スタンゲージ（割合・バーの見た目・ジャストガードの受付・足した知らせ）</summary>
	/// <returns>ゲージ</returns>
	const BossStunGauge& GetStunGauge() const { return stun_; }
	/// <summary>相殺の受付（合図・輪の見た目・ヒットストップの長さ）</summary>
	/// <returns>受付</returns>
	const BossCounter& GetCounter() const { return counter_; }
	/// <summary>
	/// 相殺できる技がボスに当たった。受付中なら成立：攻撃の判定を消し、スタンを溜め、ボスを小さくのけぞらせ、火花と音を出す
	/// </summary>
	/// <param name="pos">当たった所</param>
	/// <param name="chargeMove">溜め攻撃なら true（溜まるスタンの種類が変わる）</param>
	/// <returns>成立したら true</returns>
	bool TryCounter(const ArcanaEngine::Vector3& pos, bool chargeMove);
	/// <summary>ダウンの残り時間の割合</summary>
	/// <returns>0〜1。ダウンでなければ負の値</returns>
	float GetDownRemainRatio() const;
	/// <summary>致命の一撃を受けられるか（ダウン中で、このダウンではまだ受けていない）</summary>
	/// <returns>受けられるなら true</returns>
	bool CanTakeFinisher() const;
	/// <summary>致命の一撃が始まった（同じダウンで 2 回は受けない）</summary>
	void MarkFinisherUsed() { finisherUsed_ = true; }
	/// <summary>致命の一撃のダメージを本体へ入れる</summary>
	/// <param name="damage">ダメージ</param>
	void ApplyFinisherDamage(int damage);
	/// <summary>ダウンを早めに終えて起き上がらせる</summary>
	void EndBossDown();

	/// <summary>カメラがロックオンのモードか</summary>
	/// <returns>LockOn なら true</returns>
	bool IsLockOn() const { return camMode_ == BossCamMode::kLockOn; }
	/// <summary>ボスにエイムが合っているか（ロックオン中は常に。フリーは画面中央の視線がボスの体に乗っている時）</summary>
	/// <returns>合っていれば true</returns>
	bool IsAimingAtBoss() const;
	/// <summary>床（BossArenaWater の石畳）を合わせるための接地高さ</summary>
	/// <returns>プレイヤー原点（足元）の接地高さ [m]</returns>
	float GetGroundY() const { return groundY_; }
	/// <summary>闘技場の中心</summary>
	/// <returns>足場の中心</returns>
	const ArcanaEngine::Vector3& GetArenaCenter() const { return arenaCenter_; }
	/// <summary>位置が闘技場の外か（水平は柱の内側〈無ければ自機の出られる範囲〉＋余白、高さは海面より下）</summary>
	/// <param name="pos">調べる位置</param>
	/// <returns>外なら true</returns>
	bool IsOutsideArena(const ArcanaEngine::Vector3& pos) const;
	/// <summary>海の高さ（BossArenaGeometry.json）</summary>
	/// <returns>海面の高さ [m]</returns>
	float GetSeaY() const { return seaY_; }
	/// <summary>足場の薄い水を描く円の半径（BossArenaGeometry.json）</summary>
	/// <returns>半径 [m]</returns>
	float GetWaterRadius() const { return waterRadius_; }
	/// <summary>Shatterline の一撃で、ボスのこの実体が死ぬ／壊れるかを予測する（BossRig::PredictShatterlineBreak へ取り次ぐ）</summary>
	/// <param name="e">予測する実体</param>
	/// <param name="damage">線上の実体 1 つずつに入るダメージ</param>
	/// <param name="hits">線上の実体すべて</param>
	/// <returns>死ぬ・壊れるなら true</returns>
	bool PredictShatterlineBreak(ArcanaEngine::IImGuiEditable* e, int damage, const std::vector<ArcanaEngine::IImGuiEditable*>& hits) const {
		return rig_.PredictShatterlineBreak(e, damage, hits);
	}
	/// <summary>ボス戦の調整 UI（Debug のみ中身あり）</summary>
	/// <param name="changed">値を書き換えたら true にする（呼ぶ側が保存する）</param>
	void OnImGuiTuning(bool& changed);

	/// <summary>撃破イベントを一度だけ通知する（呼ぶたびに消費される）</summary>
	/// <returns>撃破の検出直後の1回だけ true</returns>
	bool ConsumeBossDefeated();
	/// <summary>直近の撃破で得たスコア値（撃破検出時点の Gameplay ScoreValue をキャプチャ）</summary>
	/// <returns>スコア値</returns>
	int GetLastBossScoreValue() const { return bossDefeatedScoreValue_; }

private:
	IBossStageHost* host_   = nullptr;
	ArcanaEngine::Camera*         camera_ = nullptr;

	ArcanaEngine::IImGuiEditable* boss_   = nullptr; // スポーンしたボス本体（撃破で null 化）
	BossBrainCommand* brain_ = nullptr; // ボスの AI（参照のみ。EnemyController が持つ。boss_ と一緒に null 化）
	bool  bossSpawned_ = false;

	// 撃破イベント（ConsumeBossDefeated で一度だけ読み出される）
	bool bossJustDefeated_ = false;
	int  bossDefeatedScoreValue_ = 0;

	// アリーナ / プレイヤー地上移動。寸法は BossArenaGeometry.json（gen_boss_arena.py が書く）で上書き
	ArcanaEngine::Vector3 arenaCenter_{ 0.0f, 0.0f, 0.0f };
	float   arenaRadius_ = 30.0f;          // プレイヤーが出られる範囲（中心からの半径）
	float   groundY_     = 0.0f;           // プレイヤー原点（足元）の接地高さ
	float   arenaYaw_    = 0.0f;           // アリーナの前（ボスのいる向き）。谷から入ってくる向きにそろえる
	float   seaY_        = -150.0f;        // 海面
	float   waterRadius_ = 36.0f;          // 足場の薄い水の円（縁石の内側）
	float   camArenaRadius_ = 0.0f;        // カメラが出られる水平の半径（柱の内側）。0 で制限なし
	ArcanaEngine::Vector2 groundVelocity_{ 0.0f, 0.0f }; // XZ 慣性（x=worldX, y=worldZ）
	float   playerMoveSpeed_ = 12.0f;
	float   playerSmoothTime_ = 0.12f;
	float   playerStartBack_  = 6.0f;      // ボス手前（-Z側）にこの距離だけ離して開始
	float   dodgeDashSpeed_   = 40.0f;     // 回避ダッシュの初速（units/sec。groundVelocity_ に加算し慣性で減衰）
	// 被弾ノックバック
	float   knockbackTimer_     = 0.0f;    // >0 の間は移動入力を無視して減速だけさせる
	float   knockLightSpeed_    = 16.0f;   // 弾：初速 [m/s]
	float   knockLightTime_     = 0.2f;    // 弾：入力無効時間 [s]
	float   knockLightHop_      = 0.3f;    // 弾：跳ね上げ高さ [m]
	float   knockHeavySpeed_    = 40.0f;   // 近接：初速 [m/s]
	float   knockHeavyTime_     = 0.6f;    // 近接：入力無効時間 [s]
	float   knockHeavyHop_      = 1.2f;    // 近接：跳ね上げ高さ [m]
	float   knockbackDecayTime_ = 0.35f;   // ノックバック中の減速の時定数 [s]（通常移動より長く滑らせる）
	float   knockbackDuration_  = 0.0f;    // 今回のノックバックの全長（跳ね上げの進行度に使う）
	float   knockbackHop_       = 0.0f;    // 今回の跳ね上げ高さ
	float   guardPushTimer_     = 0.0f;    // ガードの後退の経過時間 [s]（guardPushDuration_ に達したら終わり）
	float   guardPushDuration_  = 0.0f;    // 今回の後退の全長 [s]（0 なら後退していない）
	ArcanaEngine::Vector2 guardPushOffset_    = { 0.0f, 0.0f }; // 今回の後退の移動量（ワールドXZ）[m]
	// 扇状の移動（エイムが合っている間、横の入力でボスとの距離を保ったまま回り込む）。
	// ON/OFF とカメラが回る割合は部位ロック（BossPartLock.json）が持つ
	float   orbitMinRadius_   = 1.5f;      // ボスにこれより近い時は回り込まない（向きが決まらない）[m]
	float   aimOnBossRadius_  = 3.5f;      // フリーの時、視線がボスの中心からこの距離以内なら「乗っている」[m]

	/// <summary>
	/// 扇状の移動の 1 フレーム分：地上速度を「ボスから離れる向き」と「ボスの周り」に分けて、距離は前者、角度は後者で進める。
	/// 回った角度だけ速度の向きを回し、カメラの yaw はその一部（案 F の割合）だけ回す
	/// </summary>
	/// <param name="pos">自機の位置（書き換える）</param>
	/// <param name="bossPos">ボスの中心</param>
	/// <param name="dt">経過時間 [秒]</param>
	void IntegrateOrbitMove(ArcanaEngine::Vector3& pos, const ArcanaEngine::Vector3& bossPos, float dt);

	// ボス配置
	float   bossHeight_  = 3.4f;   // ボス中心の接地高さ（脚の分だけ高い。BossRig の bodyHeight_ と同じ）
	float   bossForward_ = 12.0f;  // アリーナ中心から +Z にこの距離

	// ----- カメラ（プレイヤー周回・yaw/pitch 駆動の3モード）-----
	enum class BossCamMode { kFree, kLockOn };
	BossCamMode camMode_ = BossCamMode::kFree;
	float camYaw_   = 0.0f;   // 周回方位角（rad）。カメラ forward の水平向き
	float camPitch_ = 0.15f;  // 俯角（rad）。下向き＋
	// 一瞬スナップ（ターゲットカメラ）
	float snapTimer_    = -1.0f; // >=0 で進行中
	float snapDuration_ = 0.25f;
	float snapFromYaw_ = 0.0f, snapFromPitch_ = 0.0f, snapToYaw_ = 0.0f, snapToPitch_ = 0.0f;
	// チューニング
	float lookSensStick_ = 2.5f;    // 右スティック全倒し時 rad/s
	float lookSensMouse_ = 0.0028f; // マウス1カウントあたり rad
	float pitchMin_ = -0.4f, pitchMax_ = 1.1f; // 俯角クランプ
	float camDistance_    = 16.0f;  // プレイヤー背後距離（周回半径）
	float camFocusHeight_ = 2.5f;   // 注視点（プレイヤー上方）高さ＝体の中心
	// 地面めり込み回避：見上げてカメラが地面下に入る角度では、プレイヤーへ寄せて地面の上に留める
	float camGroundClearance_ = 0.5f;  // 地面からカメラまでの最低余白 [m]
	float camMinDistance_     = 2.0f;  // 寄せるときの最短距離 [m]（これでも潜るなら高さを持ち上げる）
	float camDistanceReturnTime_ = 0.1f; // 寄せた距離を元へ戻すときの時定数 [s]
	float camEffectiveDistance_ = -1.0f; // 実際に使っている距離（<0 は未初期化）
	float lockSpringGain_ = 2.5f;   // ロックオンのボス方向への引き（小さいほどラグ/低精度）

	/// <summary>闘技場の寸法を BossArenaGeometry.json から読む（無ければ既定値のまま）</summary>
	void LoadArenaGeometry();
	/// <summary>HP が尽きたら撃破として参照を切る（実体は defeatedBoss_ に残す。手足を外すのは CollapseDefeatedBoss）</summary>
	void CheckBossDefeated();

	// ----- 手足と部位破壊（22 番 §7.1）-----
	// IBossRigHost / ILootDropsHost：ホストへ取り次ぐ
	/// <summary>部位・破片の実体をシーンに出す（ホストの SpawnPrefabAt へ取り次ぐ）</summary>
	/// <param name="prefab">出すプレハブ名</param>
	/// <param name="pos">出す位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* SpawnRigPiece(const std::string& prefab, const ArcanaEngine::Vector3& pos) override;
	/// <summary>部位・破片の実体をシーンから消す（ホストの DestroyEntity へ取り次ぐ）</summary>
	/// <param name="entity">消す実体</param>
	void DestroyRigPiece(ArcanaEngine::IImGuiEditable* entity) override;
	/// <summary>落とし物のプレハブを置く（当たり判定のない見た目だけ。ホストの SpawnPrefabAt へ取り次ぐ）</summary>
	/// <param name="prefab">出すプレハブ名</param>
	/// <param name="pos">出す位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* SpawnLootPiece(const std::string& prefab, const ArcanaEngine::Vector3& pos) override;
	/// <summary>落とし物の実体を消す（ホストの DestroyEntity へ取り次ぐ）</summary>
	/// <param name="entity">消す実体</param>
	void DestroyLootPiece(ArcanaEngine::IImGuiEditable* entity) override;
	/// <summary>自機の足元（落とし物を吸い寄せる先）</summary>
	/// <param name="out">足元の位置の書き込み先</param>
	/// <returns>自機がいなければ false</returns>
	bool GetLootCollectPoint(ArcanaEngine::Vector3& out) const override;
	/// <summary>シーンをまたいで残るプレイの状態を取得する（ホストの GetGameSession へ取り次ぐ）</summary>
	/// <returns>プレイの状態</returns>
	GameSession* GetGameSession() const override;

	BossRig   rig_;
	BossPartLock partLock_;             // 部位ロックと狙いの遅れ（30 番 S4・S5）。カメラは触らずレティクルの位置だけ決める
	BossStunGauge stun_;                // スタンゲージ（30 番 S6）
	BossCounter counter_;               // 相殺の受付（30 番 S7）
	BossTelegraph telegraph_;           // 攻撃の予兆の光とオーラ（30 番 S17）
	bool      finisherUsed_ = false;    // このダウンで致命の一撃を受けたか（30 番 S8）
	/// <summary>ダウンの始まり・終わりをゲージへ伝え、満タンならダウンを頼む（ボスの AI を進めた後に呼ぶ）</summary>
	void SyncStunAndDown();
	/// <summary>弱点・足元への当たりから、必殺技ゲージとスタンを溜める（BossRig::Update の後に呼ぶ）</summary>
	void ApplyPartHitRewards();
	LootDrops lootDrops_;               // 壊れた腕が落とす素材（落ち方・拾い方はシューティングと同じ）
	float     partStaggerSeconds_ = 2.0f; // 腕が壊れたときのひるみ [s]
#ifdef _DEBUG
	// ----- Debug の行動の指示（ImGui の「Debug Control」。ボスが出直しても残し、毎フレームボスへ渡す）-----
	bool debugControlEnabled_ = false;              // true の間はチェックした攻撃だけ・移動は debugAllowMove_ の時だけ
	bool debugAllowMove_ = false;                   // 移動（接近・ジャンプ）をするか
	std::vector<std::string> debugAllowedAttacks_;  // 出してよい攻撃の名前（BossAttack.json の attacks[].name）
	bool debugFireNow_ = false;                     // 次のフレームで、チェックした攻撃からすぐ 1 回出させる
	/// <summary>Debug の行動の指示をボスへ渡す（Update の最初）</summary>
	void ApplyDebugControl();
	/// <summary>Debug の行動の指示の ImGui（攻撃ごとのチェック・移動のチェック・今すぐ出す）</summary>
	void OnImGuiDebugControl();
#endif
	/// <summary>ボス戦の最初のカメラ（自機の開始位置からボスの出る位置を向く）。Enter と着陸の終点で同じ姿勢にする</summary>
	/// <param name="outEye">目の位置</param>
	/// <param name="outYaw">yaw [rad]</param>
	/// <param name="outPitch">pitch（下向き＋）[rad]</param>
	void ComputeStartCamera(ArcanaEngine::Vector3& outEye, float& outYaw, float& outPitch) const;

	// ----- 撃破の後 -----
	ArcanaEngine::IImGuiEditable* defeatedBoss_ = nullptr; // HP 0 のまま残しているボス（CollapseDefeatedBoss で破棄）

	// ----- 着陸 -----
	bool  landingActive_      = false;
	bool  landingTouchedDown_ = false;
	bool  landingTouchdownEvent_ = false;
	float landingTimer_       = 0.0f;
	float landingDuration_    = 7.0f;   // 全体 [s]
	float landingPlayerRatio_ = 0.8f;   // 自機が着くまでの割合（残りはカメラが落ち着くだけ）
	float landingStartSpeed_  = 17.0f;  // レールの終わりの速さ [m/s]（谷の点は 3 秒で 50m）
	float landingCamLift_     = 45.0f;  // カメラが闘技場を見下ろしに上がる高さ（終点の手前の制御点）[m]
	float landingCamBack_     = 70.0f;  // 同・終点から後ろへ [m]
	float landingPlayerLift_  = 18.0f;  // 自機が上から降りてくる高さ [m]
	float landingPlayerBack_  = 20.0f;  // 同・後ろへ [m]
	float landingLookAhead_   = 120.0f; // 始めに見ている点（進む向きの先）[m]
	float landingPlayerYaw_   = 0.0f;
	ArcanaEngine::Vector3 landingCam_[4]{};           // カメラの 3 次ベジェ
	ArcanaEngine::Vector3 landingPlayer_[4]{};        // 自機の 3 次ベジェ
	ArcanaEngine::Vector3 landingLookStart_{};        // 始めに見ている点
	ArcanaEngine::Vector3 landingFocusEnd_{};         // 終わりに見る点（自機の体の中心）

	/// <summary>ボス方向の yaw/pitch を算出（プレイヤー focus からボス中心へ）</summary>
	/// <param name="outYaw">yaw [rad]</param>
	/// <param name="outPitch">pitch（下向き＋）[rad]</param>
	/// <returns>求めたら true。boss_ が無ければ false（出力は変えない）</returns>
	bool ComputeBossYawPitch(float& outYaw, float& outPitch) const;

	std::string bossPrefab_   = "boss";
};
