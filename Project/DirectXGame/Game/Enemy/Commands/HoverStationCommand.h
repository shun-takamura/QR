#pragma once
#include <cmath>
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "IImGuiEditable.h"
#include "Scene/GameScene.h"
#include "SoundManager.h"
#include "Camera.h"
#include "Components/Gameplay.h"
#include "Effect/EffectManager.h"
#include "Enemy/Commands/AttackNotice.h"
#include "Material.h"
#include "Object3DInstance.h"

/// <summary>
/// 画面内停止型（ScreenHover）の敵コマンド。
/// - OnEnter でスプライン追従を切り離す
/// - Approach: カメラ相対の停止点（ctx.hoverOffset）へ hoverApproachSpeed で飛来
///   ctx.hoverTeleport なら飛んで来ずに停止点へ置き、effects スロット "spawn" のエフェクトを出す。
///   そのエフェクトの長さの間は出現中で、モデルはブロックノイズのディゾルブで現れ、撃たない（27 番 §12）
/// - Hold: 到達後はカメラ相対にロック（毎フレ world = camPos + camRot*offset）
///   ＝カメラが進んでもプレイヤーから見て静止して見える。並行して射撃間隔ごとに予兆（AttackNotice）を出してから撃つ
/// - hoverHoldDuration 経過で IsFinished → 次コマンド（RetreatCommand）で逃走
/// </summary>
class HoverStationCommand : public IEnemyCommand {
public:
	/// <summary>スプライン追従を切り離し、停止時間を ctx から受け取って飛来から始める</summary>
	/// <param name="entity">動かす敵（このコマンドでは使わない）</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void OnEnter([[maybe_unused]] ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		arrived_         = false;
		holdElapsed_     = 0.0f;
		holdDuration_    = ctx.hoverHoldDuration;
		appearing_       = false;
		appearElapsed_   = 0.0f;
		appearDuration_  = 0.0f;
		spawnHandle_     = ArcanaEngine::kInvalidEffectHandle;
		ctx.requestDetach     = true;
		ctx.useFreeVelocity   = false; // 自力で位置を制御
		ctx.billboardToPlayer = true;
	}

	/// <summary>カメラ相対の停止点へ飛来し、着いたらそこにロックして射撃間隔ごとに自機を撃つ</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="entity">敵</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void Update(float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		holdDuration_ = ctx.hoverHoldDuration;
		ctx.useFreeVelocity   = false;
		ctx.billboardToPlayer = true;
		if (!entity || !ctx.scene) {
			return;
		}
		ArcanaEngine::Vector3* pos = entity->GetEditableTranslate();
		if (!pos) {
			return;
		}

		// カメラ相対の停止点をワールド座標へ
		ArcanaEngine::Vector3 target = *pos;
		ArcanaEngine::Camera* cam = ctx.scene->GetCamera();
		if (cam) {
			target = CameraLocalToWorld(cam, ctx.hoverOffset);
		}

		if (!arrived_ && ctx.hoverTeleport) {
			// テレポート：停止点へ置いて出現のエフェクトを出す
			*pos = target;
			arrived_ = true;
			BeginAppear(entity, *pos);
		} else if (!arrived_) {
			// 飛来：target へ approachSpeed で近づく
			const float dx = target.x - pos->x;
			const float dy = target.y - pos->y;
			const float dz = target.z - pos->z;
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= kArriveDistance) {
				arrived_ = true;
				*pos = target;
			} else {
				float step = ctx.hoverApproachSpeed * dt;
				if (step > dist) {
					step = dist;
				}
				pos->x += dx / dist * step;
				pos->y += dy / dist * step;
				pos->z += dz / dist * step;
			}
		} else {
			// 停止：カメラ相対にロック（画面上は静止）
			*pos = target;
			UpdateAppear(dt, entity, *pos);
			if (!appearing_) {
				holdElapsed_ += dt;
			}

			// 射撃（ShootAtPlayerCommand と同様に shoot_interval_sec [秒] 周期で予兆→発射）
			// 停止位置はカメラ相対なので基本は画面内だが、hoverOffset を大きく取ると
			// 画面外に居座ることがあるので同じゲートを通す（AttackNotice が見る）。出現中は予兆を出さない
			if (ctx.player && notice_.Update(entity, ctx, !appearing_)) {
				ArcanaEngine::Vector3* ppos = ctx.player->GetEditableTranslate();
				if (ppos) {
					ArcanaEngine::Vector3 d{ ppos->x - pos->x, ppos->y - pos->y, ppos->z - pos->z };
					const float dlen = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
					if (dlen > kNearZeroLength) {
						d = { d.x / dlen, d.y / dlen, d.z / dlen };
						ctx.scene->SpawnEnemyBullet(*pos, d, -1.0f, -1.0f, "EnemyBullet", ctx.player);
						ArcanaEngine::SoundManager::GetInstance()->Play2DSound(kFireSound);
					}
				}
			}
		}
	}

	/// <summary>出している予兆を消し、出現の途中ならモデルを全部見せる（停止時間が終わって逃げ出す時）</summary>
	/// <param name="entity">敵</param>
	/// <param name="ctx">敵の入力（使わない）</param>
	void OnExit(ArcanaEngine::IImGuiEditable* entity, [[maybe_unused]] EnemyContext& ctx) override {
		notice_.Cancel();
		EndAppear(entity);
	}

	/// <summary>停止して攻撃する時間が終わったか</summary>
	/// <returns>停止点に着いてから hoverHoldDuration が過ぎたら true</returns>
	bool IsFinished() const override { return arrived_ && holdElapsed_ >= holdDuration_; }

