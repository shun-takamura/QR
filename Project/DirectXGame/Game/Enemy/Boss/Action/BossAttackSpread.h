#pragma once
#include "Enemy/Boss/IBossState.h"
#include "Enemy/Boss/BossRig.h"
#include "Scene/GameScene.h"

/// <summary>
/// 扇状弾：予兆（両腕を真横に広げる）→プレイヤー方向へ扇形に N 発、を角度を半ピッチずつずらして数回連射→硬直。
/// 各斉射の直前に照準を取り直すので、横移動し続けないと隙間に入れない。
/// </summary>
class BossAttackSpread : public BossVolleyAttack {
public:
	/// <summary>扇状弾を作る</summary>
	/// <param name="bulletCount">1 斉射の弾数</param>
	/// <param name="telegraphTime">予兆の長さ [秒]</param>
	/// <param name="params">扇の幅・斉射の数と間隔・硬直（BossAttack.json の actions.Spread）</param>
	BossAttackSpread(int bulletCount = 7, float telegraphTime = 0.8f, const BossSpreadParams& params = {})
		: BossVolleyAttack(telegraphTime), bulletCount_(bulletCount), params_(params) {}

private:
	// 構え：腕の高さ [rad]（水平）
	static constexpr float kPoseRaise = 1.57f;
	// 構え：腕の振り [rad]（外へ開いて真横まで）
	static constexpr float kPoseSwing = -1.28f;
	// 構えへ寄る時間 [秒]
	static constexpr float kPoseSmoothTime = 0.12f;

	/// <summary>両腕を真横に広げる（撃ち終わるまで保つ）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void ApplyPose(BossStateContext& ctx) override {
		if (!ctx.rig) {
			return;
		}
		for (const BossRig::Side side : { BossRig::Side::kLeft, BossRig::Side::kRight }) {
			ctx.rig->SetArmTarget(side, kPoseRaise, kPoseSwing, kPoseSmoothTime);
		}
	}

	/// <summary>斉射の間隔</summary>
	/// <returns>[秒]</returns>
	float GetVolleyInterval() const override { return params_.volleyInterval; }
	/// <summary>斉射の回数</summary>
	/// <returns>回数</returns>
	int GetVolleyCount() const override { return params_.volleyCount; }
	/// <summary>撃ち終わってからの硬直</summary>
	/// <returns>[秒]</returns>
	float GetRecoverTime() const override { return params_.recoverTime; }

	/// <summary>照準を取り直し、自機の方向へ扇形に 1 斉射する。奇数回目は半ピッチずらす</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void FireVolley(BossStateContext& ctx) override {
		if (!ctx.scene || bulletCount_ <= 0) {
			return;
		}
		const BossAimInfo aim = ComputeBossAim(ctx);
		if (!aim.valid) {
			return;
		}
		const float step = (bulletCount_ > 1) ? params_.spreadAngle / static_cast<float>(bulletCount_ - 1) : 0.0f;
		const float start = -params_.spreadAngle * 0.5f + ((GetVolleysFired() % 2 == 1) ? step * 0.5f : 0.0f);
		for (int i = 0; i < bulletCount_; ++i) {
			const ArcanaEngine::Vector3 dir = BossDirFromYawPitch(aim.yaw + start + step * static_cast<float>(i), aim.pitch);
			ctx.scene->SpawnEnemyBullet(aim.origin, dir, -1.0f, -1.0f, "EnemyBullet", nullptr, 0.0f);
		}
	}

	int   bulletCount_ = 7;
	BossSpreadParams params_; // 調整値（BossAttack.json の actions.Spread）
};
