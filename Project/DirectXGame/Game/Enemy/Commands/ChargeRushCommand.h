#pragma once
#include <cmath>
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "Components/Gameplay.h"
#include "IImGuiEditable.h"

/// <summary>
/// 突進型の溜め→突進コマンド。
///   Phase::kCharge : chargeTime_ 秒待機、プレイヤー方向を向く
///   Phase::kRush   : 溜め完了時の方向へ高速直線移動。この間だけ接触ダメージ（ジャスト回避対象）
/// コライダーはずっと ON（自機の弾・近接・必殺技はどのフェーズでも当たる）。自機への接触ダメージは
/// EnemyContext::contactDamageActive（突進中だけ true）で決まり、コライダーの ON/OFF では切り替えない。
/// スプライン終端到達後（EnemyController に渡されてから）すぐ OnEnter が呼ばれる前提。
/// 溜めに入ったら口（頭骨と顎）を開き、突進中も開いたまま（EnemyRigState::openTarget。27 番 §5）。
/// 閉じている間は外殻が貫通しない弾を弾き、開いている間はコアに何でも効く
/// </summary>
class ChargeRushCommand : public IEnemyCommand {
	enum class Phase { kApproach, kCharge, kRush, kDone };

public:
	/// <summary>溜め→突進のコマンドを作る</summary>
	/// <param name="chargeTime">溜めの長さ [秒]</param>
	/// <param name="rushSpeed">突進の速さ [m/秒]</param>
	/// <param name="rushMaxDistance">突進で進む距離 [m]（進みきったら終わる）</param>
	explicit ChargeRushCommand(float chargeTime = 1.5f, float rushSpeed = 55.0f,
		float rushMaxDistance = 120.0f)
		: chargeTime_(chargeTime), rushSpeed_(rushSpeed), rushMaxDistance_(rushMaxDistance) {}

	/// <summary>スプラインの終端待ち（Approach）から始める</summary>
	/// <param name="entity">敵（使わない）</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void OnEnter(ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		phase_        = Phase::kApproach;
		chargeTimer_  = 0.0f;
		rushTraveled_ = 0.0f;
		// Approach 中はスプライン追従に任せる（requestDetach しない）
		ctx.billboardToPlayer = true;
		SetMouthOpen(entity, false);
	}

	/// <summary>終端待ち→溜め（自機の方向を固定し続ける）→突進（接触ダメージあり）を 1 フレーム進める</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="entity">敵</param>
	/// <param name="ctx">敵の入力と結果の書き込み先（切り離し・自由移動・接触ダメージを書く）</param>
	void Update(float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		// Approach: スプライン終端に到達するまで待機
		if (phase_ == Phase::kApproach) {
			ctx.billboardToPlayer = true;
			if (ctx.splineArrived) {
				phase_ = Phase::kCharge;
				chargeTimer_ = 0.0f;
				ctx.requestDetach = true; // 以降は自由移動
				SetMouthOpen(entity, true);
			}
			return;
		}
		if (phase_ == Phase::kCharge) {
			ctx.billboardToPlayer = true;
			// 完了時の突進方向をプレイヤー方向で固定
			if (entity && ctx.player) {
				ArcanaEngine::Vector3* pos  = entity->GetEditableTranslate();
				ArcanaEngine::Vector3* ppos = ctx.player->GetEditableTranslate();
				if (pos && ppos) {
					ArcanaEngine::Vector3 d{ ppos->x - pos->x, ppos->y - pos->y, ppos->z - pos->z };
					const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
					if (len > kNearZeroLength) {
						rushDir_ = { d.x / len, d.y / len, d.z / len };
					}
				}
			}
			chargeTimer_ += dt;
			if (chargeTimer_ >= chargeTime_) {
				phase_ = Phase::kRush;
				ctx.billboardToPlayer = false;
				ctx.useFreeVelocity = true;
				ctx.freeVelocity = {
					rushDir_.x * rushSpeed_, rushDir_.y * rushSpeed_, rushDir_.z * rushSpeed_ };
			}
		} else if (phase_ == Phase::kRush) {
			ctx.billboardToPlayer = false;
			ctx.useFreeVelocity   = true;
			ctx.contactDamageActive = true; // 突進中のみ接触ダメージ（ジャスト回避対象）
			ctx.freeVelocity      = {
				rushDir_.x * rushSpeed_, rushDir_.y * rushSpeed_, rushDir_.z * rushSpeed_ };
			rushTraveled_ += rushSpeed_ * dt;
			if (rushTraveled_ >= rushMaxDistance_) {
				phase_ = Phase::kDone;
			}
		}
	}

	/// <summary>突進が終わったか</summary>
	/// <returns>突進で rushMaxDistance を進みきったら true</returns>
	bool IsFinished() const override { return phase_ == Phase::kDone; }

private:
	/// <summary>口（頭骨と顎）を開く・閉じる目標を書く（動かすのは EnemyRigPart）</summary>
	/// <param name="entity">Rusher のコア</param>
	/// <param name="open">開くなら true</param>
	static void SetMouthOpen(ArcanaEngine::IImGuiEditable* entity, bool open) {
		if (entity) {
			Gameplay::Of(entity).GetRigState().openTarget = open ? 1.0f : 0.0f;
		}
	}

	// これより自機に近いときは突進の向きを更新しない [m]
	static constexpr float kNearZeroLength = 0.01f;
	Phase   phase_          = Phase::kApproach;
	float   chargeTime_     = 1.5f;
	float   chargeTimer_    = 0.0f;
	float   rushSpeed_      = 55.0f;
	float   rushMaxDistance_ = 120.0f;
	float   rushTraveled_   = 0.0f;
	ArcanaEngine::Vector3 rushDir_{ 0.0f, 0.0f, 1.0f };
};
