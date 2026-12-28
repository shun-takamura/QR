#pragma once
#include "Enemy/Commands/IEnemyCommand.h"
#include "Enemy/EnemyContext.h"
#include "Enemy/Boss/BossStateMachine.h"
#include "IImGuiEditable.h"
#include "Primitive/PrimitiveInstance.h"
#include "Object3DInstance.h"

/// <summary>
/// EnemyController（雑魚敵と共通の登録／死亡掃除の配管）に積むための薄いアダプタ。
/// 実際の行動の選択・実行は BossStateMachine（ステートパターン）に任せる。雑魚敵の IEnemyCommand 一本道の
/// 実行順序には乗らない＝ボスの行動パターンはこのコマンド1つの中で完結する。
/// </summary>
class BossBrainCommand : public IEnemyCommand {
public:
	/// <summary>アリーナと手足を受け取ってボスの頭脳を作る（状態は待機から始まる）</summary>
	/// <param name="arenaCenter">アリーナの中心（ワールド）</param>
	/// <param name="arenaRadius">アリーナの半径 [m]（0 以下なら制限なし）</param>
	/// <param name="rig">ボスの手足（無ければ nullptr）</param>
	BossBrainCommand(const ArcanaEngine::Vector3& arenaCenter = { 0.0f, 0.0f, 0.0f }, float arenaRadius = 0.0f, BossRig* rig = nullptr)
		: arenaCenter_(arenaCenter), arenaRadius_(arenaRadius), rig_(rig) {}

	/// <summary>雑魚敵用のコンテキストをボス用に詰め替えて BossStateMachine を 1 フレーム進め、向き・点滅の色・弱点や予兆の合図を受け取る</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="entity">ボス本体の実体</param>
	/// <param name="ctx">雑魚敵と共通のコンテキスト（billboardToPlayer を書き戻す）</param>
	void Update(float dt, ArcanaEngine::IImGuiEditable* entity, EnemyContext& ctx) override {
		BossStateContext bctx;
		bctx.boss             = entity;
		bctx.player            = ctx.player;
		bctx.scene             = ctx.scene;
		bctx.billboardToPlayer = ctx.billboardToPlayer;
		bctx.arenaCenter       = arenaCenter_;
		bctx.arenaRadius       = arenaRadius_;
		bctx.rig               = rig_;

		stateMachine_.Update(dt, bctx);

		ctx.billboardToPlayer = bctx.billboardToPlayer;
		ApplyTint(entity, bctx.tint);
		exposed_ = bctx.exposed;
		counterCue_ = bctx.counter;
		telegraphCue_ = bctx.telegraph;
	}

	/// <summary>コマンドが終わったか（撃破されるまでループするので終わらない）</summary>
	/// <returns>常に false</returns>
	bool IsFinished() const override { return false; }

	/// <summary>true の間は次の行動を選ばない（BossStateMachine::SetStandDown）</summary>
	/// <param name="standDown">選ばないなら true</param>
	void SetStandDown(bool standDown) { stateMachine_.SetStandDown(standDown); }
	/// <summary>Debug の行動の指示（BossStateMachine::GetDebugControl）</summary>
	/// <returns>指示</returns>
	BossDebugControl& GetDebugControl() { return stateMachine_.GetDebugControl(); }
	/// <summary>ランダムに選ぶ攻撃の表（BossStateMachine::GetAttacks）</summary>
	/// <returns>攻撃の表</returns>
	const std::vector<BossAttackDef>& GetAttacks() const { return stateMachine_.GetAttacks(); }
	/// <summary>部位が壊れた：今の行動を打ち切ってひるむ（BossStateMachine::RequestStagger）</summary>
	/// <param name="seconds">ひるむ時間 [秒]</param>
	void RequestStagger(float seconds) { stateMachine_.RequestStagger(seconds); }
	/// <summary>最後の Update で今の行動が出した隙の弱点（硬直の間だけ。それ以外は kNone）</summary>
	/// <returns>弱点の場所と倍率</returns>
	const BossExposedDef& GetExposed() const { return exposed_; }
	/// <summary>最後の Update で今の攻撃が出した相殺の合図（相殺できる攻撃の最中だけ active）</summary>
	/// <returns>合図</returns>
	const BossCounterCue& GetCounterCue() const { return counterCue_; }
	/// <summary>最後の Update で今の攻撃が出した予兆の合図（予兆の最中だけ active）</summary>
	/// <returns>合図</returns>
	const BossTelegraphCue& GetTelegraphCue() const { return telegraphCue_; }
	/// <summary>相殺が成立した：今の攻撃の判定を消す（BossStateMachine::NotifyCountered）</summary>
	void NotifyCountered() {
		stateMachine_.NotifyCountered();
		counterCue_ = BossCounterCue{};
	}
	/// <summary>スタンが満タン：ダウンさせる（BossStateMachine::RequestDown）</summary>
	void RequestDown() { stateMachine_.RequestDown(); }
	/// <summary>ダウンを早めに終えて起き上がらせる（BossStateMachine::RequestDownEnd）</summary>
	void RequestDownEnd() { stateMachine_.RequestDownEnd(); }
	/// <summary>ダウン中か</summary>
	/// <returns>ダウン中なら true</returns>
	bool IsDown() const { return stateMachine_.GetDownRemainRatio() >= 0.0f; }
	/// <summary>ダウンの残り時間の割合</summary>
	/// <returns>0〜1。ダウンでなければ負の値</returns>
	float GetDownRemainRatio() const { return stateMachine_.GetDownRemainRatio(); }

private:
	/// <summary>点滅の色（咆哮・ひるみ・GravityOrb）をボス本体（モデルか Primitive）へ反映する。元の色は初回に控えて、重み 0 で元へ戻す</summary>
	/// <param name="entity">ボス本体（Object3DInstance でも PrimitiveInstance でもなければ何もしない）</param>
	/// <param name="tint">重ねる色（rgb）と重み（a、0〜1）</param>
	void ApplyTint(ArcanaEngine::IImGuiEditable* entity, const ArcanaEngine::Vector4& tint) {
		auto* obj = dynamic_cast<ArcanaEngine::Object3DInstance*>(entity);
		auto* prim = obj ? nullptr : dynamic_cast<ArcanaEngine::PrimitiveInstance*>(entity);
		if (!obj && !prim) {
			return;
		}
		if (!baseColorCaptured_) {
			baseColor_ = obj ? obj->GetMaterialColor() : prim->GetMesh().GetColor();
			baseColorCaptured_ = true;
		}
		const float w = (std::clamp)(tint.w, 0.0f, 1.0f);
		const ArcanaEngine::Vector4 color{
			baseColor_.x + (tint.x - baseColor_.x) * w,
			baseColor_.y + (tint.y - baseColor_.y) * w,
			baseColor_.z + (tint.z - baseColor_.z) * w,
			baseColor_.w };
		if (obj) {
			obj->SetMaterialColor(color);
		} else {
			prim->GetMesh().SetColor(color);
		}
	}

	ArcanaEngine::Vector3 arenaCenter_{ 0.0f, 0.0f, 0.0f };
	float   arenaRadius_ = 0.0f;
	BossRig* rig_ = nullptr;
	ArcanaEngine::Vector4 baseColor_{ 1.0f, 1.0f, 1.0f, 1.0f };
	bool    baseColorCaptured_ = false;
	BossExposedDef exposed_{}; // 最後の Update で出した隙の弱点
	BossCounterCue counterCue_{}; // 最後の Update で出した相殺の合図
	BossTelegraphCue telegraphCue_{}; // 最後の Update で出した予兆の合図
	BossStateMachine stateMachine_;
};
