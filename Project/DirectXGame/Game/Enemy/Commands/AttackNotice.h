#pragma once
#include <string>
#include <algorithm>
#include <cmath>
#include "Vector3.h"
#include "Enemy/EnemyContext.h"
#include "IImGuiEditable.h"
#include "Components/Gameplay.h"
#include "Components/GameplayComponents.h"
#include "Effect/EffectManager.h"

/// <summary>
/// シューティングの敵の攻撃の予兆（27_EnemyModels.md §13）。
/// プレハブの effects スロット "notice" のエフェクトを出し、その長さ（totalDuration）だけ遅れて撃たせる。
/// k 発目の予兆は出現から k × 射撃間隔 [秒]、撃つのはその予兆の長さ後（＝従来の射撃時刻が全部予兆の長さだけ後ろへずれる）。
/// 予兆は画面内にいる時だけ出し、出した後に画面外へ出たらその回は撃たない。
/// 予兆はモデルに埋まらないよう、敵の前方（rotate の +Z）へ当たり判定の半径＋余裕だけ出した所に置く。
/// スロットが空の敵は予兆なしで、従来どおりの時刻に撃つ。
/// </summary>
class AttackNotice {
public:
	/// <summary>予兆を出す・予兆を追わせる・撃つ時刻かを返す。射撃するコマンドが毎フレーム呼ぶ</summary>
	/// <param name="entity">撃つ敵（予兆のエフェクト名を引き、予兆を出す位置に使う）</param>
	/// <param name="ctx">敵の入力（時刻・射撃間隔・画面内判定）</param>
	/// <param name="allowed">今の回の予兆を出してよいか（出現中・抱え直し中など、コマンド固有の止める条件）。false の間はその回を取っておく</param>
	/// <returns>このフレームに撃つなら true</returns>
	bool Update(ArcanaEngine::IImGuiEditable* entity, const EnemyContext& ctx, bool allowed) {
		if (!entity || ctx.shootIntervalSec <= 0.0f) {
			return false;
		}
		const ArcanaEngine::Vector3* pos = entity->GetEditableTranslate();
		if (!pos) {
			return false;
		}
		if (!initialized_) {
			Setup(entity);
		}
		ArcanaEngine::EffectManager* em = ArcanaEngine::EffectManager::GetInstance();

		// 予兆を敵に付いて行かせる（敵の前方へ出した所）
		if (handle_ != ArcanaEngine::kInvalidEffectHandle && em) {
			if (em->IsAlive(handle_)) {
				em->SetPosition(handle_, NoticePosition(entity, *pos));
			} else {
				handle_ = ArcanaEngine::kInvalidEffectHandle;
			}
		}

		const float secSinceSpawn = ctx.stageTimeSec - ctx.triggerSec;
		if (secSinceSpawn < 0.0f) {
			return false;
		}
		// 予兆が次の回の予兆より長いと撃つ前に次の予兆で上書きされるので、射撃間隔の内側に収める
		const float lead = (std::min)(lead_, ctx.shootIntervalSec * kMaxLeadRatio);

		// 予兆を出した回の撃つ時刻が来た（画面外へ出ていたらその回は撃たない）
		bool fire = false;
		if (pendingFireSec_ >= 0.0f && secSinceSpawn >= pendingFireSec_) {
			pendingFireSec_ = -1.0f;
			fire = ctx.CanAttackFrom(*pos);
		}

		// 新しい回の予兆。画面内にいて止める条件が無い時だけ出し、出したらその回を使ったことにする
		// （出せない間は取っておくので、画面内に入った時にその回の予兆を出す。溜まった回をまとめて出すことはない）
		const int noticeIdx = static_cast<int>(secSinceSpawn / ctx.shootIntervalSec);
		if (noticeIdx > lastNoticeIdx_ && allowed && ctx.CanAttackFrom(*pos)) {
			lastNoticeIdx_ = noticeIdx;
			if (lead <= 0.0f) {
				// 予兆なし：従来どおりすぐ撃つ
				fire = true;
			} else {
				pendingFireSec_ = secSinceSpawn + lead;
				if (em && !effectName_.empty()) {
					if (handle_ != ArcanaEngine::kInvalidEffectHandle) {
						em->Stop(handle_);
					}
					handle_ = em->Play(effectName_, NoticePosition(entity, *pos));
				}
			}
		}
		return fire;
	}

	/// <summary>出している予兆を消し、撃つ予定の回も取りやめる（コマンドが終わる時・逃げ出す時）</summary>
	void Cancel() {
		pendingFireSec_ = -1.0f;
		if (handle_ != ArcanaEngine::kInvalidEffectHandle) {
			if (ArcanaEngine::EffectManager* em = ArcanaEngine::EffectManager::GetInstance()) {
				em->Stop(handle_);
			}
			handle_ = ArcanaEngine::kInvalidEffectHandle;
		}
	}

private:
	// 予兆の長さの上限（射撃間隔の何倍まで）
	static constexpr float kMaxLeadRatio = 0.9f;
	// 予兆のエフェクトを割り当てる effects スロット名
	static constexpr const char* kNoticeSlot = "notice";
	// 予兆を当たり判定の表面からさらに前へ出す距離 [m]
	static constexpr float kNoticeForwardMargin = 0.3f;

	bool         initialized_    = false;
	std::string  effectName_;                         // 予兆のエフェクト名（空なら予兆なし）
	float        lead_           = 0.0f;              // 予兆の長さ [秒]
	int          lastNoticeIdx_  = -1;                // 最後に予兆を出した回
	float        pendingFireSec_ = -1.0f;             // 予兆を出した回を撃つ時刻（出現からの秒。負なら無し）
	ArcanaEngine::EffectHandle handle_         = ArcanaEngine::kInvalidEffectHandle;

	/// <summary>予兆を出す位置：敵の前方（rotate の +Z。自機の方を向いている敵なら自機の方）へ当たり判定の半径＋余裕だけ出した所</summary>
	/// <param name="entity">撃つ敵</param>
	/// <param name="pos">敵の位置</param>
	/// <returns>予兆の位置（ワールド）</returns>
	static ArcanaEngine::Vector3 NoticePosition(ArcanaEngine::IImGuiEditable* entity, const ArcanaEngine::Vector3& pos) {
		const ArcanaEngine::Vector3* rot = entity->GetEditableRotate();
		if (!rot) {
			return pos;
		}
		// rotate = {pitch, yaw, roll} の前方（GameScene のビルボードの向きの作り方と同じ。roll は前方を変えない）
		const float cosPitch = std::cos(rot->x);
		const ArcanaEngine::Vector3 forward{
			std::sin(rot->y) * cosPitch,
			-std::sin(rot->x),
			std::cos(rot->y) * cosPitch };
		const float distance = Gameplay::Of(entity).GetCollider().radius + kNoticeForwardMargin;
		return { pos.x + forward.x * distance, pos.y + forward.y * distance, pos.z + forward.z * distance };
	}

	/// <summary>プレハブの "notice" スロットから予兆のエフェクトとその長さを引く</summary>
	/// <param name="entity">撃つ敵</param>
	void Setup(ArcanaEngine::IImGuiEditable* entity) {
		initialized_ = true;
		effectName_ = Gameplay::Of(entity).FindEffect(kNoticeSlot);
		lead_ = 0.0f;
		if (effectName_.empty()) {
			return;
		}
		if (const ArcanaEngine::EffectManager* em = ArcanaEngine::EffectManager::GetInstance()) {
			if (const ArcanaEngine::EffectDef* def = em->FindDef(effectName_)) {
				lead_ = def->totalDuration;
			}
		}
	}
};
