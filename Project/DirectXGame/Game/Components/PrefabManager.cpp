#include "PrefabManager.h"

#include "Json/JsonValue.h"
#include "Json/JsonVector.h"
#include "Json/JsonParser.h"
#include "Json/JsonTuningIO.h"
#include "EffectDef.h"
#include "IImGuiEditable.h"
#include "Object3DInstance.h"
#include "AnimatedObject3DInstance.h"
#include "Log.h"

#include <filesystem>

using namespace ArcanaEngine;

namespace {
	constexpr const char* kPrefabDir = "Resources/Json/Prefabs";
	// JSON に無いときのコライダー（OBB）の半分の大きさ
	constexpr float kDefaultColliderHalfExtent = 0.5f;
	// JSON に無いときのカプセルの半径
	constexpr double kDefaultCapsuleRadius = 0.5;
	// 撃破スコアの既定値（これと違うときだけ書き出す。PrefabDef::scoreValue の初期値と同じ）
	constexpr int kDefaultScoreValue = 10;
}

PrefabManager* PrefabManager::GetInstance() {
	static PrefabManager sInstance;
	return &sInstance;
}

const char* PrefabManager::GetPrefabDir() {
	return kPrefabDir;
}

bool PrefabManager::Delete(const std::string& name) {
	if (name.empty()) {
		return false;
	}
	std::filesystem::path path = std::filesystem::path(kPrefabDir) / (name + ".json");
	std::error_code ec;
	if (!std::filesystem::exists(path, ec)) {
		Log(std::string("[PrefabManager] Delete: file not found: ") + path.generic_string() + "\n");
		return false;
	}
	if (!std::filesystem::remove(path, ec) || ec) {
		Log(std::string("[PrefabManager] Delete failed: ") + path.generic_string() + " (" + ec.message() + ")\n");
		return false;
	}
	Log(std::string("[PrefabManager] Deleted prefab: ") + path.generic_string() + "\n");
	return true;
}

void PrefabManager::Rescan() {
	prefabs_.clear();
	std::filesystem::path dir(kPrefabDir);
	std::error_code ec;
	if (!std::filesystem::exists(dir, ec)) {
		return; // 未作成なら何もしない（プリファブ無し状態）
	}
	for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
		if (ec) {
			break;
		}
		if (!entry.is_regular_file()) {
			continue;
		}
		if (entry.path().extension() != ".json") {
			continue;
		}

		PrefabDef def;
		if (LoadFile(entry.path().generic_string(), def)) {
			prefabs_.push_back(std::move(def));
		}
	}
}

const PrefabDef* PrefabManager::Find(const std::string& name) const {
	for (const auto& p : prefabs_) {
		if (p.name == name) {
			return &p;
		}
	}
	return nullptr;
}

PrefabDef* PrefabManager::FindMutable(const std::string& name) {
	for (auto& p : prefabs_) {
		if (p.name == name) {
			return &p;
		}
	}
	return nullptr;
}

namespace {
	/// <summary>質感を JSON にする</summary>
	/// <param name="look">質感</param>
	/// <returns>"look" の中身</returns>
	JsonValue LookToJson(const PrefabLook& look) {
		JsonValue o = JsonValue::MakeObject();
		o["environmentCoefficient"] = static_cast<double>(look.environmentCoefficient);
		o["overrideMaterial"]       = look.overrideMaterial;
		o["metallic"]               = static_cast<double>(look.metallic);
		o["roughness"]              = static_cast<double>(look.roughness);
		o["colorScale"]             = MakeVector3(look.colorScale);
		return o;
	}

	/// <summary>JSON から質感を読む（無い項目は今の値のまま）</summary>
	/// <param name="o">"look" の中身</param>
	/// <param name="look">読んだ結果の書き込み先</param>
	void LookFromJson(const JsonValue& o, PrefabLook& look) {
		look.environmentCoefficient = static_cast<float>(o["environmentCoefficient"].AsDouble(look.environmentCoefficient));
		look.overrideMaterial       = o["overrideMaterial"].AsBool(look.overrideMaterial);
		look.metallic               = static_cast<float>(o["metallic"].AsDouble(look.metallic));
		look.roughness              = static_cast<float>(o["roughness"].AsDouble(look.roughness));
		look.colorScale             = ReadVector3(o["colorScale"], look.colorScale);
	}
}

