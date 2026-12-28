#pragma once
#include <cmath>
#include "Enemy/Boss/BossRig.h"
#include "Enemy/Boss/IBossState.h"
#include "Scene/GameScene.h"
#include "IImGuiEditable.h"

/// <summary>
/// 遠距離攻撃：予兆（片腕をまっすぐ自機へ向ける）→プレイヤー狙いの弾を1発発射→硬直、で終了する（次の行動は BossStateMachine が選び直す）。
/// 既存 BossAttackCommand（雑魚パイプ側・縦スライス版）の中身を移植したもの。
/// </summary>
class BossAttackRanged : public BossActionState {
	enum class Phase { kTelegraph, kActive, kRecover, kDone };

public:
	/// <summary>遠距離攻撃を作る</summary>
	/// <param name="telegraphTime">予兆の長さ [秒]</param>
	/// <param name="params">硬直（BossAttack.json の actions.Ranged）</param>
	explicit BossAttackRanged(float telegraphTime = kDefaultTelegraphTime, BossRangedParams params = {})
		: telegraphTime_(telegraphTime), params_(params) {}

	// 攻撃の表が空の時に使う予兆の長さ [秒]
	static constexpr float kDefaultTelegraphTime = 1.2f;

	/// <summary>予兆から始め、自機へ向ける腕を決める（右腕が無ければ左腕）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		phase_ = Phase::kTelegraph;
		timer_ = 0.0f;
		ctx.billboardToPlayer = true;
		if (ctx.rig && !ctx.rig->IsArmAlive(BossRig::Side::kRight)) {
			side_ = BossRig::Side::kLeft;
		}
	}

	/// <summary>予兆（腕を向ける）→自機狙いの弾を 1 発→硬直を 1 フレーム進める</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		ctx.billboardToPlayer = true;
		timer_ += dt;

		if (phase_ == Phase::kTelegraph) {
			WriteBossTelegraph(ctx, timer_, telegraphTime_, side_ == BossRig::Side::kRight);
			AimArm(ctx);
			if (timer_ >= telegraphTime_) {
				FireAtPlayer(ctx);
				phase_ = Phase::kActive;
				timer_ = 0.0f;
			}
		} else if (phase_ == Phase::kActive) {
			phase_ = Phase::kRecover;
			timer_ = 0.0f;
		} else if (phase_ == Phase::kRecover) {
			// 撃った後もしばらく腕を伸ばしたままにする
			if (timer_ < params_.recoverTime * kRecoverHoldRate) {
				AimArm(ctx);
			}
			if (timer_ >= params_.recoverTime) {
				phase_ = Phase::kDone;
			}
		}
	}

	/// <summary>遠距離攻撃が終わったか</summary>
	/// <returns>硬直まで終わったら true</returns>
	bool IsFinished() const override { return phase_ == Phase::kDone; }

private:
	// 自機の足元から狙う点までの高さ [m]
	static constexpr float kAimHeight = 1.0f;
	// 腕を向ける構えへ寄る時間 [秒]
	static constexpr float kAimSmoothTime = 0.12f;
	// 硬直のうち腕を伸ばしたままにする割合（硬直の長さに対して）
	static constexpr float kRecoverHoldRate = 0.4f;
	// これより自機に近いときは撃たない（向きが決まらない）[m]
	static constexpr float kNearZeroLength = 1e-4f;

	/// <summary>使う腕を自機へまっすぐ向ける。手足か自機が無ければ何もしない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void AimArm(BossStateContext& ctx) const {
		const ArcanaEngine::Vector3* pp = ctx.player ? ctx.player->GetEditableTranslate() : nullptr;
		if (ctx.rig && pp) {
			ctx.rig->AimArmAt(side_, { pp->x, pp->y + kAimHeight, pp->z }, kAimSmoothTime);
		}
	}

	/// <summary>ボスの位置から自機へ向けて追尾つきの弾を 1 発撃つ</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void FireAtPlayer(BossStateContext& ctx) {
		if (!ctx.boss || !ctx.player || !ctx.scene) {
			return;
		}
		const ArcanaEngine::Vector3* bp = ctx.boss->GetEditableTranslate();
		const ArcanaEngine::Vector3* pp = ctx.player->GetEditableTranslate();
		if (!bp || !pp) {
			return;
		}
		ArcanaEngine::Vector3 d{ pp->x - bp->x, pp->y - bp->y, pp->z - bp->z };
		const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
		if (len < kNearZeroLength) {
			return;
		}
		d = { d.x / len, d.y / len, d.z / len };
		// 弾速/寿命/ホーミングは EnemyBullet プレハブの bullet セクションから（負数＝プレハブ既定）。
		ctx.scene->SpawnEnemyBullet(*bp, d, -1.0f, -1.0f, "EnemyBullet", ctx.player);
	}

	Phase phase_         = Phase::kTelegraph;
	float timer_         = 0.0f;
	float telegraphTime_ = 1.2f;
	BossRig::Side side_  = BossRig::Side::kRight; // 自機へ向ける腕
	BossRangedParams params_; // 調整値（BossAttack.json の actions.Ranged）
};
