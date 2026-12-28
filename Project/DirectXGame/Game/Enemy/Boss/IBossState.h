#pragma once
#include <algorithm>
#include "MathUtility.h"
#include <cmath>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "RandomGenerator.h"
#include "Vector3.h"
#include "Vector4.h"
#include "IImGuiEditable.h"

class GameScene;
class BossRig;
class IBossState;

/// <summary>硬直の間だけ出る隙の弱点の場所（30_BossInteraction.md §2.1）</summary>
enum class BossExposedPart {
	kNone = 0, // 弱点を出さない
	kBack,     // 背中（胴の後ろの表面。胴の向きで置く）
	kArm,      // 地面に刺さった腕（残っている拳の位置）
	kCore,     // 胴の正面（胴の向きで置く）
};

/// <summary>JSON の弱点の名前（BossExposedPart の並び順）</summary>
inline constexpr const char* kBossExposedPartNames[] = { "None", "Back", "Arm", "Core" };

/// <summary>攻撃の硬直の間に出す弱点（BossAttack.json の actions.*.exposed）</summary>
struct BossExposedDef {
	BossExposedPart part = BossExposedPart::kNone; // 弱点の場所
	float damageScale = 1.0f;                      // 弱点に近接を当てた時のダメージの倍率
	float shotDamageScale = 1.0f;                  // 弱点に射撃を当てた時のダメージの倍率（貫通で遠くから取れるので近接より小さくする）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v.Enum("part", part, kBossExposedPartNames);
		v("damageScale", damageScale);
		v("shotDamageScale", shotDamageScale);
	}

	/// <summary>当てた攻撃の種類に合う倍率</summary>
	/// <param name="shot">射撃か</param>
	/// <returns>ダメージの倍率</returns>
	float ScaleFor(bool shot) const { return shot ? shotDamageScale : damageScale; }
};

/// <summary>Visit の中で、exposed の欄（オブジェクト）を読み書きする</summary>
/// <param name="v">JsonTuning::Reader か Writer</param>
/// <param name="exposed">読み書きする弱点</param>
template <class Visitor>
inline void VisitBossExposed(Visitor& v, BossExposedDef& exposed) {
	v.Section("exposed", [&exposed](auto sub) { exposed.Visit(sub); });
}

/// <summary>近接（BossAttackMelee）。予兆の長さは attacks[] の telegraphの調整値（BossAttack.json の actions）</summary>
struct BossMeleeParams {
	float activeDuration = 0.25f; // 判定が出ている時間 [秒]（腕で薙ぐ時は薙ぐ時間以上に延ばす）
	float recoverTime = 0.5f;     // 硬直 [秒]
	ArcanaEngine::Vector3 hitLocalOffset = { 0.0f, 0.0f, 4.0f }; // 判定のアンカーからの前方オフセット（間合い）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("activeDuration", activeDuration);
		v("recoverTime", recoverTime);
		v("hitLocalOffset", hitLocalOffset);
	}
};

/// <summary>叩きつけ（BossAttackSlam）。沈み込みの長さは attacks[] の telegraphの調整値（BossAttack.json の actions）</summary>
struct BossSlamParams {
	float crouchDepth = 0.6f;       // 沈み込む深さ [m]
	float jumpDuration = 0.9f;      // 滞空時間 [秒]
	float jumpHeight = 10.0f;       // 跳ぶ高さ [m]
	float landShortDistance = 5.0f; // プレイヤーの手前に降りる距離 [m]
	float shockwaveHeight = 1.0f;   // プレイヤー足元からの衝撃波の高さ [m]
	float shockwaveSpeed = 25.0f;   // 衝撃波の速さ [m/秒]（通常弾より遅く、見て避けられる速さ）
	float recoverTime = 1.8f;       // 硬直 [秒]
	BossExposedDef exposed{ BossExposedPart::kArm, 2.0f, 1.3f }; // 硬直の間に出す弱点（地面に刺さった腕）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("crouchDepth", crouchDepth);
		v("jumpDuration", jumpDuration);
		v("jumpHeight", jumpHeight);
		v("landShortDistance", landShortDistance);
		v("shockwaveHeight", shockwaveHeight);
		v("shockwaveSpeed", shockwaveSpeed);
		v("recoverTime", recoverTime);
		VisitBossExposed(v, exposed);
	}
};

/// <summary>全方位リング（BossAttackRadialBurst）の調整値（BossAttack.json の actions）</summary>
struct BossRadialParams {
	int ringCount = 2;         // リングの数
	float ringInterval = 0.4f; // リングの間隔 [秒]
	float recoverTime = 1.0f;  // 硬直 [秒]

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("ringCount", ringCount);
		v("ringInterval", ringInterval);
		v("recoverTime", recoverTime);
	}
};

