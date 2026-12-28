#pragma once
#include <algorithm>
#include "Camera.h"
#include "Easing.h"
#include "Enemy/Boss/BossRig.h"
#include "Enemy/Boss/IBossState.h"
#include "IImGuiEditable.h"
#include "Scene/GameScene.h"
#include "SoundManager.h"

/// <summary>
/// ダウン（30_BossInteraction.md §3.1.7）：スタンが満タンになったら、その場に沈んで動かず、ずっと胴の正面に弱点を出す。
/// どの状態からでも IBossState::OnStunFull でここへ移る。致命の一撃が終わると早めに起き上がる（OnDownEndRequested）。
/// ダウン中に部位が壊れても、ひるみでダウンを打ち切らない
/// </summary>
class BossDown : public BossActionState {
public:
	/// <summary>ダウンを作る</summary>
	/// <param name="params">長さ・沈み・腕・弱点（BossAttack.json の actions.Down）</param>
	explicit BossDown(const BossDownParams& params = {}) : params_(params) {}

	/// <summary>戻す高さとして今の高さを控え、画面を揺らして音を鳴らす</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		timer_ = 0.0f;
		ctx.billboardToPlayer = false;
		if (const ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
			baseY_ = bp->y;
		}
		if (ArcanaEngine::Camera* cam = ctx.scene ? ctx.scene->GetCamera() : nullptr) {
			cam->Shake(params_.shakeIntensity, params_.shakeDuration);
		}
		ArcanaEngine::SoundManager::GetInstance()->Play2DSound("se_shockwave");
	}

	/// <summary>沈む → 動かない → 起き上がる。その間ずっと腕を垂らし、弱点を出す</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		timer_ += dt;
		ctx.billboardToPlayer = false;
		const float sink = ArcanaEngine::Easing::Progress01(timer_, params_.sinkSeconds);
		const float rise = ArcanaEngine::Easing::Progress01(params_.duration - timer_, params_.riseSeconds);
		const float amount = ArcanaEngine::Easing::SmoothStep01((std::min)(sink, rise));
		if (ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
			bp->y = baseY_ - params_.sinkDepth * amount;
		}
		if (ctx.rig) {
			ctx.rig->SetArmTarget(BossRig::Side::kLeft, params_.armRaise, params_.armSwing, kArmSmoothTime);
			ctx.rig->SetArmTarget(BossRig::Side::kRight, params_.armRaise, params_.armSwing, kArmSmoothTime);
		}
		ctx.exposed = params_.exposed;
	}

	/// <summary>高さを元へ戻し、また自機の方を向くようにする。起き上がってすぐには攻撃させない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnExit(BossStateContext& ctx) override {
		if (ArcanaEngine::Vector3* bp = ctx.boss ? ctx.boss->GetEditableTranslate() : nullptr) {
			bp->y = baseY_;
		}
		ctx.billboardToPlayer = true;
		ctx.brain->attackCooldown = (std::max)(ctx.brain->attackCooldown, ctx.brain->tuning.afterStaggerAttackCooldown);
	}

	/// <summary>部位が壊れてもダウンを続ける</summary>
	/// <param name="staggerSeconds">ひるむ時間 [秒]（使わない）</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ（使わない）</param>
	/// <returns>常に nullptr</returns>
	std::unique_ptr<IBossState> OnPartBroken([[maybe_unused]] float staggerSeconds, [[maybe_unused]] BossStateContext& ctx) override {
		return nullptr;
	}
	/// <summary>もうダウンしているので移らない</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ（使わない）</param>
	/// <returns>常に nullptr</returns>
	std::unique_ptr<IBossState> OnStunFull([[maybe_unused]] BossStateContext& ctx) override { return nullptr; }

	/// <summary>残り時間の割合</summary>
	/// <returns>1（入った時）〜 0（終わり）</returns>
	float GetDownRemainRatio() const override { return ArcanaEngine::Easing::Progress01(params_.duration - timer_, params_.duration); }
	/// <summary>残りを飛ばして起き上がり始める</summary>
	void OnDownEndRequested() override { timer_ = (std::max)(timer_, params_.duration - params_.riseSeconds); }

	/// <summary>ダウンが終わったか</summary>
	/// <returns>長さが過ぎたら true</returns>
	bool IsFinished() const override { return timer_ >= params_.duration; }

private:
	// 腕が目標へ寄る時間 [秒]
	static constexpr float kArmSmoothTime = 0.2f;

	BossDownParams params_; // 調整値（BossAttack.json の actions.Down）
	float timer_ = 0.0f;
	float baseY_ = 0.0f;
};
