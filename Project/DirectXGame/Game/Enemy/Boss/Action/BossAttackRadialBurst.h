#pragma once
#include "Enemy/Boss/IBossState.h"
#include "Enemy/Boss/BossRig.h"
#include "MathUtility.h"
#include "Scene/GameScene.h"

/// <summary>
/// 全方位リング：予兆（両腕を胸の前で抱える）→360°に N 発を一斉発射→半ピッチずらしてもう1周→硬直。
/// リングの基準角はプレイヤー方向に合わせ、1周目の弾が必ずプレイヤーへ向かうようにする。
/// </summary>
class BossAttackRadialBurst : public BossVolleyAttack {
public:
	/// <summary>全方位リングを作る</summary>
	/// <param name="bulletCount">1 周の弾数</param>
	/// <param name="telegraphTime">予兆の長さ [秒]</param>
	/// <param name="params">リングの数・間隔・硬直（BossAttack.json の actions.Radial）</param>
	BossAttackRadialBurst(int bulletCount = 20, float telegraphTime = 1.0f, const BossRadialParams& params = {})
		: BossVolleyAttack(telegraphTime), bulletCount_(bulletCount), params_(params) {}

private:
	// 構え：腕の高さ [rad]（水平より少し下）
	static constexpr float kPoseRaise = 1.35f;
	// 構え：腕の振り [rad]（内へ閉じる）
	static constexpr float kPoseSwing = 0.85f;
	// 構え：腕の伸ばし具合（肘を曲げて抱え込む）
	static constexpr float kPoseReach = 0.65f;
	// 構えへ寄る時間 [秒]
	static constexpr float kPoseSmoothTime = 0.14f;

	/// <summary>両腕を胸の前で抱え込む（撃ち終わるまで保つ）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void ApplyPose(BossStateContext& ctx) override {
		if (!ctx.rig) {
			return;
		}
		for (const BossRig::Side side : { BossRig::Side::kLeft, BossRig::Side::kRight }) {
			ctx.rig->SetArmTarget(side, kPoseRaise, kPoseSwing, kPoseSmoothTime, kPoseReach);
		}
	}

	/// <summary>斉射の間隔</summary>
	/// <returns>[秒]</returns>
	float GetVolleyInterval() const override { return params_.ringInterval; }
	/// <summary>斉射の回数</summary>
	/// <returns>回数</returns>
	int GetVolleyCount() const override { return params_.ringCount; }
	/// <summary>撃ち終わってからの硬直</summary>
	/// <returns>[秒]</returns>
	float GetRecoverTime() const override { return params_.recoverTime; }

	/// <summary>自機の方向を基準に 360° へ弾を 1 周撃つ。奇数周目は半ピッチずらす</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void FireVolley(BossStateContext& ctx) override {
		if (!ctx.scene || bulletCount_ <= 0) {
			return;
		}
		const BossAimInfo aim = ComputeBossAim(ctx);
		if (!aim.valid) {
			return;
		}
		const float step = ArcanaEngine::kTwoPi / static_cast<float>(bulletCount_);
		const float base = aim.yaw + ((GetVolleysFired() % 2 == 1) ? step * 0.5f : 0.0f);
		for (int i = 0; i < bulletCount_; ++i) {
			const ArcanaEngine::Vector3 dir = BossDirFromYawPitch(base + step * static_cast<float>(i), aim.pitch);
			ctx.scene->SpawnEnemyBullet(aim.origin, dir, -1.0f, -1.0f, "EnemyBullet", nullptr, 0.0f);
		}
	}

	int   bulletCount_ = 20;
	BossRadialParams params_; // 調整値（BossAttack.json の actions.Radial）
};