/// <summary>突進（BossAttackCharge）の調整値（BossAttack.json の actions）</summary>
struct BossChargeParams {
	float dashDuration = 0.6f;                      // 突進の時間 [秒]
	float crouchDepth = 0.8f;                       // 溜めの間に沈み込む深さ [m]（走り出しで戻す）
	float overshoot = 3.0f;                         // プレイヤー位置からさらに進む距離 [m]
	float recoverTime = 2.0f;                       // 硬直 [秒]
	ArcanaEngine::Vector3 hitLocalOffset = { 0.0f, -1.6f, 1.5f }; // 判定の位置（胴の中心は脚の分だけ高い＝地面から 3.4m なので、自機の胸の高さまで下げる）
	BossExposedDef exposed{ BossExposedPart::kBack, 2.5f, 1.3f }; // 硬直の間に出す弱点（背中）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("dashDuration", dashDuration);
		v("crouchDepth", crouchDepth);
		v("overshoot", overshoot);
		v("recoverTime", recoverTime);
		v("hitLocalOffset", hitLocalOffset);
		VisitBossExposed(v, exposed);
	}
};

/// <summary>扇状弾（BossAttackSpread）の調整値（BossAttack.json の actions）</summary>
struct BossSpreadParams {
	float spreadAngle = 1.047f;   // 扇の全幅 [rad]（60°）
	int volleyCount = 3;          // 斉射の数
	float volleyInterval = 0.35f; // 斉射の間隔 [秒]
	float recoverTime = 0.8f;     // 硬直 [秒]

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("spreadAngle", spreadAngle);
		v("volleyCount", volleyCount);
		v("volleyInterval", volleyInterval);
		v("recoverTime", recoverTime);
	}
};

/// <summary>遠距離（BossAttackRanged）の調整値（BossAttack.json の actions）</summary>
struct BossRangedParams {
	float recoverTime = 1.0f; // 硬直 [秒]

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("recoverTime", recoverTime);
	}
};

/// <summary>必殺技 GravityOrb（BossAttackGravityOrb）の後の硬直の調整値（BossAttack.json の actions）。無敵の見せ方は §4 S15</summary>
struct BossGravityOrbParams {
	float recoverTime = 3.0f; // 技が終わった後の硬直 [秒]
	BossExposedDef exposed{ BossExposedPart::kCore, 2.0f, 1.3f }; // 硬直の間に出す弱点（胴の正面）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("recoverTime", recoverTime);
		VisitBossExposed(v, exposed);
	}
};

/// <summary>接近（BossMoveApproach）の調整値（BossAttack.json の actions）</summary>
struct BossApproachParams {
	float duration = 1.2f;     // 接近する最長の時間 [秒]
	float speed = 6.0f;        // 移動の速さ [m/秒]
	float stopDistance = 8.0f; // この XZ 距離 [m] まで縮まったら止める

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("duration", duration);
		v("speed", speed);
		v("stopDistance", stopDistance);
	}
};

/// <summary>飛び越え（BossMoveJumpOver）の調整値（BossAttack.json の actions）</summary>
struct BossJumpOverParams {
	float duration = 0.8f;     // 滞空時間 [秒]
	float jumpHeight = 6.0f;   // 放物線の頂点の高さ [m]
	float landDistance = 6.0f; // 自機を越えた先の着地までの距離 [m]

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("duration", duration);
		v("jumpHeight", jumpHeight);
		v("landDistance", landDistance);
	}
};

/// <summary>発狂の咆哮（BossRageRoar）の調整値（BossAttack.json の actions）</summary>
struct BossRoarParams {
	float duration = 1.5f;          // 咆哮の長さ [秒]
	float shakeIntensity = 0.35f;   // 画面の揺れの強さ
	float shakeDurationRate = 0.7f; // 揺れの長さ（咆哮の長さに対する割合）
	float blinkHz = 8.0f;           // 白の点滅の速さ [回/秒]
	float blinkFadeRate = 0.5f;     // 終わりまでに点滅を弱める割合

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("duration", duration);
		v("shakeIntensity", shakeIntensity);
		v("shakeDurationRate", shakeDurationRate);
		v("blinkHz", blinkHz);
		v("blinkFadeRate", blinkFadeRate);
	}
};

/// <summary>ひるみ（BossStagger）。ひるむ時間は部位ごと（BossRig）の調整値（BossAttack.json の actions）</summary>
struct BossStaggerParams {
	float shakeIntensity = 0.25f; // 画面の揺れの強さ
	float shakeDuration = 0.4f;   // 画面の揺れの長さ [秒]
	float sinkDepth = 0.8f;       // 沈み込む深さ [m]
	float swaySpeed = 14.0f;      // よろめきの速さ [rad/秒]
	float swayAmplitude = 0.02f;  // よろめきの振れ幅 [rad]
	float blinkHz = 6.0f;         // 白の点滅の速さ [回/秒]
	float blinkStrength = 0.8f;   // 白の点滅の濃さ

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("shakeIntensity", shakeIntensity);
		v("shakeDuration", shakeDuration);
		v("sinkDepth", sinkDepth);
		v("swaySpeed", swaySpeed);
		v("swayAmplitude", swayAmplitude);
		v("blinkHz", blinkHz);
		v("blinkStrength", blinkStrength);
	}
};