bool PrefabManager::SaveLook(const std::string& name, const PrefabLook& look) {
	const std::string filePath = std::string(GetPrefabDir()) + "/" + name + ".json";
	auto result = JsonParser::ParseFile(filePath);
	if (!result.success || !result.value.IsObject()) {
		Log(std::string("[PrefabManager] SaveLook: cannot read ") + filePath + "\n");
		return false;
	}
	JsonValue root = std::move(result.value);
	root["look"] = LookToJson(look);
	return JsonTuning::SaveFile(filePath, root);
}

void PrefabManager::ApplyLook(IImGuiEditable* e, const PrefabLook& look) {
	if (auto* obj = dynamic_cast<Object3DInstance*>(e)) {
		obj->SetEnvironmentCoefficient(look.environmentCoefficient);
		if (look.overrideMaterial) {
			obj->SetMetallic(look.metallic);
			obj->SetRoughness(look.roughness);
		}
		const Vector4 c = obj->GetMaterialColor();
		obj->SetMaterialColor({ look.colorScale.x, look.colorScale.y, look.colorScale.z, c.w });
	} else if (auto* anim = dynamic_cast<AnimatedObject3DInstance*>(e)) {
		anim->SetEnvironmentCoefficient(look.environmentCoefficient);
		if (look.overrideMaterial) {
			anim->SetMetallicRoughness(look.metallic, look.roughness);
		}
		const Vector4 c = anim->GetMaterialColor();
		anim->SetMaterialColor({ look.colorScale.x, look.colorScale.y, look.colorScale.z, c.w });
	}
}

namespace {
	/// <summary>名前 → 文字列 の欄を読む（文字列でない値は飛ばす。欄が無ければ何もしない）</summary>
	/// <param name="json">欄の JSON</param>
	/// <param name="out">読み込み先</param>
	template <class Map>
	void ReadStringMap(const JsonValue& json, Map& out) {
		if (!json.IsObject()) {
			return;
		}
		for (const auto& kv : json.AsObject()) {
			if (kv.second.IsString()) {
				out[kv.first] = kv.second.AsString();
			}
		}
	}

	/// <summary>名前 → 文字列 の欄を書く（空なら書かない）</summary>
	/// <param name="map">書く値</param>
	/// <param name="key">欄の名前</param>
	/// <param name="root">書き込み先の JSON</param>
	template <class Map>
	void WriteStringMap(const Map& map, const char* key, JsonValue& root) {
		if (map.empty()) {
			return;
		}
		JsonValue obj = JsonValue::MakeObject();
		for (const auto& kv : map) {
			obj[kv.first] = kv.second;
		}
		root[key] = std::move(obj);
	}

