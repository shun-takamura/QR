#pragma once
#include "Enemy/Boss/IBossState.h"
#include "Scene/GameScene.h"
#include "Enemy/Boss/BossRig.h"
#include "Easing.h"

/// <summary>
/// 突進：予兆（プレイヤーを向いて溜め）→予兆終了時のプレイヤー位置を突き抜ける直線ダッシュ→硬直。
/// ダッシュ中は "BossMeleeHit"（EnemyAttack の判定プレハブ）を体の前に追従させて接触ダメージにする。
/// 目標は予兆の終わりに一度だけ確定するので、溜めを見てから横に避ければかわせる。
/// </summary>
class BossAttackCharge : public BossActionState {
	enum class Phase { kTelegraph, kDash, kRecover, kDone };

public:
	/// <summary>突進を作る</summary>
	/// <param name="telegraphTime">予兆（溜め）の長さ [秒]</param>
	/// <param name="params">突進の調整値（BossAttack.json の actions.Charge）</param>
	explicit BossAttackCharge(float telegraphTime = 0.9f, const BossChargeParams& params = {})
		: telegraphTime_(telegraphTime), params_(params) {}

	/// <summary>予兆から始める（タイマーを 0 に、自機の方を向く）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		phase_ = Phase::kTelegraph;
		timer_ = 0.0f;
		ctx.billboardToPlayer = true;
	}

	/// <summary>予兆（溜め・点滅）→ダッシュ（判定を体の前に追従）→硬直を 1 フレーム進める</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		timer_ += dt;

		if (phase_ == Phase::kTelegraph) {
			SetBossTelegraphTint(ctx, kBossMeleeTelegraphTint, timer_, telegraphTime_);
			ctx.billboardToPlayer = true;
			SetArms(ctx, kWindRaise, kWindSwing, kWindSmoothTime); // 両腕を後ろへ引いて溜める
			if (timer_ >= telegraphTime_) {
				if (!BeginDash(ctx)) { phase_ = Phase::kDone; return; }
				phase_ = Phase::kDash;
				timer_ = 0.0f;
			}
		} else if (phase_ == Phase::kDash) {
			// 突進中は向きを固定（振り向かない）。両腕を前へ突き出す
			ctx.billboardToPlayer = false;
			SetArms(ctx, kDashRaise, kDashSwing, kDashSmoothTime);
			float t = (params_.dashDuration > kMinDuration) ? (timer_ / params_.dashDuration) : 1.0f;
			if (t > 1.0f) {
				t = 1.0f;
			}
			const float e = ArcanaEngine::Easing::SmoothStep01(t);
			if (ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
				bp->x = startPos_.x + (goalPos_.x - startPos_.x) * e;
				bp->z = startPos_.z + (goalPos_.z - startPos_.z) * e;
			}
			if (hitVolume_) {
				if (ArcanaEngine::Vector3* hp = hitVolume_->GetEditableTranslate()) {
					*hp = ResolveBossHitAnchor(ctx, params_.hitLocalOffset);
				}
			}
			if (t >= 1.0f) {
				DestroyHitVolume(ctx);
				phase_ = Phase::kRecover;
				timer_ = 0.0f;
			}
		} else if (phase_ == Phase::kRecover) {
			// 硬直の間は突進の向きのまま振り向かない（背中に回り込めるように）。背中に弱点を出す（30 番 §2.1）
			ctx.billboardToPlayer = false;
			ctx.exposed = params_.exposed;
			if (timer_ >= params_.recoverTime) {
				phase_ = Phase::kDone;
			}
		}
	}

	/// <summary>途中で打ち切られても接触判定を残さないよう消す</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnExit(BossStateContext& ctx) override {
		DestroyHitVolume(ctx);
	}

	/// <summary>突進が終わったか</summary>
	/// <returns>硬直まで終わったら true（ダッシュを始められなかった時も true）</returns>
	bool IsFinished() const override { return phase_ == Phase::kDone; }

private:
	/// <summary>ダッシュの始点・終点（自機を突き抜けた先、アリーナ内）を確定し、接触判定を出す</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>始められたら true。照準が取れない・シーンが無ければ false</returns>
	bool BeginDash(BossStateContext& ctx) {
		const BossAimInfo aim = ComputeBossAim(ctx);
		if (!aim.valid || !ctx.scene) {
			return false;
		}
		startPos_ = aim.origin;
		// プレイヤーの位置を params_.overshoot だけ突き抜ける
		const float len = aim.distXZ + params_.overshoot;
		goalPos_ = {
			startPos_.x + std::sin(aim.yaw) * len,
			startPos_.y,
			startPos_.z + std::cos(aim.yaw) * len,
		};
		ClampToBossArena(ctx, goalPos_);
		hitVolume_ = ctx.scene->SpawnEnemyAt("BossMeleeHit", ResolveBossHitAnchor(ctx, params_.hitLocalOffset));
		if (hitVolume_) {
			hitVolume_->SetRotate({ 0.0f, aim.yaw, 0.0f });
		}
		return true;
	}

	/// <summary>両腕に同じ構えを指示する。手足が無ければ何もしない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <param name="raise">構え [ラジアン]</param>
	/// <param name="swing">振り [ラジアン]</param>
	/// <param name="smoothTime">目標の構えへ寄る時間 [秒]</param>
	static void SetArms(BossStateContext& ctx, float raise, float swing, float smoothTime) {
		if (!ctx.rig) {
			return;
		}
		ctx.rig->SetArmTarget(BossRig::Side::kLeft, raise, swing, smoothTime);
		ctx.rig->SetArmTarget(BossRig::Side::kRight, raise, swing, smoothTime);
	}

	/// <summary>接触判定の実体を消す。無ければ何もしない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void DestroyHitVolume(BossStateContext& ctx) {
		if (!hitVolume_) {
			return;
		}
		if (ctx.scene) {
			ctx.scene->DestroyDynamicEntity(hitVolume_);
		}
		hitVolume_ = nullptr;
	}

	// 溜め：両腕を後ろへ引く構え [rad]
	static constexpr float kWindRaise = -0.5f;
	// 溜め：両腕の振り [rad]
	static constexpr float kWindSwing = -0.4f;
	// 溜め：構えへ寄る時間 [秒]
	static constexpr float kWindSmoothTime = 0.2f;
	// 突進：両腕を前へ突き出す構え [rad]
	static constexpr float kDashRaise = 1.45f;
	// 突進：両腕の振り [rad]
	static constexpr float kDashSwing = 0.25f;
	// 突進：構えへ寄る時間 [秒]
	static constexpr float kDashSmoothTime = 0.05f;
	// これより短い突進の時間は最初から終わりとみなす [秒]
	static constexpr float kMinDuration = 1e-4f;

	Phase phase_ = Phase::kTelegraph;
	float timer_ = 0.0f;

	float telegraphTime_ = 0.9f;
	BossChargeParams params_; // 調整値（BossAttack.json の actions.Charge）

	ArcanaEngine::Vector3 startPos_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 goalPos_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::IImGuiEditable* hitVolume_ = nullptr;
};