/// <summary>ダウン（BossDown）の調整値（BossAttack.json の actions）。30_BossInteraction.md §3.1.7</summary>
struct BossDownParams {
	float duration = 6.0f;        // ダウンの長さ [秒]（起き上がる動きも含む）
	float sinkDepth = 0.6f;       // 沈み込む深さ [m]
	float sinkSeconds = 0.3f;     // 沈み切るまで [秒]
	float riseSeconds = 0.6f;     // 起き上がる動きの長さ [秒]
	float armRaise = 0.35f;       // 垂らした腕を前へ上げる角度 [rad]
	float armSwing = -0.3f;       // 垂らした腕の振り [rad]
	float shakeIntensity = 0.35f; // 画面の揺れの強さ
	float shakeDuration = 0.5f;   // 画面の揺れの長さ [秒]
	BossExposedDef exposed{ BossExposedPart::kCore, 2.0f, 1.3f }; // ダウンの間ずっと出す弱点（胴の正面）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v("duration", duration);
		v("sinkDepth", sinkDepth);
		v("sinkSeconds", sinkSeconds);
		v("riseSeconds", riseSeconds);
		v("armRaise", armRaise);
		v("armSwing", armSwing);
		v("shakeIntensity", shakeIntensity);
		v("shakeDuration", shakeDuration);
		VisitBossExposed(v, exposed);
	}
};

/// <summary>
/// 相殺の合図（30_BossInteraction.md §3.1.6）。相殺できる攻撃が、予兆から判定が消えるまでの間、毎フレーム書く。
/// 受付の始まりを決めるのは BossCounter（攻撃は、いつから危ないかだけを伝える）
/// </summary>
struct BossCounterCue {
	bool active = false;                           // 相殺できる攻撃の最中か（成立した後は false）
	float secondsToThreat = 0.0f;                  // 予兆が終わるまでの時間 [秒]（終わった後は 0 以下。受付の始まりを決める）
	float secondsToHit = 0.0f;                     // 攻撃の判定が出るまでの時間 [秒]（出た後は 0 以下。輪が重なる時）
	ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f }; // アシストの輪を出す所（ワールド）
};

/// <summary>予兆が伝える返し方（30_BossInteraction.md §2.9 (a)）。色とオーラの形は BossTelegraph が返し方ごとに持つ</summary>
enum class BossResponse {
	kCounter = 0, // 相殺できる（白・上へ噴く鋭い炎）
	kDodge,       // 避ける（赤・外へ広がる煙）
	kReflect,     // 打ち返せる（緑・外から集まる球）
	kCount,
};

/// <summary>JSON の返し方の名前（BossResponse の並び順）</summary>
inline constexpr const char* kBossResponseNames[] = { "Counter", "Dodge", "Reflect" };
static_assert(std::size(kBossResponseNames) == static_cast<std::size_t>(BossResponse::kCount), "kBossResponseNames が BossResponse と合っていない");

/// <summary>予兆で光らせる場所</summary>
enum class BossTelegraphGlow {
	kArm = 0, // 攻撃に使う腕
	kFists,   // 両方の拳
	kFeet,    // 足元
	kCore,    // 胴
	kChest,   // 胸の前（光るのは胴、オーラは抱えた腕の間）
	kCount,
};

/// <summary>JSON の光らせる場所の名前（BossTelegraphGlow の並び順）</summary>
inline constexpr const char* kBossTelegraphGlowNames[] = { "Arm", "Fists", "Feet", "Core", "Chest" };
static_assert(std::size(kBossTelegraphGlowNames) == static_cast<std::size_t>(BossTelegraphGlow::kCount), "kBossTelegraphGlowNames が BossTelegraphGlow と合っていない");

/// <summary>攻撃ごとの予兆の設定（BossAttack.json の attacks[].cue）</summary>
struct BossTelegraphDef {
	BossResponse response = BossResponse::kDodge;      // 返し方（色とオーラの形）
	BossTelegraphGlow glow = BossTelegraphGlow::kCore; // 光らせる場所
	std::string sound = "se_boss_telegraph";           // 予兆の始めに鳴らす音の名前（空なら鳴らさない）

	/// <summary>キーと変数の一覧（JsonTuning::Load に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(Visitor& v) {
		v.Enum("response", response, kBossResponseNames);
		v.Enum("glow", glow, kBossTelegraphGlowNames);
		v("sound", sound);
	}
};

/// <summary>予兆の合図。攻撃が予兆の間だけ毎フレーム書き、BossTelegraph が光とオーラにする</summary>
struct BossTelegraphCue {
	bool active = false;    // 予兆の最中か
	float elapsed = 0.0f;   // 予兆の経過時間 [秒]
	float duration = 0.0f;  // 予兆の全体の長さ [秒]
	bool useRightArm = true; // 使う腕（光らせる場所が kArm の時だけ見る）
	BossTelegraphDef def{}; // 今の攻撃の予兆の設定
};

