#pragma once
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Scene/GameScene.h"
#include "Enemy/Commands/AttackNotice.h"

/// <summary>
/// CreateBall 用：前のアームで抱えた球を、射撃間隔ごとに自機へ投げる（27_EnemyModels.md §6）。
/// 球は重力なしで、ゆっくり自機へ曲がりながら近づく。近接で打ち返せる（球の動き・当たりは EnemyBallPart）。
/// 投げた後は球が抱え直されるまで（EnemyRigState::heldBall が 1 に戻るまで）次を投げない。投げる前に予兆（AttackNotice）を出す。
/// IsFinished() は常に false（外部から TriggerRetreat で中断する）。
/// </summary>
class ThrowBallCommand : public IEnemyCommand {
public:
	/// <summary>出現からの経過秒で間隔を数え、間隔ごとに予兆を出してから球を投げる（抱え直す途中・画面外では予兆を出さない）</summary>
	/// <param name="dt">経過時間 [秒]（時刻は ctx.stageTimeSec で数えるので使わない）</param>
	/// <param name="entity">CreateBall</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void Update([[maybe_unused]] float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		ctx.billboardToPlayer = true;
		if (!entity || !ctx.scene || !ctx.player || ctx.shootIntervalSec <= 0.0f) {
			return;
		}
		// 抱え直す途中は予兆を出さない（画面外の判定は AttackNotice が見る）
		const bool held = Gameplay::Of(entity).GetRigState().heldBall >= kHeldFull;
		if (!notice_.Update(entity, ctx, held)) {
			return;
		}
		if (Gameplay::Of(entity).GetRigState().heldBall < kHeldFull) {
			return;
		}
		ctx.scene->ThrowEnemyBall(entity);
	}

	/// <summary>出している予兆を消す（逃げ出す時）</summary>
	/// <param name="entity">敵（使わない）</param>
	/// <param name="ctx">敵の入力（使わない）</param>
	void OnExit([[maybe_unused]] ArcanaEngine::IImGuiEditable* entity, [[maybe_unused]] EnemyContext& ctx) override {
		notice_.Cancel();
	}

	/// <summary>コマンドが終わったか（TriggerRetreat で外から中断するので終わらない）</summary>
	/// <returns>常に false</returns>
	bool IsFinished() const override { return false; }

private:
	// 抱え直しが終わったとみなす割合（浮動小数の誤差を見込んで 1 より少し小さく）
	static constexpr float kHeldFull = 0.999f;
	AttackNotice notice_;
};