	/// <summary>Primitive 用パラメータ（kind が Primitive の時だけ）を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadPrimitiveSection(const JsonValue& root, PrefabDef& out) {
		// Primitive 用パラメータ
		if (out.kind == PrefabKind::kPrimitive) {
			const JsonValue& pp = root["primitive"];
			auto& pr = out.primitiveParams;
			pr.primitiveType = static_cast<int>(pp["primitiveType"].AsInt(static_cast<int64_t>(pr.primitiveType)));
			if (pp["texturePath"].IsString()) {
				pr.texturePath = pp["texturePath"].AsString();
			}
			pr.color          = ReadVector4(pp["color"], pr.color);
			pr.blendMode      = static_cast<int>(pp["blendMode"].AsInt(static_cast<int64_t>(pr.blendMode)));
			pr.depthWrite     = pp["depthWrite"].AsBool(pr.depthWrite);
			pr.alphaReference = static_cast<float>(pp["alphaReference"].AsDouble(pr.alphaReference));
			pr.cullBackface   = pp["cullBackface"].AsBool(pr.cullBackface);
			pr.samplerMode    = static_cast<int>(pp["samplerMode"].AsInt(static_cast<int64_t>(pr.samplerMode)));
			pr.uvAutoScroll   = pp["uvAutoScroll"].AsBool(pr.uvAutoScroll);
			pr.uvScrollSpeed  = ReadVector2(pp["uvScrollSpeed"], pr.uvScrollSpeed);
			pr.uvOffset       = ReadVector2(pp["uvOffset"], pr.uvOffset);
			pr.uvScale        = ReadVector2(pp["uvScale"], pr.uvScale);
			pr.uvFlipU        = pp["uvFlipU"].AsBool(pr.uvFlipU);
			pr.uvFlipV        = pp["uvFlipV"].AsBool(pr.uvFlipV);
			pr.billboardMode  = BillboardModeFromName(pp["billboardMode"].AsString(GetBillboardModeName(pr.billboardMode)), pr.billboardMode);
			pr.timeGroup      = TimeGroupFromName(pp["timeGroup"].AsString(GetTimeGroupName(pr.timeGroup)), pr.timeGroup);
			if (pp["ring"].IsObject()) {
				ReadRingParams(pp["ring"], pr.ringParams);
			}
			if (pp["cylinder"].IsObject()) {
				ReadCylinderParams(pp["cylinder"], pr.cylinderParams);
			}
			if (pp["helix"].IsObject()) {
				ReadHelixParams(pp["helix"], pr.helixParams);
			}
		}
	}

	/// <summary>コライダー（形・オフセット・大きさ）を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadColliderSection(const JsonValue& root, PrefabDef& out) {
		const JsonValue& col = root["collider"];
		out.hasCollider = col.IsObject() && col.GetType() != JsonValue::Type::kNull;
		if (out.hasCollider) {
			// shape: "Sphere" / "OBB" / "Capsule"。未指定なら Sphere（旧形式互換）。
			out.colliderShape = EnumNameTable::FromName(kColliderShapeNames, col["shape"].AsString(), ColliderShape::kSphere);

			out.colliderOffset = ReadVector3(col["offset"], { 0,0,0 });
			out.colliderRadius = static_cast<float>(col["radius"].AsDouble(1.0));
			out.colliderHalfExtents = ReadVector3(col["halfExtents"], { kDefaultColliderHalfExtent, kDefaultColliderHalfExtent, kDefaultColliderHalfExtent });
			out.colliderCapsuleRadius = static_cast<float>(col["capsuleRadius"].AsDouble(kDefaultCapsuleRadius));
			out.colliderCapsuleHeight = static_cast<float>(col["capsuleHeight"].AsDouble(1.0));
		}
	}

	/// <summary>HP・与えるダメージ・攻撃力・撃破スコアを読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadCombatSections(const JsonValue& root, PrefabDef& out) {
		// HP
		const JsonValue& hpJ = root["hp"];
		if (hpJ.IsObject()) {
			out.hasHP = true;
			out.maxHP = static_cast<int>(hpJ["maxHP"].AsInt(static_cast<int64_t>(out.maxHP)));
		}

		// DamageDealer
		const JsonValue& ddJ = root["damageDealer"];
		if (ddJ.IsObject()) {
			out.hasDamageDealer = true;
			out.damage           = static_cast<int>(ddJ["damage"].AsInt(static_cast<int64_t>(out.damage)));
			out.attackMultiplier = static_cast<float>(ddJ["multiplier"].AsDouble(out.attackMultiplier));
			out.guardable        = ddJ["guardable"].AsBool(out.guardable);
			out.dodgeable        = ddJ["dodgeable"].AsBool(out.dodgeable);
			out.justDodgeable    = ddJ["justDodgeable"].AsBool(out.justDodgeable);
		}

		// AttackPower（数値直値 or オブジェクト）
		const JsonValue& apJ = root["attackPower"];
		if (apJ.IsObject()) {
			out.hasAttackPower = true;
			out.attackPower    = static_cast<int>(apJ["value"].AsInt(static_cast<int64_t>(out.attackPower)));
		} else if (apJ.IsNumber()) {
			out.hasAttackPower = true;
			out.attackPower    = static_cast<int>(apJ.AsInt(static_cast<int64_t>(out.attackPower)));
		}

		// ScoreValue（敵プレハブ用の撃破スコア。number or {value:int}）
		const JsonValue& svJ = root["scoreValue"];
		if (svJ.IsObject()) {
			out.scoreValue = static_cast<int>(svJ["value"].AsInt(static_cast<int64_t>(out.scoreValue)));
		} else if (svJ.IsNumber()) {
			out.scoreValue = static_cast<int>(svJ.AsInt(static_cast<int64_t>(out.scoreValue)));
		}
	}

	/// <summary>弾（速度・寿命・ホーミング・貫通）を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadBulletSection(const JsonValue& root, PrefabDef& out) {
		// Bullet（弾プレハブ用の速度・寿命・ホーミング・貫通）
		const JsonValue& blJ = root["bullet"];
		if (blJ.IsObject()) {
			out.hasBullet            = true;
			out.bulletSpeed          = static_cast<float>(blJ["speed"].AsDouble(out.bulletSpeed));
			out.bulletLifetime       = static_cast<float>(blJ["lifetime"].AsDouble(out.bulletLifetime));
			out.bulletHomingStrength = static_cast<float>(blJ["homingStrength"].AsDouble(out.bulletHomingStrength));
			out.bulletStrongHomingStrength = static_cast<float>(blJ["strongHomingStrength"].AsDouble(out.bulletStrongHomingStrength));
			out.bulletColliderGrowth = static_cast<float>(blJ["colliderGrowth"].AsDouble(out.bulletColliderGrowth));
			out.bulletPenetrate      = blJ["penetrate"].AsBool(out.bulletPenetrate);
			out.bulletPenetrateDamageRate = static_cast<float>(blJ["penetrateDamageRate"].AsDouble(out.bulletPenetrateDamageRate));
			if (blJ["penetrateEffect"].IsString()) {
				out.bulletPenetrateEffect = blJ["penetrateEffect"].AsString();
			}
		}
	}

	/// <summary>近接攻撃（持続・オフセット・コンボ・刃の判定）を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadMeleeSection(const JsonValue& root, PrefabDef& out) {
		// Melee（近接攻撃プレハブ用：持続・オフセット・コンボ・本/持続あて）
		const JsonValue& meJ = root["melee"];
		if (meJ.IsObject()) {
			out.hasMelee             = true;
			out.meleeStartup         = static_cast<float>(meJ["startup"].AsDouble(out.meleeStartup));
			out.meleeActiveDuration  = static_cast<float>(meJ["activeDuration"].AsDouble(out.meleeActiveDuration));
			out.meleeOffset          = ReadVector3(meJ["offset"], out.meleeOffset);
			out.meleeComboWindow     = static_cast<float>(meJ["comboWindow"].AsDouble(out.meleeComboWindow));
			out.meleeRecovery        = static_cast<float>(meJ["recovery"].AsDouble(out.meleeRecovery));
			out.meleeCleanWindow     = static_cast<float>(meJ["cleanWindow"].AsDouble(out.meleeCleanWindow));
			out.meleeCleanMultiplier = static_cast<float>(meJ["cleanMultiplier"].AsDouble(out.meleeCleanMultiplier));
			out.meleeLateMultiplier  = static_cast<float>(meJ["lateMultiplier"].AsDouble(out.meleeLateMultiplier));
			out.meleeFollowBlade     = meJ["follow"].AsString(std::string()) == "blade";
			out.meleeBladeRadius     = static_cast<float>(meJ["bladeRadius"].AsDouble(out.meleeBladeRadius));
			out.meleeBladeReachRail  = static_cast<float>(meJ["bladeReachRail"].AsDouble(out.meleeBladeReachRail));
			out.meleeBladeReachBoss  = static_cast<float>(meJ["bladeReachBoss"].AsDouble(out.meleeBladeReachBoss));
		}
	}

	/// <summary>敵の移動と運び屋の子敵を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadEnemySections(const JsonValue& root, PrefabDef& out) {
		// Movement（敵プレハブ用：登場/移動の方法と速度）
		const JsonValue& mvJ = root["movement"];
		if (mvJ.IsObject()) {
			out.hasMovement        = true;
			out.movementType       = MovementTypeFromStr(mvJ["type"].AsString(MovementTypeToStr(out.movementType)), out.movementType);
			out.moveSpeed          = static_cast<float>(mvJ["moveSpeed"].AsDouble(out.moveSpeed));
			out.hoverApproachSpeed = static_cast<float>(mvJ["hoverApproachSpeed"].AsDouble(out.hoverApproachSpeed));
			out.hoverHoldDuration  = static_cast<float>(mvJ["hoverHoldDuration"].AsDouble(out.hoverHoldDuration));
			out.hoverTeleport      = mvJ["teleport"].AsBool(out.hoverTeleport);
		}

		// Carrier（運び屋プレハブ用の子敵パラメータ）
		const JsonValue& caJ = root["carrier"];
		if (caJ.IsObject()) {
			out.hasCarrier               = true;
			out.carrierChildLifetimeSec  = static_cast<float>(caJ["childLifetimeSec"].AsDouble(out.carrierChildLifetimeSec));
			out.carrierChildWanderRadius = static_cast<float>(caJ["childWanderRadius"].AsDouble(out.carrierChildWanderRadius));
			out.carrierChildMoveSpeed    = static_cast<float>(caJ["childMoveSpeed"].AsDouble(out.carrierChildMoveSpeed));
			out.carrierChildSpawnDrop    = static_cast<float>(caJ["childSpawnDrop"].AsDouble(out.carrierChildSpawnDrop));
			out.carrierChildDropDistance = static_cast<float>(caJ["childDropDistance"].AsDouble(out.carrierChildDropDistance));
			out.carrierChildDropTime     = static_cast<float>(caJ["childDropTime"].AsDouble(out.carrierChildDropTime));
		}
	}

	/// <summary>プレイヤーのチャージ・精密射撃・武器を読む</summary>
	/// <param name="root">プレハブの JSON</param>
	/// <param name="out">読み込み先</param>
	void ReadPlayerSections(const JsonValue& root, PrefabDef& out) {
		// Charge（プレイヤープレハブ用のチャージ時間 + 連射間隔）
		const JsonValue& chJ = root["charge"];
		if (chJ.IsObject()) {
			out.hasCharge        = true;
			out.chargeStage1Time = static_cast<float>(chJ["stage1Time"].AsDouble(out.chargeStage1Time));
			out.chargeStage2Time = static_cast<float>(chJ["stage2Time"].AsDouble(out.chargeStage2Time));
			out.chargeFireRate   = static_cast<float>(chJ["fireRate"].AsDouble(out.chargeFireRate));
		}

		// Precision（プレイヤープレハブ用の精密射撃モード加算値）
		const JsonValue& prJ = root["precision"];
		if (prJ.IsObject()) {
			out.hasPrecision       = true;
			out.precisionSpeedAdd  = static_cast<float>(prJ["speedAdd"].AsDouble(out.precisionSpeedAdd));
			out.precisionHomingAdd = static_cast<float>(prJ["homingAdd"].AsDouble(out.precisionHomingAdd));
		}

		// Weapon（プレイヤープレハブ用のソケット追従武器）
		const JsonValue& weJ = root["weapon"];
		if (weJ.IsObject()) {
			out.hasWeapon     = true;
			out.weaponEnabled = weJ["enabled"].AsBool(out.weaponEnabled);
			if (weJ["modelDir"].IsString()) {
				out.weaponModelDir  = weJ["modelDir"].AsString();
			}
			if (weJ["modelFile"].IsString()) {
				out.weaponModelFile = weJ["modelFile"].AsString();
			}
			if (weJ["bone"].IsString()) {
				out.weaponBone      = weJ["bone"].AsString();
			}
			out.weaponOffsetTranslate = ReadVector3(weJ["translate"], out.weaponOffsetTranslate);
			out.weaponOffsetRotate    = ReadVector3(weJ["rotate"],    out.weaponOffsetRotate);
			out.weaponOffsetScale     = ReadVector3(weJ["scale"],     out.weaponOffsetScale);
		}
	}

	/// <summary>Primitive 用パラメータ（kind が Primitive の時だけ）を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WritePrimitiveSection(const PrefabDef& def, JsonValue& root) {
		if (def.kind == PrefabKind::kPrimitive) {
			const auto& pr = def.primitiveParams;
			JsonValue pp = JsonValue::MakeObject();
			pp["primitiveType"] = static_cast<int64_t>(pr.primitiveType);
			pp["texturePath"]   = pr.texturePath;
			pp["color"]         = MakeVector4(pr.color);
			pp["blendMode"]     = static_cast<int64_t>(pr.blendMode);
			pp["depthWrite"]    = pr.depthWrite;
			pp["alphaReference"] = static_cast<double>(pr.alphaReference);
			pp["cullBackface"]  = pr.cullBackface;
			pp["samplerMode"]   = static_cast<int64_t>(pr.samplerMode);
			pp["uvAutoScroll"]  = pr.uvAutoScroll;
			pp["uvScrollSpeed"] = MakeVector2(pr.uvScrollSpeed);
			pp["uvOffset"]      = MakeVector2(pr.uvOffset);
			pp["uvScale"]       = MakeVector2(pr.uvScale);
			pp["uvFlipU"]       = pr.uvFlipU;
			pp["uvFlipV"]       = pr.uvFlipV;
			pp["billboardMode"] = std::string(GetBillboardModeName(pr.billboardMode));
			pp["timeGroup"]     = std::string(GetTimeGroupName(pr.timeGroup));
			pp["ring"]     = MakeRingParams(pr.ringParams);
			pp["cylinder"] = MakeCylinderParams(pr.cylinderParams);
			pp["helix"]    = MakeHelixParams(pr.helixParams);
			root["primitive"] = std::move(pp);
		}
	}

	/// <summary>コライダーを書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WriteColliderSection(const PrefabDef& def, JsonValue& root) {
		if (def.hasCollider) {
			JsonValue colObj = JsonValue::MakeObject();
			colObj["shape"] = std::string(EnumNameTable::ToName(kColliderShapeNames, def.colliderShape,
				kColliderShapeNames[static_cast<std::size_t>(ColliderShape::kSphere)]));
			colObj["offset"] = MakeVector3(def.colliderOffset);
			colObj["radius"] = static_cast<double>(def.colliderRadius);
			colObj["halfExtents"] = MakeVector3(def.colliderHalfExtents);
			colObj["capsuleRadius"] = static_cast<double>(def.colliderCapsuleRadius);
			colObj["capsuleHeight"] = static_cast<double>(def.colliderCapsuleHeight);
			root["collider"] = std::move(colObj);
		}
	}

	/// <summary>HP・与えるダメージ・攻撃力を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WriteCombatSections(const PrefabDef& def, JsonValue& root) {
		if (def.hasHP) {
			JsonValue hpObj = JsonValue::MakeObject();
			hpObj["maxHP"] = static_cast<int64_t>(def.maxHP);
			root["hp"] = std::move(hpObj);
		}

		if (def.hasDamageDealer) {
			JsonValue ddObj = JsonValue::MakeObject();
			ddObj["damage"]     = static_cast<int64_t>(def.damage);
			ddObj["multiplier"] = static_cast<double>(def.attackMultiplier);
			ddObj["guardable"]     = def.guardable;
			ddObj["dodgeable"]     = def.dodgeable;
			ddObj["justDodgeable"] = def.justDodgeable;
			root["damageDealer"] = std::move(ddObj);
		}

		if (def.hasAttackPower) {
			JsonValue apObj = JsonValue::MakeObject();
			apObj["value"] = static_cast<int64_t>(def.attackPower);
			root["attackPower"] = std::move(apObj);
		}
	}

	/// <summary>弾を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WriteBulletSection(const PrefabDef& def, JsonValue& root) {
		if (def.hasBullet) {
			JsonValue blObj = JsonValue::MakeObject();
			blObj["speed"]          = static_cast<double>(def.bulletSpeed);
			blObj["lifetime"]       = static_cast<double>(def.bulletLifetime);
			blObj["homingStrength"] = static_cast<double>(def.bulletHomingStrength);
			blObj["strongHomingStrength"] = static_cast<double>(def.bulletStrongHomingStrength);
			blObj["colliderGrowth"] = static_cast<double>(def.bulletColliderGrowth);
			blObj["penetrate"]      = def.bulletPenetrate;
			blObj["penetrateDamageRate"] = static_cast<double>(def.bulletPenetrateDamageRate);
			blObj["penetrateEffect"] = def.bulletPenetrateEffect;
			root["bullet"] = std::move(blObj);
		}
	}

	/// <summary>近接攻撃を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WriteMeleeSection(const PrefabDef& def, JsonValue& root) {
		if (def.hasMelee) {
			JsonValue meObj = JsonValue::MakeObject();
			meObj["startup"]         = static_cast<double>(def.meleeStartup);
			meObj["activeDuration"]  = static_cast<double>(def.meleeActiveDuration);
			meObj["offset"]          = MakeVector3(def.meleeOffset);
			meObj["comboWindow"]     = static_cast<double>(def.meleeComboWindow);
			meObj["recovery"]        = static_cast<double>(def.meleeRecovery);
			meObj["cleanWindow"]     = static_cast<double>(def.meleeCleanWindow);
			meObj["cleanMultiplier"] = static_cast<double>(def.meleeCleanMultiplier);
			meObj["lateMultiplier"]  = static_cast<double>(def.meleeLateMultiplier);
			if (def.meleeFollowBlade) {
				meObj["follow"]         = std::string("blade");
				meObj["bladeRadius"]    = static_cast<double>(def.meleeBladeRadius);
				meObj["bladeReachRail"] = static_cast<double>(def.meleeBladeReachRail);
				meObj["bladeReachBoss"] = static_cast<double>(def.meleeBladeReachBoss);
			}
			root["melee"] = std::move(meObj);
		}
	}

	/// <summary>敵の移動と運び屋の子敵を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WriteEnemySections(const PrefabDef& def, JsonValue& root) {
		if (def.hasMovement) {
			JsonValue mvObj = JsonValue::MakeObject();
			mvObj["type"]               = std::string(MovementTypeToStr(def.movementType));
			mvObj["moveSpeed"]          = static_cast<double>(def.moveSpeed);
			mvObj["hoverApproachSpeed"] = static_cast<double>(def.hoverApproachSpeed);
			mvObj["hoverHoldDuration"]  = static_cast<double>(def.hoverHoldDuration);
			if (def.hoverTeleport) {
				mvObj["teleport"] = true;
			}
			root["movement"] = std::move(mvObj);
		}

		if (def.hasCarrier) {
			JsonValue caObj = JsonValue::MakeObject();
			caObj["childLifetimeSec"]  = static_cast<double>(def.carrierChildLifetimeSec);
			caObj["childWanderRadius"] = static_cast<double>(def.carrierChildWanderRadius);
			caObj["childMoveSpeed"]    = static_cast<double>(def.carrierChildMoveSpeed);
			caObj["childSpawnDrop"]    = static_cast<double>(def.carrierChildSpawnDrop);
			caObj["childDropDistance"] = static_cast<double>(def.carrierChildDropDistance);
			caObj["childDropTime"]     = static_cast<double>(def.carrierChildDropTime);
			root["carrier"] = std::move(caObj);
		}
	}

	/// <summary>プレイヤーのチャージ・精密射撃・武器を書く（持っていない欄は書かない）</summary>
	/// <param name="def">プレハブ</param>
	/// <param name="root">書き込み先の JSON</param>
	void WritePlayerSections(const PrefabDef& def, JsonValue& root) {
		if (def.hasCharge) {
			JsonValue chObj = JsonValue::MakeObject();
			chObj["stage1Time"] = static_cast<double>(def.chargeStage1Time);
			chObj["stage2Time"] = static_cast<double>(def.chargeStage2Time);
			chObj["fireRate"]   = static_cast<double>(def.chargeFireRate);
			root["charge"] = std::move(chObj);
		}

		if (def.hasPrecision) {
			JsonValue prObj = JsonValue::MakeObject();
			prObj["speedAdd"]  = static_cast<double>(def.precisionSpeedAdd);
			prObj["homingAdd"] = static_cast<double>(def.precisionHomingAdd);
			root["precision"] = std::move(prObj);
		}

		if (def.hasWeapon) {
			JsonValue weObj = JsonValue::MakeObject();
			weObj["enabled"]   = def.weaponEnabled;
			weObj["modelDir"]  = def.weaponModelDir;
			weObj["modelFile"] = def.weaponModelFile;
			weObj["bone"]      = def.weaponBone;
			weObj["translate"] = MakeVector3(def.weaponOffsetTranslate);
			weObj["rotate"]    = MakeVector3(def.weaponOffsetRotate);
			weObj["scale"]     = MakeVector3(def.weaponOffsetScale);
			root["weapon"] = std::move(weObj);
		}
	}
}

