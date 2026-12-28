#pragma once
#include <string>
#include <vector>
#include "Effect/EffectManager.h"
#include "Enemy/Boss/BossRig.h"
#include "Enemy/Boss/IBossState.h"
#include "Vector3.h"

/// <summary>
/// ボスの攻撃の予兆の見せ方（30_BossInteraction.md §2.9 (a)）。BossStagePart が持つ。
/// 攻撃の状態が書く合図（BossTelegraphCue）を受けて、使う部位だけを光らせ、返し方ごとの形のオーラを出す。
/// 溜めの終わりへ向けて、光は濃く・点滅は速くなり、オーラを出す間隔も詰まる。
/// 色とオーラの形は「返し方」、光る場所・構え・音は「どの攻撃か」を表す（攻撃ごとの設定は BossAttack.json の attacks[].cue）
/// </summary>
class BossTelegraph {
public:
	/// <summary>調整値を JSON から読む</summary>
	BossTelegraph();

	/// <summary>光とオーラを 1 フレーム進める。手足を置き直した後（BossRig::Update の後）に呼ぶ</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="cue">今の攻撃の予兆の合図（予兆の最中でなければ active = false）</param>
	/// <param name="rig">光らせる手足</param>
	void Update(float dt, const BossTelegraphCue& cue, BossRig& rig);
	/// <summary>オーラを止めて始めの状態へ戻す（ボス戦を抜ける・やり直す）</summary>
	void Reset();

	/// <summary>調整値と試し再生を ImGui に出す（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>返し方ごとの見た目</summary>
	struct Style {
		ArcanaEngine::Vector3 glowColor{ 1.0f, 1.0f, 1.0f }; // 部位に足す光の色
		float glowStrength = 0.8f;                           // 光の強さ（色に掛ける）
		std::string effect;                                  // オーラのエフェクト名（空なら出さない）

		/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
		/// <param name="v">JsonTuning::Reader か Writer</param>
		template <class Visitor>
		void Visit(Visitor& v) {
			v("glowColor", glowColor);
			v("glowStrength", glowStrength);
			v("effect", effect);
		}
	};
	/// <summary>光らせる所 1 つ（部位と、オーラを出す点）</summary>
	struct Target {
		BossPart part = BossPart::kCore;
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };
	};
	/// <summary>出しているオーラ 1 つ（部位に付いて行かせる）</summary>
	struct Aura {
		ArcanaEngine::EffectHandle handle = ArcanaEngine::kInvalidEffectHandle;
		size_t targetIndex = 0;
	};

	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>調整値を BossTelegraph.json から読む（無いキーは今の値のまま）</summary>
	void LoadTuning();
	/// <summary>調整値を BossTelegraph.json へ書く</summary>
	void SaveTuning() const;

	/// <summary>光らせる所を targets_ に集める。使う腕が 1 本も無ければ胴にする</summary>
	/// <param name="cue">予兆の合図</param>
	/// <param name="rig">手足</param>
	void CollectTargets(const BossTelegraphCue& cue, const BossRig& rig);
	/// <summary>出しているオーラを部位に付いて行かせ、消えた物を外す</summary>
	void FollowAuras();
	/// <summary>時間が来たらオーラを 1 つ出す（光らせる所が 2 つなら交互に）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="progress">溜めの進み具合（0〜1）</param>
	/// <param name="effect">エフェクト名</param>
	void EmitAura(float dt, float progress, const std::string& effect);
	/// <summary>出しているオーラを全部止める</summary>
	void StopAuras();

	std::vector<Target> targets_; // このフレームに光らせる所
	std::vector<Aura> auras_;     // 出しているオーラ
	bool wasActive_ = false;      // 前のフレームに予兆を出していたか
	float auraTimer_ = 0.0f;      // 次のオーラを出すまで [秒]
	size_t nextTarget_ = 0;       // 次にオーラを出す所

	// ----- 調整値（BossTelegraph.json）-----
	Style styles_[static_cast<size_t>(BossResponse::kCount)] = {
		{ { 1.0f, 1.0f, 1.0f }, 0.8f, "BossTelegraph_Flame" },   // 相殺できる
		{ { 1.0f, 0.06f, 0.04f }, 1.0f, "BossTelegraph_Smoke" }, // 避ける
		{ { 0.1f, 1.0f, 0.3f }, 0.8f, "BossTelegraph_Orb" },     // 打ち返せる
	};
	float blinkStartHz_ = 5.0f;        // 溜めの始めの点滅の速さ [回/秒]
	float blinkEndHz_ = 14.0f;         // 溜めの終わりの点滅の速さ [回/秒]
	float glowStart_ = 0.35f;          // 溜めの始めの光の濃さ（0〜1）
	float glowEnd_ = 1.0f;             // 溜めの終わりの光の濃さ（0〜1）
	float auraIntervalStart_ = 0.16f;  // 溜めの始めにオーラを出す間隔 [秒]（光らせる所 1 つあたり）
	float auraIntervalEnd_ = 0.06f;    // 溜めの終わりにオーラを出す間隔 [秒]（同上）
	ArcanaEngine::Vector3 coreOffset_{ 0.0f, 0.3f, 1.4f };   // 胴のオーラを出す所（胴の中心から右・上・前）[m]
	ArcanaEngine::Vector3 chestOffset_{ 0.0f, -0.4f, 1.9f }; // 胸の前のオーラを出す所（同上）[m]

#ifdef _DEBUG
	// 試し再生（ImGui。まだ使う攻撃が無い緑も確かめられる）
	BossResponse previewResponse_ = BossResponse::kReflect;
	BossTelegraphGlow previewGlow_ = BossTelegraphGlow::kChest;
	float previewSeconds_ = 1.0f;  // 試し再生の予兆の長さ [秒]
	float previewElapsed_ = -1.0f; // 試し再生の経過 [秒]（負なら再生していない）
#endif
};
