#pragma once

#include <cstddef>
#include <iterator>
#include <string>
#include <unordered_map>

#include "EntityTag.h"
#include "SphereCollider.h"   // ColliderShape
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "PrimitiveGenerator.h" // RingParams / CylinderParams / HelixParams
#include "BillboardMode.h"
#include "TimeGroup.h"
#include "EnumNameTable.h"
#include "Primitive/PrimitivePrefabParams.h" // PrimitivePrefabParams（エンジン側へ移設）

/// <summary>
/// プリファブの種別
/// </summary>
enum class PrefabKind {
	kObject3D,   // 静的モデル
	kAnimated,   // アニメーション付きモデル
	kPrimitive,  // 自前プリミティブ（Plane/Box/Sphere/Ring/Cylinder/Helix）
};

/// <summary>
/// 敵プレハブの移動方法（どう登場し・どう動くか）。
/// enemyType（WaveEntry）が攻撃ロールを決めるのに対し、こちらは移動を決める。
/// </summary>
enum class MovementType {
	kSplineFollow,  // 登場スプラインに乗って移動（splineId は配置時に選択）
	kScreenHover,   // 画面相対点へ飛来→カメラ相対にロックして停止（プレイヤーから見て静止）→一定時間後に逃走
	kDrift,         // 画面内をゆっくり徘徊
	kStatic,        // その場（カメラ相対固定）に即出現
};

// プリファブの種別の名前（添字 = PrefabKind の値）。JSON の "kind" に書く
inline constexpr const char* kPrefabKindNames[] = { "Object3D", "Animated", "Primitive" };
static_assert(std::size(kPrefabKindNames) == static_cast<std::size_t>(PrefabKind::kPrimitive) + 1, "kPrefabKindNames が PrefabKind と合っていない");

// 移動方法の名前（添字 = MovementType の値）。JSON の "movement.type" と Inspector のコンボで共通に使う
inline constexpr const char* kMovementTypeNames[] = { "SplineFollow", "ScreenHover", "Drift", "Static" };
static_assert(std::size(kMovementTypeNames) == static_cast<std::size_t>(MovementType::kStatic) + 1, "kMovementTypeNames が MovementType と合っていない");

/// <summary>移動方法を JSON 保存用の文字列にする</summary>
/// <param name="m">移動方法</param>
/// <returns>名前（不明なら "SplineFollow"）</returns>
inline const char* MovementTypeToStr(MovementType m) {
	return ArcanaEngine::EnumNameTable::ToName(kMovementTypeNames, m, kMovementTypeNames[static_cast<std::size_t>(MovementType::kSplineFollow)]);
}
/// <summary>JSON の文字列から移動方法を読む</summary>
/// <param name="s">移動方法の文字列</param>
/// <param name="fallback">どれにも当たらない時の値</param>
/// <returns>移動方法。読めなければ fallback</returns>
inline MovementType MovementTypeFromStr(const std::string& s, MovementType fallback = MovementType::kSplineFollow) {
	return ArcanaEngine::EnumNameTable::FromName(kMovementTypeNames, s, fallback);
}

/// <summary>
/// モデルの質感の上書き（27_EnemyModels.md §10）。プレハブの "look"。
/// ステージの環境光（空の IBL）がそのまま乗ると色が空に染まるので、敵ごとに弱めたり金属度を下げたりする
/// </summary>
struct PrefabLook {
	float   environmentCoefficient = 1.0f;          // 環境光（IBL）の強さ。1 で .mat のまま
	bool    overrideMaterial       = false;         // true なら金属度・粗さを下の値に替える
	float   metallic               = 0.0f;          // 金属度 0..1
	float   roughness              = 0.5f;          // 粗さ 0..1
	ArcanaEngine::Vector3 colorScale{ 1.0f, 1.0f, 1.0f };         // 色の倍率（マテリアルの色に掛ける。1 で元の色）
};

/// <summary>
/// プリファブ定義。kind に応じて Object3D / Animated / Primitive を表現する。
/// Object3D / Animated は modelDir + modelFile を、Primitive は primitiveParams を使う。
/// </summary>
struct PrefabDef {
	/// <summary>JSON に bullet / melee などの指定が無い時に使う既定値（下のメンバーの初期値そのまま）</summary>
	/// <returns>初期値だけが入った PrefabDef</returns>
	static const PrefabDef& Defaults() {
		static const PrefabDef kDefaults{};
		return kDefaults;
	}