/// <summary>ボスの攻撃 1 種類ぶんのデータ（BossAttack.json の attacks[] の 1 要素）</summary>
struct BossAttackDef {
	std::string name;           // 攻撃の名前（BossIdleState の生成表のキー）
	float nearWeight = 0.0f;    // 近接レンジ内の抽選の重み
	float farWeight  = 0.0f;    // 近接レンジ外の抽選の重み
	float telegraph  = 1.0f;    // 予兆の長さ [秒]（発狂中は rageTelegraphScale を掛ける）
	int   bullets[2] = { 0, 0 }; // 弾数（通常 / 発狂）。弾を撃たない攻撃は使わない
	BossTelegraphDef cue;       // 予兆の見せ方（返し方・光らせる場所・音）
	std::string armLostTo;      // 腕が両方壊れた時に、この攻撃の重みを渡す先の攻撃の名前（空なら渡さない）
};

/// <summary>ボスの行動の選び方の調整値（BossAttack.json）。BossStateMachine が作る時に読む</summary>
struct BossTuning {
	float attackCooldownBase = 1.5f; // 攻撃を選ぶたびにクールタイムをこの値へ
	float attackChance       = 0.5f; // クールタイム明けに攻撃を選ぶ確率（残りは移動系）
	float rageHpRatio        = 0.5f; // 発狂（HP 比率がこれ以下）：攻撃間隔を詰め、頻度・弾数を上げ、予兆を短くする
	float rageAttackCooldown = 0.9f;
	float rageAttackChance   = 0.7f;
	float rageTelegraphScale = 0.8f;
	float meleeRange         = 9.0f; // このXZ距離以内なら近接攻撃を選択肢に入れる
	float jumpCooldownBase   = 4.0f; // ジャンプの連発防止（飛び道具ほど頻発させない）
	float jumpChance         = 0.3f; // 攻撃しないとき、移動系の中でジャンプを選ぶ確率（残りは接近）
	float afterRoarAttackCooldown = 0.3f; // 咆哮の直後はすぐ攻撃に移れるよう、クールタイムを短くする [秒]
	float afterStaggerAttackCooldown = 0.6f; // ひるみの後、すぐには攻撃させない最低のクールタイム [秒]
	// 必殺技 GravityOrb を使う HP の比率（上から順に、切るたびに 1 回。ランダムな攻撃とは別枠）
	std::vector<float> gravityOrbHpRatios = { 0.7f, 0.35f };
	// ランダムに選ぶ攻撃の表（上から順。抽選から漏れた時は最後の攻撃）
	std::vector<BossAttackDef> attacks;
	// 行動ごとの調整値（actions 欄。キーは攻撃の名前と Approach / JumpOver / Roar / Stagger / Down）
	BossMeleeParams    melee;
	BossSlamParams     slam;
	BossRadialParams   radial;
	BossChargeParams   charge;
	BossSpreadParams   spread;
	BossRangedParams   ranged;
	BossGravityOrbParams gravityOrb;
	BossApproachParams approach;
	BossJumpOverParams jumpOver;
	BossRoarParams     roar;
	BossStaggerParams  stagger;
	BossDownParams     down;
};

/// <summary>
/// Debug の行動の指示（BossStagePart の ImGui が毎フレーム書く。31_RailAction.md §2.4）。
/// enabled の間は、チェックした攻撃だけを選び、移動は allowMove の時だけする。発狂の咆哮・GravityOrb の自動発動はしない
/// </summary>
struct BossDebugControl {
	bool enabled = false;                    // true の間は下の指示に従う
	bool allowMove = false;                  // 移動（接近・ジャンプ）をするか
	std::vector<std::string> allowedAttacks; // 出してよい攻撃の名前（BossAttack.json の attacks[].name。空なら攻撃しない）
	bool fireNow = false;                    // 次の待機で、出してよい攻撃からすぐ 1 回出す（クールタイムを待たない）
};

/// <summary>
/// 状態をまたいで使う、行動を選ぶための共有データ（黒板）。BossStateMachine が持ち、状態クラスが読み書きする。
/// クールタイムは BossStateMachine が毎フレーム減らす。調整値は BossIdleState の選び方で使う。
/// </summary>
struct BossBrain {
	float attackCooldown = 0.0f;     // 攻撃終了後、次に攻撃を選べるまでの残り秒
	float jumpCooldown   = 0.0f;     // ジャンプ飛び越え後、次に選べるまでの残り秒
	bool  rageEntered    = false;    // 発狂の咆哮を出したか（1 回だけ）
	bool  standDown      = false;    // true の間は次の行動を選ばない（自機の死亡演出の間。19 番 G3）
	int   gravityOrbUses = 0;        // 必殺技 GravityOrb の HP のしきい値をいくつ使ったか
	// 行動の抽選用。種はゲーム用の乱数からもらう（同じシードなら同じ行動の並びになり、リプレイで再現できる）
	std::mt19937 rng{ ArcanaEngine::RandomGenerator::GetInstance()->NextSeed() };

