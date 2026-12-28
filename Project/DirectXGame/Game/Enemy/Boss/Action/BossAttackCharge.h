#pragma once
#include "Enemy/Boss/IBossState.h"
#include "Components/Gameplay.h"
#include "Scene/GameScene.h"
#include "Enemy/Boss/BossRig.h"
#include "Easing.h"

/// <summary>
/// 突進：予兆（プレイヤーを向いて体を沈めて溜め）→予兆終了時のプレイヤー位置を突き抜ける直線ダッシュ→硬直。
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

	/// <summary>予兆から始め、沈み込みから戻す高さとして今の高さを控える</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		phase_ = Phase::kTelegraph;
		timer_ = 0.0f;
		ctx.billboardToPlayer = true;
		if (const ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
			baselineY_ = bp->y;
		}
	}

	/// <summary>予兆（沈み込んで溜め）→ダッシュ（判定を体の前に追従）→硬直を 1 フレーム進める</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		timer_ += dt;

		if (phase_ == Phase::kTelegraph) {
			WriteBossTelegraph(ctx, timer_, telegraphTime_);
			ctx.billboardToPlayer = true;
			SetArms(ctx, kWindRaise, kWindSwing, kWindSmoothTime); // 両腕を後ろへ引いて溜める
			const float crouch = (telegraphTime_ > kMinDuration) ? (std::min)(timer_ / telegraphTime_, 1.0f) : 1.0f;
			SetSink(ctx, params_.crouchDepth * std::sin(ArcanaEngine::kPi * 0.5f * crouch));
			WriteCounterCue(ctx, telegraphTime_ - timer_);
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
			// 走り出しで体を起こす
			SetSink(ctx, params_.crouchDepth * (1.0f - ArcanaEngine::Easing::SmoothStep01((std::min)(t / kRiseRate, 1.0f))));
			if (countered_) {
				DestroyHitVolume(ctx);
			}
			WriteCounterCue(ctx, -timer_);
			if (hitVolume_) {
				if (ArcanaEngine::Vector3* hp = hitVolume_->GetEditableTranslate()) {
					*hp = HitPos(ctx);
				}
			}
			if (t >= 1.0f) {
				DestroyHitVolume(ctx);
				ctx.counter = {};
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

	/// <summary>途中で打ち切られても、接触判定と沈み込みを残さない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnExit(BossStateContext& ctx) override {
		DestroyHitVolume(ctx);
		SetSink(ctx, 0.0f);
	}

	/// <summary>相殺された：接触判定をその場で止める（突進の動きと硬直はそのまま。実体は次の Tick で消す）</summary>
	void OnCountered() override {
		countered_ = true;
		if (hitVolume_) {
			Gameplay::Of(hitVolume_).GetCollider().enabled = false;
		}
	}

	/// <summary>突進が終わったか</summary>
	/// <returns>硬直まで終わったら true（ダッシュを始められなかった時も true）</returns>
	bool IsFinished() const override { return phase_ == Phase::kDone; }

private:
	/// <summary>体を元の高さから沈める</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <param name="depth">沈める深さ [m]（0 で元の高さ）</param>
	void SetSink(BossStateContext& ctx, float depth) {
		sink_ = depth;
		if (ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
			bp->y = baselineY_ - depth;
		}
	}

	/// <summary>接触判定の位置（沈み込みは見た目だけなので、判定の高さは変えない）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>ワールド位置</returns>
	ArcanaEngine::Vector3 HitPos(const BossStateContext& ctx) const {
		ArcanaEngine::Vector3 pos = ResolveBossHitAnchor(ctx, params_.hitLocalOffset);
		pos.y += sink_;
		return pos;
	}

	/// <summary>相殺の合図を書く（もう相殺されていれば書かない）</summary>
	/// <param name="ctx">書き込み先のコンテキスト</param>
	/// <param name="secondsToThreat">ダッシュまでの時間 [秒]（始まった後は 0 以下）</param>
	void WriteCounterCue(BossStateContext& ctx, float secondsToThreat) const {
		if (!countered_) {
			ctx.counter = { true, secondsToThreat, secondsToThreat, HitPos(ctx) };
		}
	}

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
		// 溜めの終わり際に相殺されていたら、判定を出さずに走り抜ける
		if (!countered_) {
			hitVolume_ = ctx.scene->SpawnEnemyAt("BossMeleeHit", HitPos(ctx));
		}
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
	// 走り出しで体を起こし切るまで（突進の時間に対する割合）
	static constexpr float kRiseRate = 0.25f;
	// これより短い突進の時間は最初から終わりとみなす [秒]
	static constexpr float kMinDuration = 1e-4f;

	Phase phase_ = Phase::kTelegraph;
	float timer_ = 0.0f;

	float telegraphTime_ = 0.9f;
	BossChargeParams params_; // 調整値（BossAttack.json の actions.Charge）

	ArcanaEngine::Vector3 startPos_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 goalPos_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::IImGuiEditable* hitVolume_ = nullptr;
	float baselineY_ = 0.0f; // 沈み込む前の体の高さ
	float sink_ = 0.0f;      // 今沈めている深さ [m]
	bool countered_ = false; // 相殺されたか（この突進の判定は出さない）
};