	std::string name;        // プリファブ名（ファイル名から取得）

	// ----- 種別 -----
	PrefabKind kind = PrefabKind::kObject3D;
	// 旧フィールド：true=Animated、kind 導入後も後方互換のため残す
	bool isAnimated = false;

	// ----- 見た目（Object3D / Animated 用） -----
	std::string modelDir;    // 例: "Resources/Models/Drone"
	std::string modelFile;   // 例: "drone.mesh"
	bool        hasLook = false; // "look" があるか（無ければ .mat のまま）
	PrefabLook  look;            // 質感の上書き

	// ----- Primitive 用 -----
	ArcanaEngine::PrimitivePrefabParams primitiveParams;

	// ----- 分類 -----
	EntityTag tag = EntityTag::kNone;

	// ----- デフォルト Transform（配置時に適用、Translate は配置位置） -----
	ArcanaEngine::Vector3 defaultScale{ 1.0f, 1.0f, 1.0f };
	ArcanaEngine::Vector3 defaultRotate{ 0.0f, 0.0f, 0.0f };

	// ----- コライダー（オプション） -----
	bool          hasCollider = false;
	ArcanaEngine::ColliderShape colliderShape = ArcanaEngine::ColliderShape::kSphere;
	ArcanaEngine::Vector3       colliderOffset{ 0.0f, 0.0f, 0.0f };
	// Sphere
	float         colliderRadius = 1.0f;
	// OBB
	ArcanaEngine::Vector3       colliderHalfExtents{ 0.5f, 0.5f, 0.5f };
	// Capsule
	float         colliderCapsuleRadius = 0.5f;
	float         colliderCapsuleHeight = 1.0f;

	// ----- HP（被ダメージ。プレイヤー/敵/ボス用） -----
	bool          hasHP = false;
	int           maxHP = 100;

	// ----- DamageDealer（与ダメージ。攻撃エンティティ用） -----
	bool          hasDamageDealer = false;
	int           damage = 10;             // 敵側用の固定ダメージ
	float         attackMultiplier = 1.0f; // プレイヤー攻撃プレハブ用の倍率
	bool          guardable = true;        // 敵の攻撃の性質（DamageDealer と同じ意味）
	bool          dodgeable = true;
	bool          justDodgeable = true;

	// ----- AttackPower（プレイヤー用の基礎攻撃力） -----
	bool          hasAttackPower = false;
	int           attackPower = 10;

	// ----- ScoreValue（敵プレハブ用：撃破時の獲得スコア） -----
	// Enemy/Boss タグでのみ使用。0 にすればこの敵は加点なし。
	int           scoreValue = 10;

	// ----- Bullet（弾プレハブ用：速度・寿命・ホーミング・貫通） -----
	bool          hasBullet = false;
	float         bulletSpeed          = 18.0f; // [units/sec]
	float         bulletLifetime       = 4.0f;  // [sec]
	float         bulletHomingStrength = 0.0f;  // [/sec] 軽ホーミング（最近敵）。0=直進
	float         bulletStrongHomingStrength = 0.0f; // [/sec] 強ホーミング（ロック中の敵）
	float         bulletColliderGrowth = 0.02f; // 進行 1m あたりの collider 半径拡大量
	bool          bulletPenetrate      = false; // 貫通フラグ
	float         bulletPenetrateDamageRate = 0.2f; // 貫通中の多段ヒット間隔 [sec]
	std::string   bulletPenetrateEffect;       // 貫通中ダメージ発生時のエフェクト名