	// 選び方の調整値（BossAttack.json）
	BossTuning tuning;
	// 今の攻撃の予兆の設定（攻撃を選んだ時に書く）
	BossTelegraphDef telegraphDef;
	// Debug の行動の指示（enabled が false なら何もしない）
	BossDebugControl debug;
};

/// <summary>
/// ボス行動（移動/攻撃/反撃）に渡すコンテキスト。雑魚敵の EnemyContext とは独立して定義し、
/// ボス側の変更が雑魚敵コードに波及しないようにする。
/// </summary>
struct BossStateContext {
	BossBrain*      brain  = nullptr; // 状態をまたぐ共有データ（BossStateMachine が持つ）
	ArcanaEngine::IImGuiEditable* boss   = nullptr;
	ArcanaEngine::IImGuiEditable* player = nullptr;
	GameScene*      scene  = nullptr;
	bool billboardToPlayer = true; // out: プレイヤー方向を向くか（ビルボード制御）

	// out: ボス本体に重ねる色（rgb）と重み（a、0 で元の色）。咆哮・ひるみ・GravityOrb の点滅に使う。毎フレーム 0 から始まる
	ArcanaEngine::Vector4 tint{ 0.0f, 0.0f, 0.0f, 0.0f };

	// アリーナ（突進/跳躍の着地点をこの円内へ収める）。radius <= 0 なら制限なし
	ArcanaEngine::Vector3 arenaCenter{ 0.0f, 0.0f, 0.0f };
	float   arenaRadius = 0.0f;

	// 手足（無ければ null）。攻撃は腕の構えを指示し、近接の判定は拳に付ける
	BossRig* rig = nullptr;

	// out: このフレームに出す隙の弱点。硬直の段の攻撃だけが書く。毎フレーム kNone から始まる（30 番 §2.1）
	BossExposedDef exposed{};

	// out: このフレームの相殺の合図。相殺できる攻撃（薙ぎ・叩きつけ・突進）だけが書く。毎フレーム active = false から始まる
	BossCounterCue counter{};

	// out: このフレームの予兆の合図。予兆の段の攻撃だけが書く（WriteBossTelegraph）。毎フレーム active = false から始まる
	BossTelegraphCue telegraph{};
};

/// <summary>予兆の合図を書く。見せ方（返し方・光らせる場所）は、今の攻撃の設定（BossBrain::telegraphDef）を使う</summary>
/// <param name="ctx">書き込み先のコンテキスト</param>
/// <param name="elapsed">予兆の経過時間 [秒]</param>
/// <param name="duration">予兆の全体の長さ [秒]</param>
/// <param name="useRightArm">使う腕（右なら true。腕を 1 本だけ使う攻撃が渡す）</param>
inline void WriteBossTelegraph(BossStateContext& ctx, float elapsed, float duration, bool useRightArm = true) {
	ctx.telegraph.active = true;
	ctx.telegraph.elapsed = elapsed;
	ctx.telegraph.duration = duration;
	ctx.telegraph.useRightArm = useRightArm;
	if (ctx.brain) {
		ctx.telegraph.def = ctx.brain->telegraphDef;
	}
}

/// <summary>
/// 必殺技 GravityOrb の溜めの点滅色を ctx.tint へ書く（体全体。ふつうの攻撃の予兆は WriteBossTelegraph）。溜めの終わりに近づくほど濃く・速く点滅させ、「もうすぐ来る」を伝える
/// </summary>
/// <param name="ctx">書き込み先のコンテキスト（tint を上書きする）</param>
/// <param name="color">点滅させる色（rgb）</param>
/// <param name="timer">溜めの経過時間 [秒]</param>
/// <param name="duration">溜めの全体の長さ [秒]</param>
inline void SetBossTelegraphTint(BossStateContext& ctx, const ArcanaEngine::Vector3& color, float timer, float duration) {
	// これより短い溜めは最初から溜め終わりとみなす [秒]
	constexpr float kMinDuration = 1e-4f;
	// 溜めの始めの点滅の速さ [回/秒]
	constexpr float kBlinkStartHz = 5.0f;
	// 溜めの終わりまでに点滅の速さが増える量 [回/秒]
	constexpr float kBlinkAddHz = 9.0f;
	// 溜めの始めの点滅の濃さ
	constexpr float kAlphaStart = 0.35f;
	// 溜めの終わりまでに点滅の濃さが増える量
	constexpr float kAlphaAdd = 0.65f;
	const float t = (duration > kMinDuration) ? (std::min)(timer / duration, 1.0f) : 1.0f;
	const float freqHz = kBlinkStartHz + kBlinkAddHz * t;
	const float blink = 0.5f + 0.5f * std::cos(ArcanaEngine::kTwoPi * freqHz * timer);
	ctx.tint = { color.x, color.y, color.z, (kAlphaStart + kAlphaAdd * t) * blink };
}