private:
	// 撃つ音
	static constexpr const char* kFireSound = "se_enemy_bullet";
	// 停止位置までこの距離に入ったら到着とみなす [m]
	static constexpr float kArriveDistance = 0.25f;
	// これより自機に近いときは撃たない（向きが決まらない）[m]
	static constexpr float kNearZeroLength = 0.01f;
	// 出現のエフェクトが無いときの出現の長さ [秒]
	static constexpr float kDefaultAppearSec = 0.5f;
	// 出現のエフェクトを割り当てる effects スロット名
	static constexpr const char* kSpawnSlot = "spawn";
	// ブロックノイズの四角の高さ [px]
	static constexpr float kAppearBlockHeight = 14.0f;
	// ブロックノイズの四角の横の長さの最大（高さの何倍か）
	static constexpr float kAppearBlockStretch = 6.0f;
	// 黒・赤の四角になる幅（四角ごとの乱数 0..1 の単位）
	static constexpr float kAppearBlockBand = 0.35f;
	bool  arrived_      = false;
	float holdElapsed_  = 0.0f;
	float holdDuration_ = 6.0f;
	AttackNotice notice_;
	// テレポートの出現
	bool  appearing_      = false;
	float appearElapsed_  = 0.0f;
	float appearDuration_ = 0.0f;
	ArcanaEngine::EffectHandle spawnHandle_ = ArcanaEngine::kInvalidEffectHandle;

	/// <summary>テレポートの出現を始める（"spawn" スロットのエフェクトを出し、その長さを出現の長さにする）</summary>
	/// <param name="entity">現れる敵</param>
	/// <param name="pos">現れる位置</param>
	void BeginAppear(ArcanaEngine::IImGuiEditable* entity, const ArcanaEngine::Vector3& pos) {
		appearing_ = true;
		appearElapsed_ = 0.0f;
		appearDuration_ = kDefaultAppearSec;
		ApplyAppearDissolve(entity, 0.0f);
		const std::string effect = Gameplay::Of(entity).FindEffect(kSpawnSlot);
		ArcanaEngine::EffectManager* em = ArcanaEngine::EffectManager::GetInstance();
		if (effect.empty() || !em) {
			return;
		}
		if (const ArcanaEngine::EffectDef* def = em->FindDef(effect)) {
			appearDuration_ = def->totalDuration;
		}
		spawnHandle_ = em->Play(effect, pos);
	}

	/// <summary>出現の時間を進め、モデルのブロックノイズを進め、出現のエフェクトを敵に付いて行かせる</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="entity">現れる敵</param>
	/// <param name="pos">敵の今の位置</param>
	void UpdateAppear(float dt, ArcanaEngine::IImGuiEditable* entity, const ArcanaEngine::Vector3& pos) {
		if (!appearing_) {
			return;
		}
		appearElapsed_ += dt;
		if (appearElapsed_ >= appearDuration_) {
			EndAppear(entity);
		} else {
			ApplyAppearDissolve(entity, appearElapsed_ / appearDuration_);
		}
		if (spawnHandle_ == ArcanaEngine::kInvalidEffectHandle) {
			return;
		}
		ArcanaEngine::EffectManager* em = ArcanaEngine::EffectManager::GetInstance();
		if (em && em->IsAlive(spawnHandle_)) {
			em->SetPosition(spawnHandle_, pos);
		} else {
			spawnHandle_ = ArcanaEngine::kInvalidEffectHandle;
		}
	}

	/// <summary>モデルをブロックノイズで見せる（このインスタンスだけ。同じモデルの他の Hover は変えない）</summary>
	/// <param name="entity">現れる敵（Object3D でなければ何もしない）</param>
	/// <param name="rate">出現の進み 0..1（0=何も見えない / 1=全部見える）</param>
	void ApplyAppearDissolve(ArcanaEngine::IImGuiEditable* entity, float rate) {
		auto* obj = dynamic_cast<ArcanaEngine::Object3DInstance*>(entity);
		if (!obj) {
			return;
		}
		ArcanaEngine::DissolveBlock d;
		d.reveal = rate * (1.0f + kAppearBlockBand);
		d.blockHeight = kAppearBlockHeight;
		d.maxStretch = kAppearBlockStretch;
		d.band = kAppearBlockBand;
		d.time = appearElapsed_;
		ArcanaEngine::SetDissolveBlock(obj->EditDissolveOverride(), d);
		obj->SetDissolveOverrideEnabled(true);
	}

	/// <summary>出現を終え、モデルを全部見せる（ブロックノイズを外す）</summary>
	/// <param name="entity">現れた敵</param>
	void EndAppear(ArcanaEngine::IImGuiEditable* entity) {
		if (!appearing_) {
			return;
		}
		appearing_ = false;
		if (auto* obj = dynamic_cast<ArcanaEngine::Object3DInstance*>(entity)) {
			obj->SetDissolveOverrideEnabled(false);
		}
	}

	/// <summary>カメラローカルのオフセットをワールド座標へ移す（ワールド行列の各行を右/上/前の正規直交基底として使う）</summary>
	/// <param name="cam">基準のカメラ</param>
	/// <param name="off">オフセット（x=右 / y=上 / z=前方深度）</param>
	/// <returns>ワールド位置</returns>
	static ArcanaEngine::Vector3 CameraLocalToWorld(ArcanaEngine::Camera* cam, const ArcanaEngine::Vector3& off) {
		const ArcanaEngine::Matrix4x4& w = cam->GetWorldMatrix();
		const ArcanaEngine::Vector3 camPos = cam->GetTranslate();
		return {
			camPos.x + w.m[0][0] * off.x + w.m[1][0] * off.y + w.m[2][0] * off.z,
			camPos.y + w.m[0][1] * off.x + w.m[1][1] * off.y + w.m[2][1] * off.z,
			camPos.z + w.m[0][2] * off.x + w.m[1][2] * off.y + w.m[2][2] * off.z,
		};
	}
};
