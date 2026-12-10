#pragma once
#include <cmath>
#include "Enemy/Boss/IBossState.h"
#include "IImGuiEditable.h"

/// <summary>
/// プレイヤーへ向けて一定時間だけ接近する移動。params_.stopDistance まで縮まったら早期終了する。
/// </summary>
class BossMoveApproach : public BossActionState {
public:
	/// <summary>接近の移動を作る</summary>
	/// <param name="params">時間・速さ・止まる距離（BossAttack.json の actions.Approach）</param>
	explicit BossMoveApproach(const BossApproachParams& params = {})
		: params_(params) {}

	/// <summary>タイマーと終了フラグを戻し、自機の方を向く</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		timer_    = 0.0f;
		finished_ = false;
		ctx.billboardToPlayer = true;
	}

	/// <summary>自機へ向けて XZ で近づく。時間切れか停止距離に入ったら終わる</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		ctx.billboardToPlayer = true;
		timer_ += dt;
		if (timer_ >= params_.duration) { finished_ = true; return; }
		if (!ctx.boss || !ctx.player) { finished_ = true; return; }

		ArcanaEngine::Vector3* bp = ctx.boss->GetEditableTranslate();
		const ArcanaEngine::Vector3* pp = ctx.player->GetEditableTranslate();
		if (!bp || !pp) { finished_ = true; return; }

		ArcanaEngine::Vector3 d{ pp->x - bp->x, pp->y - bp->y, pp->z - bp->z };
		d.y = 0.0f;
		const float len = std::sqrt(d.x * d.x + d.z * d.z);
		if (len <= params_.stopDistance || len < kNearZeroLength) { finished_ = true; return; }

		d.x /= len; d.z /= len;
		bp->x += d.x * params_.speed * dt;
		bp->z += d.z * params_.speed * dt;
	}

	/// <summary>接近が終わったか</summary>
	/// <returns>時間切れ・停止距離に入った・ボスか自機が無い時に true</returns>
	bool IsFinished() const override { return finished_; }

private:
	// これより自機に近いときは向きが決まらないので終わる [m]
	static constexpr float kNearZeroLength = 1e-4f;
	BossApproachParams params_; // 調整値（BossAttack.json の actions.Approach）
	float timer_        = 0.0f;
	bool  finished_      = false;
};