/// <summary>着地点などをアリーナの円（margin だけ内側）に収める。Y は触らない。アリーナ半径が 0 以下なら何もしない</summary>
/// <param name="ctx">アリーナの中心と半径を持つコンテキスト</param>
/// <param name="p">収める位置（円の外なら円周上へ書き換える）</param>
/// <param name="margin">円の縁から内側へ空ける幅 [m]</param>
inline void ClampToBossArena(const BossStateContext& ctx, ArcanaEngine::Vector3& p, float margin = 2.0f) {
	// これより中心に近いときは収めない（向きが決まらない）[m]
	constexpr float kNearZeroDistance = 1e-4f;
	if (ctx.arenaRadius <= 0.0f) {
		return;
	}
	const float r = (std::max)(ctx.arenaRadius - margin, 0.0f);
	const float dx = p.x - ctx.arenaCenter.x;
	const float dz = p.z - ctx.arenaCenter.z;
	const float d = std::sqrt(dx * dx + dz * dz);
	if (d <= r || d < kNearZeroDistance) {
		return;
	}
	p.x = ctx.arenaCenter.x + dx / d * r;
	p.z = ctx.arenaCenter.z + dz / d * r;
}

/// <summary>
/// ボスの状態（ステートパターンの状態クラス）。BossStateMachine が今の状態を 1 つだけ持ち、基底クラスのポインタ経由で呼ぶ。
/// 次の状態は状態クラス自身が決めて Update の戻り値で返す（BossStateMachine は切り替えるだけ）。
/// </summary>
class IBossState {
public:
	virtual ~IBossState() = default;

	/// <summary>
	/// この状態に入った直後に 1 回だけ呼ばれる（BossStateMachine::ChangeState が前の状態の OnExit の後に呼ぶ）。
	/// タイマーの初期化・腕の構えの指示などを行う。既定は何もしない
	/// </summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	virtual void OnEnter(BossStateContext& ctx) { (void)ctx; }

	/// <summary>毎フレーム 1 回呼ばれる、この状態の更新</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>
	/// 次の状態。nullptr 以外を返すと BossStateMachine がこの状態の OnExit → 返した状態の OnEnter の順で切り替える。
	/// nullptr ならこの状態のまま続ける
	/// </returns>
	virtual std::unique_ptr<IBossState> Update(float dt, BossStateContext& ctx) = 0;

	/// <summary>
	/// この状態から出る時に 1 回だけ呼ばれる（次の状態の OnEnter より前）。判定の消去・高さの戻しなどの後始末を行う。
	/// 既定は何もしない
	/// </summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	virtual void OnExit(BossStateContext& ctx) { (void)ctx; }

	/// <summary>
	/// 部位が壊れた時に BossStateMachine が Update より先に呼ぶ。移る先の状態を返す。
	/// 既定は攻撃のクールタイムを最低限まで延ばしてひるみ（BossStagger）を返す＝今の行動は打ち切る
	/// </summary>
	/// <param name="staggerSeconds">ひるむ時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>
	/// 次の状態。nullptr 以外ならその状態へ切り替える（この状態の OnExit が走る）。
	/// nullptr を返すとひるまずにこの状態のまま続ける
	/// </returns>
	virtual std::unique_ptr<IBossState> OnPartBroken(float staggerSeconds, BossStateContext& ctx);

	/// <summary>
	/// スタンが満タンの間、BossStateMachine が Update より先に呼ぶ。移る先の状態を返す。
	/// 既定はダウン（BossDown）を返す＝今の行動は打ち切る
	/// </summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>次の状態。今は受けられない（演出の途中など）なら nullptr（次のフレームにまた呼ばれる）</returns>
	virtual std::unique_ptr<IBossState> OnStunFull(BossStateContext& ctx);

	/// <summary>
	/// 相殺が成立した時に、その場で呼ばれる（自機の近接の当たり判定の中。実体の破棄はここではせず、次の Update で行う）。
	/// 攻撃は自分の判定だけを消し、動きと硬直の長さは変えない。既定は何もしない
	/// </summary>
	virtual void OnCountered() {}

	/// <summary>ダウンの残り時間の割合</summary>
	/// <returns>0〜1。ダウンでない状態は負の値</returns>
	virtual float GetDownRemainRatio() const { return -1.0f; }

	/// <summary>ダウンを早めに終える要求（致命の一撃の後）。ダウンでない状態は何もしない</summary>
	virtual void OnDownEndRequested() {}
};