bool PrefabManager::LoadFile(const std::string& filePath, PrefabDef& out) const {
	auto result = JsonParser::ParseFile(filePath);
	if (!result.success) {
		Log(std::string("[PrefabManager] Parse error in ") + filePath + ": " + result.errorMessage + "\n");
		return false;
	}
	const JsonValue& root = result.value;

	// 名前はファイル名から（拡張子無し）
	std::filesystem::path p(filePath);
	out.name = p.stem().string();

	// kind（後方互換：未指定なら model.animated を見て Object3D/Animated を判定）
	if (root["kind"].IsString()) {
		out.kind = EnumNameTable::FromName(kPrefabKindNames, root["kind"].AsString(), PrefabKind::kObject3D);
	} else {
		bool animated = root["model"]["animated"].AsBool(false);
		out.kind = animated ? PrefabKind::kAnimated : PrefabKind::kObject3D;
	}
	out.isAnimated = (out.kind == PrefabKind::kAnimated);

	out.modelDir = root["model"]["dir"].AsString();
	out.modelFile = root["model"]["file"].AsString();

	// 質感の上書き（27_EnemyModels.md §10）
	const JsonValue& lookJ = root["look"];
	if (lookJ.IsObject()) {
		out.hasLook = true;
		LookFromJson(lookJ, out.look);
	}
	out.tag = TagFromName(root["tag"].AsString());

	out.defaultScale = ReadVector3(root["defaults"]["scale"], { 1,1,1 });
	out.defaultRotate = ReadVector3(root["defaults"]["rotate"], { 0,0,0 });

	ReadPrimitiveSection(root, out);
	ReadColliderSection(root, out);
	ReadCombatSections(root, out);
	ReadBulletSection(root, out);
	ReadMeleeSection(root, out);
	ReadEnemySections(root, out);
	ReadPlayerSections(root, out);

	// エフェクトスロット（スロット名 → エフェクト名）・弾プレハブスロット（スロット名 → 弾プレハブ名）
	ReadStringMap(root["effects"], out.effects);
	ReadStringMap(root["bulletPrefabs"], out.bulletPrefabs);

	return true;
}

