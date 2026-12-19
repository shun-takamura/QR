#pragma once
#include <algorithm>
#include <cmath>
#include "MathUtility.h"
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "Enemy/Commands/AttackNotice.h"
#include "IImGuiEditable.h"
#include "Scene/GameScene.h"
#include "SoundManager.h"
#include "Camera.h"
#include "Vector3.h"

/// <summary>
/// スプライン無しで動く敵の動きの値（33_PacingDirector.md §6.2）。位置はどれもカメラのローカル（x=右 / y=上 / z=前方深度）。
/// Director が出す敵と、Pacing ウィンドウのテストの出現で使う。値は Tuning/Pacing.json の freeEnemy 欄
/// </summary>
struct OffscreenApproachParams {
	ArcanaEngine::Vector3 startOffset{ -28.0f, 6.0f, 40.0f }; // 出す所（画面の外）
	ArcanaEngine::Vector3 nearOffset{ -4.0f, 0.0f, 14.0f };   // 寄って止まる所（近接が届く距離）
	float approachSpeed = 30.0f;  // 寄る速さ [m/秒]（カメラのローカルで測る。レールの速さに関係なく画面の中を同じ速さで動く）
	float slowDistance  = 6.0f;   // 止まる所までこの距離 [m] に入ったら減速する
	float holdSec       = 4.0f;   // 止まって攻撃する時間 [秒]（過ぎたら次のコマンド＝退避へ）
	float swayAmplitude = 0.6f;   // 止まっている間の揺れの幅 [m]（0 で揺れない）
	float swayHz        = 0.5f;   // 揺れの速さ [回/秒]
	float shootIntervalSec = 2.5f; // 射撃の間隔 [秒]（0 で撃たない。純度の倍率は出す側が掛ける）

	/// <summary>キーと変数の一覧（JsonTuning の Reader / Writer を通す）</summary>
	/// <param name="v">Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("startOffset", startOffset);
		v("nearOffset", nearOffset);
		v("approachSpeed", approachSpeed);
		v("slowDistance", slowDistance);
		v("holdSec", holdSec);
		v("swayAmplitude", swayAmplitude);
		v("swayHz", swayHz);
		v("shootIntervalSec", shootIntervalSec);
	}
};

/// <summary>
/// 画面の外から入って、自機の近くまで寄るコマンド（スプライン無し。33_PacingDirector.md §6.2）。
/// - 位置はカメラのローカル座標で持ち、毎フレームワールドへ移す（カメラが進んでも画面の中の動きは同じ）
/// - Approach：startOffset から nearOffset へ approachSpeed で寄る（最後の slowDistance で減速）
/// - Hold：nearOffset のまわりで少し揺れながら、射撃の間隔ごとに予兆（AttackNotice）を出してから撃つ
/// - holdSec 過ぎたら IsFinished → 次のコマンド（RetreatCommand）で画面の外へ
/// HoverStationCommand（Wave のカメラ相対の停止）と違い、飛来もカメラのローカルで動くので、レールが速い所でも追いつける。
/// </summary>
class OffscreenApproachCommand : public IEnemyCommand {
public:
	/// <summary>動きの値を受け取る</summary>
	/// <param name="params">動きの値（位置はカメラのローカル）</param>
	explicit OffscreenApproachCommand(const OffscreenApproachParams& params) : params_(params) {}

	/// <summary>スプライン追従を切り離し、出す所から寄り始める</summary>
	/// <param name="entity">動かす敵（使わない）</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void OnEnter([[maybe_unused]] ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		localPos_ = params_.startOffset;
		arrived_ = false;
		holdElapsed_ = 0.0f;
		ctx.requestDetach     = true;
		ctx.useFreeVelocity   = false; // 自分で位置を決める
		ctx.billboardToPlayer = true;
	}

	/// <summary>カメラのローカルで止まる所へ寄り、着いたらそこで揺れながら射撃の間隔ごとに自機を撃つ</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="entity">敵</param>
	/// <param name="ctx">敵の入力と結果の書き込み先</param>
	void Update(float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		ctx.useFreeVelocity   = false;
		ctx.billboardToPlayer = true;
		if (!entity || !ctx.scene) {
			return;
		}
		ArcanaEngine::Vector3* pos = entity->GetEditableTranslate();
		ArcanaEngine::Camera* cam = ctx.scene->GetCamera();
		if (!pos || !cam) {
			return;
		}

		if (!arrived_) {
			UpdateApproach(dt);
			*pos = CameraLocalToWorld(cam, localPos_);
			return;
		}

		holdElapsed_ += dt;
		*pos = CameraLocalToWorld(cam, SwayedHoldOffset());
		// 撃つ（HoverStationCommand と同じく、予兆を出してから撃つ。画面外なら AttackNotice が止める）
		if (ctx.player && notice_.Update(entity, ctx, true)) {
			FireAtPlayer(*pos, ctx);
		}
	}

	/// <summary>出している予兆を消す（止まる時間が終わって逃げ出す時）</summary>
	/// <param name="entity">敵（使わない）</param>
	/// <param name="ctx">敵の入力（使わない）</param>
	void OnExit([[maybe_unused]] ArcanaEngine::IImGuiEditable* entity, [[maybe_unused]] EnemyContext& ctx) override {
		notice_.Cancel();
	}

	/// <summary>止まって攻撃する時間が終わったか</summary>
	/// <returns>止まる所に着いてから holdSec 過ぎたら true</returns>
	bool IsFinished() const override { return arrived_ && holdElapsed_ >= params_.holdSec; }