/// <summary>
/// 1 回きりの行動（攻撃・移動・咆哮・ひるみ）の基底（テンプレートメソッド）。Update は final で、
/// 派生クラスは Tick（中身）・IsFinished（終わったか）・NextState（終わった後の行き先）だけを書く。
/// 次の状態の既定は待機（BossIdleState が次の行動を選ぶ）。行動ごとに変えたい時は NextState を上書きする。
/// </summary>
class BossActionState : public IBossState {
public:
	/// <summary>Tick で行動を 1 フレーム進め、IsFinished が true なら NextState の状態を返す（派生クラスでは上書きできない）</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>行動が終わったら NextState が返した次の状態。行動の途中なら nullptr（この状態のまま）</returns>
	std::unique_ptr<IBossState> Update(float dt, BossStateContext& ctx) final;

protected:
	/// <summary>行動の中身を 1 フレーム進める（移動・弾の発射・判定の更新など）。Update から毎フレーム呼ばれる</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	virtual void Tick(float dt, BossStateContext& ctx) = 0;

	/// <summary>行動が終わったか。Tick の直後に Update から呼ばれる</summary>
	/// <returns>終わったら true（次の状態へ移る）。続けるなら false</returns>
	virtual bool IsFinished() const = 0;

	/// <summary>行動が終わった後に移る状態を作る。IsFinished が true になったフレームに 1 回だけ呼ばれる。既定は待機（BossIdleState）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	/// <returns>次の状態（nullptr を返すとこの状態のまま残るので返さない）</returns>
	virtual std::unique_ptr<IBossState> NextState(BossStateContext& ctx);
};

/// <summary>
/// 弾幕系攻撃の共通照準。ボス→プレイヤーの水平方位(yaw)と、プレイヤーの胸の高さへ届く仰角(pitch)。
/// ボス中心は地面より高いので、水平に撃つと地上のプレイヤーの頭上を抜ける。pitch を全弾に掛けて揃える。
/// </summary>
struct BossAimInfo {
	ArcanaEngine::Vector3 origin{ 0.0f, 0.0f, 0.0f };
	float yaw = 0.0f;
	float pitch = 0.0f;
	float distXZ = 0.0f;
	bool valid = false;
};

/// <summary>ボスから自機の狙う高さへの照準（発射位置・水平方位・仰角・水平距離）を求める</summary>
/// <param name="ctx">ボスと自機を持つコンテキスト</param>
/// <param name="targetHeight">自機の足元から狙う点までの高さ [m]</param>
/// <returns>照準。ボスか自機が無い・位置が取れない時は valid = false のまま</returns>
inline BossAimInfo ComputeBossAim(const BossStateContext& ctx, float targetHeight = 1.0f) {
	BossAimInfo info;
	if (!ctx.boss || !ctx.player) {
		return info;
	}
	const ArcanaEngine::Vector3* bp = ctx.boss->GetEditableTranslate();
	const ArcanaEngine::Vector3* pp = ctx.player->GetEditableTranslate();
	if (!bp || !pp) {
		return info;
	}
	const float dx = pp->x - bp->x;
	const float dz = pp->z - bp->z;
	info.origin = *bp;
	info.distXZ = std::sqrt(dx * dx + dz * dz);
	info.yaw = std::atan2(dx, dz);
	info.pitch = std::atan2((pp->y + targetHeight) - bp->y, (std::max)(info.distXZ, 1.0f));
	info.valid = true;
	return info;
}

/// <summary>yaw と pitch から単位方向ベクトルを作る</summary>
/// <param name="yaw">水平方位 [ラジアン]（+Z 基準・右回り）</param>
/// <param name="pitch">仰角 [ラジアン]（上向き正）</param>
/// <returns>単位方向ベクトル</returns>
inline ArcanaEngine::Vector3 BossDirFromYawPitch(float yaw, float pitch) {
	const float cp = std::cos(pitch);
	return { cp * std::sin(yaw), std::sin(pitch), cp * std::cos(yaw) };
}