	// ----- Melee（近接攻撃プレハブ用：発生/持続/後隙・オフセット・コンボ・本/持続あて） -----
	bool          hasMelee            = false;
	float         meleeStartup        = 0.05f;            // 入力から判定発生までの時間 [sec]
	float         meleeActiveDuration = 0.20f;            // 判定の持続時間 [sec]
	float         meleeRecovery       = 0.15f;            // 判定終了から次の行動までの後隙 [sec]
	ArcanaEngine::Vector3       meleeOffset{ 0.0f, 0.0f, 2.0f };        // aim 基準オフセット 右(X)/上(Y)/前(Z)
	float         meleeComboWindow    = 0.40f;            // 後隙後の次段入力の受付猶予 [sec]
	float         meleeCleanWindow     = 0.08f;           // 本あて扱いの秒数
	float         meleeCleanMultiplier = 1.5f;            // 本あて倍率
	float         meleeLateMultiplier  = 0.7f;            // 持続あて倍率
	// 判定を刃に付ける（"follow": "blade"）：根元から刃先（＋reach）のカプセルを毎フレーム刃に合わせる（24 番 §13）。
	// 付けない時は今まで通り aim 基準の offset の位置に置いて自機に付いていく
	bool          meleeFollowBlade     = false;
	float         meleeBladeRadius     = 0.6f;            // カプセルの太さ（半径）。速い振りですり抜けないよう余裕を持たせる
	float         meleeBladeReachRail  = 3.0f;            // STG で刃先より先へ伸ばす長さ
	float         meleeBladeReachBoss  = 0.5f;            // ボス戦で刃先より先へ伸ばす長さ

	// ----- Movement（敵プレハブ用：登場/移動の方法と速度） -----
	// hasMovement=false の敵は従来通り SplineFollow 扱い（後方互換）。
	bool          hasMovement        = false;
	MovementType  movementType       = MovementType::kSplineFollow;
	float         moveSpeed          = 10.0f;  // SplineFollow の基準速度 / Drift の徘徊速度 [units/sec]
	float         hoverApproachSpeed = 30.0f;  // ScreenHover: 飛来速度 [units/sec]
	float         hoverHoldDuration  = 6.0f;   // ScreenHover: 停止して攻撃を続ける時間（経過で逃走）[sec]
	bool          hoverTeleport      = false;  // ScreenHover: 飛んで来ずに停止点へテレポートして現れる（JSON は movement.teleport）

	// ----- Carrier（運び屋プレハブ用：子敵の寿命・徘徊半径） -----
	bool          hasCarrier             = false;
	float         carrierChildLifetimeSec  = 10.0f;
	float         carrierChildWanderRadius = 8.0f;
	float         carrierChildMoveSpeed    = 5.0f;
	float         carrierChildSpawnDrop    = 2.0f;  // 子を出す所（運び屋の中心から真下）[m]
	float         carrierChildDropDistance = 4.0f;  // 出た子がまず真下へ降りる距離 [m]
	float         carrierChildDropTime     = 0.8f;  // 降りる時間 [秒]

	// ----- Charge（プレイヤープレハブ用：チャージ時間 + 連射間隔） -----
	bool          hasCharge        = false;
	float         chargeStage1Time = 3.0f;  // 1段階目完了までの秒数
	float         chargeStage2Time = 6.0f;  // 2段階目完了までの秒数（合計時間）
	float         chargeFireRate   = 0.12f; // 通常弾の連射間隔 [sec]

	// ----- Precision（プレイヤープレハブ用：精密射撃モード中の弾性能加算） -----
	bool          hasPrecision         = false;
	float         precisionSpeedAdd    = 0.0f; // [units/sec] 全弾の弾速に加算
	float         precisionHomingAdd   = 0.0f; // [/sec] 強ホーミング強度に加算（ロック弾のみ）

	// ----- Weapon（プレイヤープレハブ用：ソケット追従武器のモデル/ボーン/オフセット） -----
	bool          hasWeapon     = false;
	bool          weaponEnabled = true;
	std::string   weaponModelDir;   // 例: "Resources/Models/Player/Bullet"
	std::string   weaponModelFile;  // 例: "playerBullet.mesh"
	std::string   weaponBone;       // 追従ボーン名 例: "mixamorig:RightHand"
	ArcanaEngine::Vector3       weaponOffsetTranslate{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3       weaponOffsetRotate{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3       weaponOffsetScale{ 1.0f, 1.0f, 1.0f };

	// ----- エフェクトスロット -----
	// スロット名 → EffectManager 登録名（charge1 / charge2 / hit / death など）。
	// 空文字列はそのスロットに未割当を表す。Inspector の DnD で編集する。
	std::unordered_map<std::string, std::string> effects;

	// ----- 弾プレハブスロット（プレイヤープレハブ用） -----
	// スロット名（normal / charge1 / charge2）→ 弾プレハブ名。
	std::unordered_map<std::string, std::string> bulletPrefabs;
};