private:
	// 撃つ音
	static constexpr const char* kFireSound = "se_enemy_bullet";
	// 撃つ弾のプレハブ
	static constexpr const char* kBulletPrefab = "EnemyBullet";
	// 止まる所までこの距離に入ったら着いたとみなす [m]
	static constexpr float kArriveDistance = 0.05f;
	// これより自機に近いときは撃たない（向きが決まらない）[m]
	static constexpr float kNearZeroLength = 0.01f;
	// 減速の最低の割合（止まる手前で動かなくならないように）
	static constexpr float kMinSlowRate = 0.15f;
	// 弾の速さ・寿命は弾のプレハブの値を使う（SpawnEnemyBullet の -1）
	static constexpr float kUsePrefabValue = -1.0f;
	// 揺れの縦の速さ（横に対する倍率。横と縦をずらして 8 の字に近い揺れにする）
	static constexpr float kSwayVerticalRate = 2.0f;
	// 縦の揺れの幅（横に対する倍率）
	static constexpr float kSwayVerticalAmplitude = 0.5f;

	OffscreenApproachParams params_;
	ArcanaEngine::Vector3 localPos_{ 0.0f, 0.0f, 0.0f };
	bool  arrived_     = false;
	float holdElapsed_ = 0.0f;
	AttackNotice notice_;

	/// <summary>カメラのローカルで止まる所へ近づける（最後の slowDistance は距離に比例して減速）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateApproach(float dt) {
		const ArcanaEngine::Vector3 d{
			params_.nearOffset.x - localPos_.x,
			params_.nearOffset.y - localPos_.y,
			params_.nearOffset.z - localPos_.z };
		const float dist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
		if (dist <= kArriveDistance) {
			localPos_ = params_.nearOffset;
			arrived_ = true;
			return;
		}
		float rate = 1.0f;
		if (params_.slowDistance > 0.0f && dist < params_.slowDistance) {
			rate = (std::max)(kMinSlowRate, dist / params_.slowDistance);
		}
		const float step = (std::min)(dist, params_.approachSpeed * rate * dt);
		localPos_.x += d.x / dist * step;
		localPos_.y += d.y / dist * step;
		localPos_.z += d.z / dist * step;
	}

	/// <summary>止まっている間の位置（止まる所のまわりで揺らす）</summary>
	/// <returns>カメラのローカルの位置</returns>
	ArcanaEngine::Vector3 SwayedHoldOffset() const {
		const float phase = holdElapsed_ * params_.swayHz * 2.0f * ArcanaEngine::kPi;
		return {
			params_.nearOffset.x + std::sin(phase) * params_.swayAmplitude,
			params_.nearOffset.y + std::sin(phase * kSwayVerticalRate) * params_.swayAmplitude * kSwayVerticalAmplitude,
			params_.nearOffset.z };
	}

	/// <summary>自機へ弾を 1 発撃つ</summary>
	/// <param name="from">撃つ位置（ワールド）</param>
	/// <param name="ctx">敵の入力（自機・シーン）</param>
	static void FireAtPlayer(const ArcanaEngine::Vector3& from, EnemyContext& ctx) {
		const ArcanaEngine::Vector3* ppos = ctx.player->GetEditableTranslate();
		if (!ppos) {
			return;
		}
		ArcanaEngine::Vector3 d{ ppos->x - from.x, ppos->y - from.y, ppos->z - from.z };
		const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
		if (len <= kNearZeroLength) {
			return;
		}
		d = { d.x / len, d.y / len, d.z / len };
		ctx.scene->SpawnEnemyBullet(from, d, kUsePrefabValue, kUsePrefabValue, kBulletPrefab, ctx.player);
		ArcanaEngine::SoundManager::GetInstance()->Play2DSound(kFireSound);
	}

	/// <summary>カメラのローカルの位置をワールドへ移す（ワールド行列の各行を右/上/前の基底として使う。HoverStationCommand と同じ式）</summary>
	/// <param name="cam">基準のカメラ</param>
	/// <param name="off">ローカルの位置（x=右 / y=上 / z=前方深度）</param>
	/// <returns>ワールドの位置</returns>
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