/// <summary>
/// ボスの攻撃判定などが使う基準点（アンカー）のワールド位置を求める。現在はボス root 位置＋「ボス→プレイヤー方向」を
/// forward とした基底でのローカルオフセット（右/上/前）。
/// アニメーション導入後は、この関数の中身だけをボーン行列基準（WeaponParams と同じ流儀）に
/// 差し替えれば、呼び出す攻撃クラス（BossAttackXxx）側は一切変更不要になる。
/// </summary>
/// <param name="ctx">ボスと自機を持つコンテキスト（自機が無ければ forward は +Z）</param>
/// <param name="localOffset">右/上/前のローカルオフセット [m]</param>
/// <returns>アンカーのワールド位置</returns>
inline ArcanaEngine::Vector3 ResolveBossHitAnchor(const BossStateContext& ctx, const ArcanaEngine::Vector3& localOffset) {
	// これより短い水平距離では向きを決めない（+Z のまま）[m]
	constexpr float kNearZeroLength = 1e-4f;
	ArcanaEngine::Vector3 origin{ 0.0f, 0.0f, 0.0f };
	if (ctx.boss) {
		if (const ArcanaEngine::Vector3* bp = ctx.boss->GetEditableTranslate()) {
			origin = *bp;
		}
	}

	ArcanaEngine::Vector3 fwd{ 0.0f, 0.0f, 1.0f };
	if (ctx.boss && ctx.player) {
		const ArcanaEngine::Vector3* bp = ctx.boss->GetEditableTranslate();
		const ArcanaEngine::Vector3* pp = ctx.player->GetEditableTranslate();
		if (bp && pp) {
			ArcanaEngine::Vector3 d{ pp->x - bp->x, 0.0f, pp->z - bp->z };
			const float len = std::sqrt(d.x * d.x + d.z * d.z);
			if (len > kNearZeroLength) {
				fwd = { d.x / len, 0.0f, d.z / len };
			}
		}
	}
	constexpr ArcanaEngine::Vector3 kWorldUp{ 0.0f, 1.0f, 0.0f };
	const ArcanaEngine::Vector3 right{ kWorldUp.y * fwd.z - kWorldUp.z * fwd.y, kWorldUp.z * fwd.x - kWorldUp.x * fwd.z, kWorldUp.x * fwd.y - kWorldUp.y * fwd.x };

	return {
		origin.x + right.x * localOffset.x + kWorldUp.x * localOffset.y + fwd.x * localOffset.z,
		origin.y + right.y * localOffset.x + kWorldUp.y * localOffset.y + fwd.y * localOffset.z,
		origin.z + right.z * localOffset.x + kWorldUp.z * localOffset.y + fwd.z * localOffset.z,
	};
}

/// <summary>
/// 予兆（構え）→ 斉射を間隔を空けて N 回 → 硬直、と進む弾幕攻撃の土台。
/// 派生は 1 斉射の撃ち方（FireVolley）と構え（ApplyPose）、回数・間隔・硬直の長さを決める。
/// </summary>
class BossVolleyAttack : public BossActionState {
public:
	/// <summary>予兆から始める（タイマーと撃った斉射の数を 0 に）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void OnEnter(BossStateContext& ctx) override {
		phase_ = Phase::kTelegraph;
		timer_ = 0.0f;
		volleysFired_ = 0;
		ctx.billboardToPlayer = true;
	}

	/// <summary>予兆→斉射を間隔を空けて数回→硬直を 1 フレーム進める</summary>
	/// <param name="dt">World の経過時間 [秒]</param>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	void Tick(float dt, BossStateContext& ctx) override {
		ctx.billboardToPlayer = true;
		timer_ += dt;

		if (phase_ == Phase::kTelegraph) {
			WriteBossTelegraph(ctx, timer_, telegraphTime_);
			ApplyPose(ctx);
			if (timer_ >= telegraphTime_) {
				phase_ = Phase::kFiring;
				timer_ = GetVolleyInterval(); // 1 斉射目を即発射
			}
		} else if (phase_ == Phase::kFiring) {
			ApplyPose(ctx);
			if (timer_ >= GetVolleyInterval()) {
				timer_ = 0.0f;
				FireVolley(ctx);
				if (++volleysFired_ >= GetVolleyCount()) {
					phase_ = Phase::kRecover;
				}
			}
		} else if (phase_ == Phase::kRecover) {
			if (timer_ >= GetRecoverTime()) {
				phase_ = Phase::kDone;
			}
		}
	}

	/// <summary>攻撃が終わったか</summary>
	/// <returns>硬直まで終わったら true</returns>
	bool IsFinished() const override { return phase_ == Phase::kDone; }

protected:
	/// <summary>予兆の長さを決めて作る</summary>
	/// <param name="telegraphTime">予兆の長さ [秒]</param>
	explicit BossVolleyAttack(float telegraphTime) : telegraphTime_(telegraphTime) {}

	/// <summary>予兆から撃ち終わるまでの腕の構えを指示する（毎フレーム呼ばれる）</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	virtual void ApplyPose(BossStateContext& ctx) = 0;
	/// <summary>1 斉射を撃つ</summary>
	/// <param name="ctx">ボス・自機・シーンと共有データ</param>
	virtual void FireVolley(BossStateContext& ctx) = 0;
	/// <summary>斉射の間隔</summary>
	/// <returns>[秒]</returns>
	virtual float GetVolleyInterval() const = 0;
	/// <summary>斉射の回数</summary>
	/// <returns>回数</returns>
	virtual int GetVolleyCount() const = 0;
	/// <summary>撃ち終わってからの硬直</summary>
	/// <returns>[秒]</returns>
	virtual float GetRecoverTime() const = 0;
	/// <summary>これまでに撃った斉射の数（FireVolley の中では今の斉射の番号＝0 から）</summary>
	/// <returns>数</returns>
	int GetVolleysFired() const { return volleysFired_; }

private:
	enum class Phase { kTelegraph, kFiring, kRecover, kDone };

	Phase phase_ = Phase::kTelegraph;
	float timer_ = 0.0f;
	int volleysFired_ = 0;
	float telegraphTime_ = 0.0f;
};
