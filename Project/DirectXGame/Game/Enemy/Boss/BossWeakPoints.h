#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Vector3.h"
#include "Enemy/Boss/BossRig.h"
#include "Enemy/Boss/IBossState.h"

namespace ArcanaEngine {
class IImGuiEditable;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// 硬直の間だけ出る隙の弱点（30_BossInteraction.md §2.1・§2.2）。BossRig が持ち、毎フレーム BossRig::Update から呼ばれる。
///   - 今の行動が出した弱点（BossExposedDef）に合わせて、光る球（タグ Boss の別の実体）を出し入れする。
///     背中・胴の正面は胴の向きの基底で、腕は残っている拳の位置に置く。出た瞬間にエフェクトと音、出ている間は光を脈打たせる
///   - 自機の弾・近接は「1 発が同じ持ち主に当たるのは 1 回」なので、本体と球に同時に触れると先に登録された本体だけに入る。
///     そこで球の onCollision で「自機の攻撃が触れた」を覚えておき、同じフレームに本体・腕へ入ったダメージを
///     弱点への当たりに読み替えて、倍率の差分を本体へ足す（球そのものが先に受けた時は、受けた分に倍率を掛けて本体へ）
/// </summary>
class BossWeakPoints {
public:
	/// <summary>球の実体の出し入れを頼む相手を受け取る</summary>
	/// <param name="host">実体の出し入れを取り次ぐホスト（BossStagePart）</param>
	void Initialize(IBossRigHost* host) { host_ = host; }

	/// <summary>このフレームに出す弱点を受け取る（今の行動の硬直の間だけ kNone 以外）</summary>
	/// <param name="exposed">弱点の場所と倍率</param>
	void SetExposed(const BossExposedDef& exposed) { requested_ = exposed; }

	/// <summary>
	/// このフレームの自機の位置を受け取る。背中は後ろから・胴の正面は前からの当たりだけを弱点に数えるのに使う
	/// （貫通の弾で正面から背中を撃ち抜けないように。30 番 §4.1 の調整）
	/// </summary>
	/// <param name="pos">自機の位置（ワールド）。nullptr なら向きを見ない</param>
	void SetPlayerPosition(const ArcanaEngine::Vector3* pos);

	/// <summary>
	/// 球を出し入れして置き直し、光らせ、弱点への当たりを読み替える。BossRig::Update の部位のダメージを回した後に呼ぶ
	/// </summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="rig">置き場所（胴の向き・拳の位置）を読む手足</param>
	/// <param name="body">倍率の差分を入れる本体（無ければ球を消す）</param>
	/// <param name="hits">このフレームの部位の当たり（弱点に読み替えた物は weak を true にし、部位とダメージを書き換える。球が受けた当たりは足す）</param>
	void Update(float dt, const BossRig& rig, ArcanaEngine::IImGuiEditable* body, std::vector<BossPartHit>& hits);

	/// <summary>球を全部消す（ボス戦を抜ける・やり直す・倒れた）。演出はしない</summary>
	void Clear();

	/// <summary>弱点に当てた時に溜まる必殺技ゲージの量（30 番 §3.1.4）</summary>
	/// <param name="kind">当てた攻撃の種類</param>
	/// <returns>溜まる量（近接・射撃以外は 0）</returns>
	float GetGaugeGain(BossHitKind kind) const;

	/// <summary>調整値を JSON の欄から読む（BossRig.json の "weakPoints"。無いキーは今の値のまま）</summary>
	/// <param name="section">読む欄</param>
	void LoadTuning(const ArcanaEngine::JsonValue& section);
	/// <summary>調整値を JSON の欄へ書く</summary>
	/// <param name="section">書く欄（オブジェクトにして書き込む）</param>
	void SaveTuning(ArcanaEngine::JsonValue& section) const;
	/// <summary>調整値と今の弱点を ImGui に出す（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>球 1 つ（腕の弱点は左右で 2 つまで）</summary>
	struct Sphere {
		ArcanaEngine::IImGuiEditable* entity = nullptr; // 光る球（タグ Boss・持ち主は本体）
		int lastHp = 0;                                 // 前回の体力（球が先に受けたダメージを見る）
		uint8_t touch = 0;                              // このフレームに触れた自機の攻撃（BossHitTouch のビット）
		BossPart part = BossPart::kCore;                // 当たった時に知らせる部位
		BossRig::Side side = BossRig::Side::kLeft;      // 腕の弱点の時の左右
		bool active = false;                            // 今出しているか
	};

	/// <summary>弱点の場所ごとの置き場所と大きさ</summary>
	struct Placement {
		ArcanaEngine::Vector3 offset{}; // 胴の中心からの位置（胴の右・上・前）[m]。腕の弱点は拳からのずれ
		float radius = 1.0f;            // 球の半径 [m]（見た目と当たり）
	};