bool PrefabManager::Save(const PrefabDef& def, const std::string& filePath) {
	JsonValue root = JsonValue::MakeObject();

	root["kind"] = std::string(EnumNameTable::ToName(kPrefabKindNames, def.kind, kPrefabKindNames[static_cast<std::size_t>(PrefabKind::kObject3D)]));

	JsonValue modelObj = JsonValue::MakeObject();
	modelObj["dir"] = def.modelDir;
	modelObj["file"] = def.modelFile;
	modelObj["animated"] = (def.kind == PrefabKind::kAnimated);
	root["model"] = std::move(modelObj);
	if (def.hasLook) {
		root["look"] = LookToJson(def.look);
	}

	root["tag"] = std::string(GetTagName(def.tag));

	JsonValue defaultsObj = JsonValue::MakeObject();
	defaultsObj["scale"] = MakeVector3(def.defaultScale);
	defaultsObj["rotate"] = MakeVector3(def.defaultRotate);
	root["defaults"] = std::move(defaultsObj);

	WritePrimitiveSection(def, root);
	WriteColliderSection(def, root);
	WriteCombatSections(def, root);
	WriteBulletSection(def, root);

	// Enemy/Boss のスコア（デフォルト 10 から外れていれば書き出す）
	if (def.scoreValue != kDefaultScoreValue) {
		root["scoreValue"] = static_cast<int64_t>(def.scoreValue);
	}

	WriteMeleeSection(def, root);
	WriteEnemySections(def, root);
	WritePlayerSections(def, root);

	// エフェクトスロット・弾プレハブスロット
	WriteStringMap(def.effects, "effects", root);
	WriteStringMap(def.bulletPrefabs, "bulletPrefabs", root);

	// ディレクトリ作成
	return JsonTuning::SaveFile(filePath, root);
}
