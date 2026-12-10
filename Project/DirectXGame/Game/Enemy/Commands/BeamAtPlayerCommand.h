#pragma once
#include <cstdint>
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "IImGuiEditable.h"
#include "Scene/GameScene.h"

/// <summary>
/// 定位置の砲台（Turret）用：射撃間隔ごとに、自機へ赤黒のビームを撃つ（27_EnemyModels.md §4）。
/// ビームの予兆（細い赤線で狙う→向きを固定）・発射・当たり判定は EnemyBeamPart が持つ。このコマンドは撃ち始めを決めるだけ。
/// ビームの間はコアの向きを EnemyBeamPart がビームに合わせるので、自機の方を向かせる（ビルボード）のを止める。
/// IsFinished() は常に false（固定砲台は撃破されるまで居座る）。
/// </summary>
class BeamAtPlayerCommand : public IEnemyCommand {
public:
	/// <summary>出現からの経過秒で射撃間隔を数え、間隔ごとにビームを始める（撃っている途中・画面外ではその回を飛ばす）</summary>
	/// <param name="dt">経過時間 [秒]（時刻は ctx.stageTimeSec で数えるので使わない）</param>
	/// <param name="entity">砲台のコア</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void Update([[maybe_unused]] float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		if (!entity || !ctx.scene) {
			return;
		}
		const bool beaming = beamId_ != 0 && ctx.scene->IsEnemyBeamActive(beamId_);
		ctx.billboardToPlayer = !beaming;
		if (beaming || !ctx.player || ctx.shootIntervalSec <= 0.0f) {
			return;
		}
		beamId_ = 0;

		const float secSinceSpawn = ctx.stageTimeSec - ctx.triggerSec;
		if (secSinceSpawn < 0.0f) {
			return;
		}
		const int shotIdx = static_cast<int>(secSinceSpawn / ctx.shootIntervalSec);
		if (shotIdx <= lastShotIdx_) {
			return;
		}
		lastShotIdx_ = shotIdx;
		// 画面外から撃たれると理不尽なので、画面内にいる時だけ撃つ（飛ばした回は溜めない）
		if (const ArcanaEngine::Vector3* pos = entity->GetEditableTranslate()) {
			if (!ctx.CanAttackFrom(*pos)) {
				return;
			}
		}
		beamId_ = ctx.scene->StartEnemyBeam(entity);
		ctx.billboardToPlayer = (beamId_ == 0);
	}

	/// <summary>コマンドが終わったか（固定砲台は終わらない）</summary>
	/// <returns>常に false</returns>
	bool IsFinished() const override { return false; }

private:
	int      lastShotIdx_ = -1;
	uint32_t beamId_      = 0; // 予兆か撃っている途中のビーム（0 なら無し）
};