	/// <summary>今の弱点に合わせて球を出し入れする（場所が変わった・腕が壊れた時も）</summary>
	/// <param name="rig">腕が残っているかを読む手足</param>
	/// <param name="body">本体（無ければ全部消す）</param>
	void SyncSpheres(const BossRig& rig, ArcanaEngine::IImGuiEditable* body);
	/// <summary>球を 1 つ出し、出た瞬間のエフェクトと音を出す</summary>
	/// <param name="s">出す球</param>
	/// <param name="body">持ち主にする本体</param>
	/// <param name="pos">出す位置（ワールド）</param>
	void SpawnSphere(Sphere& s, ArcanaEngine::IImGuiEditable* body, const ArcanaEngine::Vector3& pos);
	/// <summary>球を 1 つ消す</summary>
	/// <param name="s">消す球</param>
	void DestroySphere(Sphere& s);
	/// <summary>球の置き場所（ワールド）を求める</summary>
	/// <param name="s">球</param>
	/// <param name="rig">胴の向き・拳の位置を読む手足</param>
	/// <returns>球の中心（ワールド）</returns>
	ArcanaEngine::Vector3 ComputeSpherePos(const Sphere& s, const BossRig& rig) const;
	/// <summary>今の弱点の場所の置き場所</summary>
	/// <returns>置き場所（弱点が無い時は胴の正面）</returns>
	const Placement& CurrentPlacement() const;
	/// <summary>球を置き直し、大きさと光の脈打ちを当てる</summary>
	/// <param name="s">球</param>
	/// <param name="pos">中心（ワールド）</param>
	void ApplySpherePose(Sphere& s, const ArcanaEngine::Vector3& pos);
	/// <summary>球に触れた・当たったのを読み、弱点への当たりとして倍率を入れて知らせる</summary>
	/// <param name="s">球</param>
	/// <param name="body">倍率の差分を入れる本体</param>
	/// <param name="hits">このフレームの部位の当たり</param>
	/// <param name="onSide">自機が弱点を突ける側にいるか（false なら弱点に数えない）</param>
	void ResolveHits(Sphere& s, ArcanaEngine::IImGuiEditable* body, std::vector<BossPartHit>& hits, bool onSide);
	/// <summary>自機が今の弱点を突ける側にいるか（背中は胴の後ろ、胴の正面は前。腕はどこからでも）</summary>
	/// <param name="rig">胴の位置と向きを読む手足</param>
	/// <returns>突ける側にいる・自機の位置が分からない時は true</returns>
	bool IsPlayerOnExposedSide(const BossRig& rig) const;
	/// <summary>弱点に当たった時の反応（火花・音・球の光を強める）</summary>
	/// <param name="s">当たった球</param>
	void PlayHitReaction(Sphere& s);

	// 球の数の上限（腕の弱点の左右）
	static constexpr int kMaxSpheres = 2;

	IBossRigHost* host_ = nullptr;
	Sphere spheres_[kMaxSpheres];
	BossExposedDef requested_{}; // このフレームに出してほしい弱点
	BossExposedDef current_{};   // 今出している弱点
	float time_ = 0.0f;          // 光の脈打ちの時間 [秒]
	float hitFlash_ = 0.0f;      // 当たった直後の光の強まり（1 → 0）
	ArcanaEngine::Vector3 playerPos_{}; // このフレームの自機の位置
	bool hasPlayerPos_ = false;         // playerPos_ が使えるか

	// ----- 調整値（BossRig.json の "weakPoints"）-----
	Placement back_{ { 0.0f, -1.9f, -1.1f }, 1.1f }; // 背中（胴の中心は地面から 3.4m なので、近接が届く高さまで下げる）
	Placement core_{ { 0.0f, -1.9f, 1.1f }, 1.0f };  // 胴の正面（同上）
	Placement arm_{ { 0.0f, 0.0f, 0.0f }, 1.0f };    // 刺さった腕（拳から）
	std::string prefab_ = "boss_weakpoint";          // 球のプレハブ
	std::string appearEffect_ = "notice";            // 出た瞬間のエフェクト（仮）
	std::string appearSound_ = "se_just_dodge";      // 出た瞬間の音（仮）
	std::string hitEffect_ = "MeleeHit_Heavy";       // 弱点に当たった時のエフェクト（仮）
	std::string hitSound_ = "se_just_dodge";         // 弱点に当たった時の音（仮）
	ArcanaEngine::Vector3 glowColor_{ 1.0f, 0.55f, 0.15f }; // 光の色
	float glowAlphaMin_ = 0.35f;    // 脈打ちの一番暗い時の濃さ
	float glowAlphaMax_ = 0.8f;     // 脈打ちの一番明るい時の濃さ
	float glowPulseHz_ = 2.5f;      // 脈打ちの速さ [回/秒]
	float hitFlashSeconds_ = 0.25f; // 当たった直後に光を強める長さ [秒]
	float hitFlashScale_ = 1.3f;    // 当たった直後に球を大きく見せる倍率
	float gaugeGainMelee_ = 3.0f;   // 弱点に近接 1 回で溜まる必殺技ゲージ
	float gaugeGainShot_ = 1.0f;    // 弱点に射撃 1 回で溜まる必殺技ゲージ
	float sideThreshold_ = 0.0f;    // 突ける側とみなす、胴の前向きと「胴→自機」の内積（の符号を合わせた値）の下限（0 で真横まで、上げるほど真後ろ・真正面だけ）
};
