#include "StagePlayScene.h"
#include "Enemy/Rig/SurfaceSnap.h"
#include "DefaultTextures.h"
#include "Score/GameSession.h"
#include "ArcProfileMacros.h"
#include "Components/Gameplay.h"
#include "SoundManager.h"
#include "Physics/CollisionGeometry.h"
#include "Components/CollisionManager.h"

#include "Camera.h"
#include "Object3DManager.h"
#include "SpriteManager.h"
#include "SceneManager.h"
#include "TransitionManager.h"
#include "InputManager.h"
#include "InputAction.h"
#include "Config/GameActions.h"
#include "Game.h"
#include "Skybox.h"
#include "DirectXCore.h"
#include "PostEffect.h"
#include "MaskedGrayscaleEffect.h"
#include "Primitive/LineRenderer.h"
#include "Spline/SplineCurveActor.h"
#include "BossArenaWater.h"
#include "RiverWater.h"
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <random>
#include <unordered_set>
#include "Components/EntityTag.h"
#include "AnimatedObject3DInstance.h"
#include "AnimatedModelInstance.h"
#include "AnimatedMeshCache.h"
#include "Object3DInstance.h"
#include "Primitive/PrimitiveInstance.h"
#include "Primitive/PrimitivePipeline.h"
#include "Effect/LightningRuntime.h"
#include "Particle/GPUParticleManager.h"
#include "SpriteInstance.h"
#include "LightManager.h"
#include "StageStart/StageStartGeometry.h"
#include "StageStart/CloudTopIntro.h"
#include "StageStart/PlayerWingUnit.h"
#include "LogBuffer.h"
#include "SessionLogger.h"
#include "Components/SphereCollider.h"
#include "KeyboardInput.h"
#include "ControllerInput.h"
#include "UI/Reticle.h"
#include "UI/BossLockOnMarker.h"
#include "UI/BossStunBar.h"
#include "UI/BossCounterRing.h"
#include "Enemy/EnemyController.h"
#include "Enemy/EnemyCommandFactory.h"
#include "Enemy/Boss/BossStateMachine.h"
#include "Enemy/EnemyContext.h"
#include "Score/ScoreManager.h"
#include "Score/BossRetryState.h"
#include "Score/EtherState.h"
#include "Frustum.h"
#include "Score/DifficultyProfile.h"
#include "Score/MainWeaponCatalog.h"
#include "Score/ShieldCatalog.h"
#include "Score/LootLedger.h"
#include "Score/StageClearRecord.h"
#include "Effect/BeamShieldRenderer.h"
#include "Effect/BeamBladeRenderer.h"
#include "Effect/BladeTrailRenderer.h"
#include "ModelManager.h"
#include "TextRenderer.h"
#include "FontAtlas.h"
#include "Effect/EffectManager.h"
#include "Components/PrefabManager.h"
#include "Components/Prefab.h"

#include "MouseInput.h"
#ifdef _DEBUG
#include "ViewportWindow.h"
#endif
#include "MathUtility.h"
#include "WindowsApplication.h"
#include "UIPointer.h"
#include <algorithm>
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <filesystem>
#include <iterator>
#include <string_view>
#include <format>
#include "Cloud/CloudRaymarcher.h"
#include "Profiling/LoadProfiler.h"
#include "ScenePreloader.h"
#include <shellapi.h> // CommandLineToArgvW（計測用の起動引数）
#include <cwchar>
#include "Easing.h"

#ifdef _DEBUG
#include "imgui.h"
#include "ImGuiInputString.h"
#include "ImGuiManager.h"
#include "IImGuiEditable.h"
#include "Primitive/DebugDraw.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kStagePlayTuningPath = "Resources/Json/Tuning/StagePlay.json";

	/// <summary>StagePlay.json の 1 つの欄を読む（LoadTuningFromJson より後に作る部品が自分の欄を読む用）</summary>
	/// <param name="key">欄の名前</param>
	/// <returns>欄の写し（ファイル・欄が無ければ null）</returns>
	JsonValue LoadStagePlayTuningSection(const char* key) {
		JsonValue loaded;
		if (!JsonTuning::LoadFile(kStagePlayTuningPath, loaded)) {
			return JsonValue();
		}
		const JsonValue& root = loaded;
		return root[key];
	}

	// 雲海の縦穴（降下の線）を拾う秒の範囲。急降下 idx17→23（51〜69 秒）の雲の層を上下にはみ出して覆う
	constexpr float kCloudShaftStartSec = 48.0f;
	constexpr float kCloudShaftEndSec = 66.0f;
	// 雲の流れの向き（自機の最初の進行方向）を取る：レールの 0 秒からこの秒までの向き
	constexpr float kCloudFlowDirectionSampleSec = 5.0f;
	// 箱の角の数
	constexpr int kBoxCornerCount = 8;
	// 角の番号のうち Y の向きを決める bit
	constexpr int kCornerBitY = 2;
	// 角の番号のうち Z の向きを決める bit
	constexpr int kCornerBitZ = 4;
	// 長さ・秒数・w がこれ以下なら 0 とみなす（0 割りを避ける）
	constexpr float kTinyEpsilon = 1e-4f;
	// 分身の数（上・右・下・左）
	constexpr int kJdCloneCount = 4;
	/// <summary>分身 1 体分の置き場所の向き（縦の軸・横の軸それぞれの符号）</summary>
	struct JdCloneDirection {
		float vertical;   // 縦の軸（STG＝カメラ上、ボス戦＝地上の前）に掛ける符号
		float horizontal; // 横の軸（STG＝カメラ右、ボス戦＝地上の右）に掛ける符号
	};
	// 分身の置き場所の向き（添字 = 分身の番号。並びは CounterDir の Up / Right / Down / Left）
	constexpr JdCloneDirection kJdCloneDirections[kJdCloneCount] = {
		{  1.0f,  0.0f }, // Up   （奥／カメラ上）
		{  0.0f,  1.0f }, // Right（右）
		{ -1.0f,  0.0f }, // Down （手前／カメラ下）
		{  0.0f, -1.0f }, // Left （左）
	};
	// CounterDir の値から分身の番号を引く時に引く数（CounterDir::kNone の分）
	constexpr int kJdFirstCounterDir = 1;

	// 実行中に作る UI のスプライト名（シーンの save に混ざっていても読み込みで作らない）
	constexpr std::string_view kRuntimeSpriteNames[] = {
		"HPBarBackground", "HPBarForeground",
		"SpecialGaugeBackground", "SpecialGaugeForeground",
	};
	// justDodge.presentation の値（24 番 §16.3）
	constexpr const char* kJdPresentationClones = "clones";
	constexpr const char* kJdPresentationCamera = "camera";
	// 案 B：自機が構えのクリップへ移るフェード [秒]
	constexpr float kJdStanceFade = 0.1f;
	// 演出の強さがこれ以下なら掛けない
	constexpr float kVisibleEpsilon = 0.001f;
	// 長さ・距離がこれより大きければ向きを求める
	constexpr float kNearZero = 1e-3f;
	// 追加回避の間、射撃禁止を延ばし続ける秒数 [秒]
	constexpr float kDodgeShootLockoutSeconds = 0.05f;
	// 被弾無敵の残り時間を無敵でない状態（0 以下）に戻すときの値の大きさ（−2）
	constexpr float kInvincibilityResetTimer = 2.0f;
	// 向きの長さがこれより小さければ代わりの向きを使う
	constexpr float kBasisEpsilon = 1e-5f;
	// ImGui：フェーズ表示の文字色 R
	constexpr float kPhaseTextR = 0.4f;
	// ImGui：フェーズ表示の文字色 G と B
	constexpr float kPhaseTextGB = 0.9f;
	// ImGui：クールタイム中の文字色 G（橙）
	constexpr float kCooldownTextG = 0.5f;
	// ImGui：クールタイム中の文字色 B（橙）
	constexpr float kCooldownTextB = 0.3f;
	// ImGui：発動できるときの文字色 R（緑）
	constexpr float kReadyTextR = 0.4f;
	// ImGui：発動できるときの文字色 B（緑）
	constexpr float kReadyTextB = 0.5f;
	// ImGui のテストで自機に与えるダメージ
	constexpr int kTestDamage = 10;
	// ImGui のテストで足すスコア
	constexpr int kTestScoreAdd = 1000;
	// 雷のテスト：始めと終わりの太さ [m]
	constexpr float kTestBoltWidth = 0.4f;
	// 雷のテスト：板の枚数
	constexpr int kTestBoltPlaneCount = 3;
	// 雷のテスト：両端を薄くする長さ [m]
	constexpr float kTestBoltFadeLength = 0.5f;
	// 雷のテスト：色 R
	constexpr float kTestBoltColorR = 0.6f;
	// 雷のテスト：色 G
	constexpr float kTestBoltColorG = 0.8f;
	// 雷のテスト：折れ曲がりを細かくする回数
	constexpr int kTestBoltGenerations = 5;
	// 雷のテスト：折れ曲がりのずれの上限（長さに対する割合）
	constexpr float kTestBoltMaxOffsetRatio = 0.15f;
	// 雷のテスト：枝分かれする確率
	constexpr float kTestBoltBranchProbability = 0.15f;
	// 雷のテスト：枝の長さの倍率
	constexpr float kTestBoltBranchLengthScale = 0.25f;
	// 雷のテスト：カメラの前方の終点までの距離 [m]
	constexpr float kTestBoltDistance = 30.0f;
	// カメラの初めの位置を原点から手前（−Z）へ離す距離 [m]
	constexpr float kInitialCameraBackZ = 20.0f;
	// BGM の音量（0〜1）
	constexpr float kBgmVolume = 0.5f;
	// ポーズ中の暗幕の濃さ
	constexpr float kPauseDimAlpha = 0.55f;
	// 仮の刃の太さの倍率（X・Y）
	constexpr float kTempBladeThickness = 0.3f;
	// 仮の刃の長さの倍率（Z）
	constexpr float kTempBladeLength = 6.0f;
	// 仮の刃を手から前へずらす量 [m]
	constexpr float kTempBladeOffsetZ = 1.5f;
	// 待機中のカメラの揺れ：pitch の速さ
	constexpr float kIdleSwayFreqPitch = 0.83f;
	// 待機中のカメラの揺れ：yaw の速さ
	constexpr float kIdleSwayFreqYaw = 0.61f;
	// 待機中のカメラの揺れ：yaw の位相のずれ [rad]
	constexpr float kIdleSwayPhaseYaw = 1.3f;
	// 待機中のカメラの揺れ：roll の速さ
	constexpr float kIdleSwayFreqRoll = 0.47f;
	// 待機中のカメラの揺れ：roll の位相のずれ [rad]
	constexpr float kIdleSwayPhaseRoll = 2.1f;
	// 待機中のカメラの揺れ：上下の速さ
	constexpr float kIdleSwayFreqLift = 1.07f;
	// 待機中のカメラの揺れ：上下の位相のずれ [rad]
	constexpr float kIdleSwayPhaseLift = 0.7f;
	// ボスの HP バーの上端から「BOSS」まで [px]
	constexpr float kBossLabelOffsetY = 34.0f;
	// 「BOSS」の文字の大きさ
	constexpr float kBossLabelScale = 0.9f;
	// 文字の縁の太さ [px]
	constexpr float kTextOutline = 2.0f;
	// ポーズメニューの縦の位置（画面の高さに対する割合）
	constexpr float kPauseMenuHeightRatio = 0.58f;
	// ポーズメニューの項目：リトライ
	constexpr int kPauseItemRetry = 2;
	// ポーズメニューの項目：ステージセレクトに戻る
	constexpr int kPauseItemStageSelect = 3;
	// ポーズメニューの項目：タイトルに戻る
	constexpr int kPauseItemTitle = 4;
	// 「PAUSE」の文字の大きさ
	constexpr float kPauseHeadingScale = 2.5f;
	// 確認の見出しの文字の大きさ
	constexpr float kConfirmHeadingScale = 1.6f;
	// ポーズの見出しの縦の位置（画面の高さに対する割合）
	constexpr float kPauseHeadingHeightRatio = 0.28f;
	// ポーズの見出しの縁の太さ [px]
	constexpr float kPauseHeadingOutline = 3.0f;
	// 確認の見出しから注意書きまで [px]
	constexpr float kConfirmNoteOffsetY = 70.0f;
	// 確認の注意書きの灰色の明るさ
	constexpr float kConfirmNoteGray = 0.85f;
	// 確認の画面の注意書きの文字の大きさ
	constexpr float kConfirmNoteScale = 0.9f;
	// フレーム時間をこの fps の 1 フレームまでに切り詰める（ロード直後に飛ばないように）
	constexpr float kMinDeltaTimeFps = 30.0f;
	// World のフレーム時間がこれ以下ならゲームが止まっているとみなす [秒]
	constexpr float kFrozenDeltaTime = 0.0001f;
	// 撃破の後の小さな爆発の効果音の音量
	constexpr float kExplodeSeVolume = 0.6f;
	// 長さ（の 2 乗）がこれ以下なら向きを求めない
	constexpr float kSquaredEpsilon = 1e-6f;
	// Debug：銃口の印（十字）の大きさ [m]
	constexpr float kMuzzleDebugCrossSize = 0.15f;
	// 銃口のデバッグの印の色（緑）
	constexpr Vector4 kMuzzleDebugColor = { 0.2f, 1.0f, 0.3f, 1.0f };
	// 近接派生中のクリップのマージン（実質制限なし）
	constexpr float kMeleeClipMarginFree = 10.0f;
	// 今の位置を含むマージンに足す余裕・押し戻す先をマージンより内側にする量（NDC）
	constexpr float kClipMarginSlack = 0.05f;
	// 画面の外へ出た自機を内側へ押し戻す速さ [画面の比/秒]
	constexpr float kClipPushBackSpeed = 30.0f;
	// 画面端の判定で、動かない軸の NDC の計算の誤差として見逃す量
	constexpr float kClipNdcTolerance = 1e-4f;
	// カメラの上方向の Y がこれより大きいときだけ床まで持ち上げる
	constexpr float kMinCameraUpY = 0.1f;
	// チャージの 2 段目のレベル
	constexpr float kChargeLevel2 = 2.0f;
	// 連射間隔の指定が無いときの間隔 [秒]
	constexpr float kDefaultFireInterval = 0.12f;
	// スコアの表示の上限（5 桁で頭打ち）
	constexpr int kMaxDisplayScore = 99999;
	// 雲海の縦穴のためにレールの降下区間を拾う点の数
	constexpr int kCloudShaftSampleCount = 16;
	// 雲海の縦穴の点の最後の番号（点の数 −1）
	constexpr float kCloudShaftSampleLastIndex = 15.0f;
	// ゲージの上限がこれ以下なら比率を 0 にする
	constexpr float kGaugeMaxEpsilon = 0.0001f;
	// 体の楕円の半径がこれより小さければ指定が無いとみなす [m]
	constexpr float kMinEllipseRadius = 0.01f;
	// 体の楕円の横の半径の代わりの値 [m]
	constexpr float kFallbackEllipseHorizontal = 0.5f;
	// 体の楕円の縦の半径を横の何倍にするか（代わりの値）
	constexpr float kFallbackEllipseAspect = 1.8f;

	/// <summary>起動引数 "--key 値" の値を返す。計測用（tools/Python/run_cloud_bench.py）</summary>
	/// <param name="key">引数の名前（"--bench-hold" など）</param>
	/// <returns>続く値（無ければ空）</returns>
	std::wstring FindCommandLineValue(const wchar_t* key) {
		std::wstring value;
		int argc = 0;
		LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
		if (!argv) {
			return value;
		}
		for (int i = 1; i + 1 < argc; ++i) {
			if (std::wcscmp(argv[i], key) == 0) {
				value = argv[i + 1];
				break;
			}
		}
		::LocalFree(argv);
		return value;
	}

	/// <summary>コライダーを囲む箱の半幅（ローカル軸。球・OBB・カプセルの外殻）</summary>
	/// <param name="col">コライダー</param>
	/// <returns>半幅（軸ごと）</returns>
	Vector3 ColliderHalfExtents(const Collider& col) {
		switch (col.shape) {
		case ColliderShape::kSphere:  return { col.radius, col.radius, col.radius };
		case ColliderShape::kOBB:     return col.halfExtents;
		case ColliderShape::kCapsule: return { col.capsuleRadius, 0.5f * col.capsuleHeight + col.capsuleRadius, col.capsuleRadius };
		}
		return { 0.0f, 0.0f, 0.0f };
	}

	/// <summary>中心 center・軸 axes・半幅 he の箱の 8 つの角を vp で投影し、NDC の |x| / |y| の最大を求める</summary>
	/// <param name="center">箱の中心（ワールド）</param>
	/// <param name="axes">箱の軸 3 本（ワールド・正規化）</param>
	/// <param name="he">軸ごとの半幅</param>
	/// <param name="vp">ビュー×プロジェクション行列</param>
	/// <param name="outMaxX">NDC の |x| の最大</param>
	/// <param name="outMaxY">NDC の |y| の最大</param>
	/// <returns>求めたら true。カメラの後ろに回った角があれば false（画面に収まっているとは言えない）</returns>
	bool ColliderMaxAbsNdc(const Vector3& center, const Vector3 axes[3], const Vector3& he, const Matrix4x4& vp,
		float& outMaxX, float& outMaxY) {
		outMaxX = 0.0f;
		outMaxY = 0.0f;
		for (int i = 0; i < kBoxCornerCount; ++i) {
			const float sx = (i & 1) ? +1.0f : -1.0f;
			const float sy = (i & kCornerBitY) ? +1.0f : -1.0f;
			const float sz = (i & kCornerBitZ) ? +1.0f : -1.0f;
			const Vector3 c{
				center.x + axes[0].x * he.x * sx + axes[1].x * he.y * sy + axes[2].x * he.z * sz,
				center.y + axes[0].y * he.x * sx + axes[1].y * he.y * sy + axes[2].y * he.z * sz,
				center.z + axes[0].z * he.x * sx + axes[1].z * he.y * sy + axes[2].z * he.z * sz,
			};
			const float wx = c.x * vp.m[0][0] + c.y * vp.m[1][0] + c.z * vp.m[2][0] + vp.m[3][0];
			const float wy = c.x * vp.m[0][1] + c.y * vp.m[1][1] + c.z * vp.m[2][1] + vp.m[3][1];
			const float ww = c.x * vp.m[0][3] + c.y * vp.m[1][3] + c.z * vp.m[2][3] + vp.m[3][3];
			if (ww <= kTinyEpsilon) {
				return false;
			}
			outMaxX = (std::max)(outMaxX, std::fabs(wx / ww));
			outMaxY = (std::max)(outMaxY, std::fabs(wy / ww));
		}
		return true;
	}
}

StagePlayScene::StagePlayScene() = default;
StagePlayScene::~StagePlayScene() = default;

template <class Self, class Visitor>
void StagePlayScene::VisitBossHpBarTuning(Self& self, const Visitor& visitor) {
	visitor("width", self.bossHpBarWidth_);
	visitor("height", self.bossHpBarHeight_);
	visitor("posY", self.bossHpBarPosY_);
	visitor("delaySpeed", self.bossHpDelaySpeed_);
	visitor("backColor", self.bossHpBackColor_);
	visitor("delayColor", self.bossHpDelayColor_);
	visitor("fillColor", self.bossHpFillColor_);
	visitor("rageFillColor", self.bossHpRageFillColor_);
	visitor("rageMarkColor", self.bossHpRageMarkColor_);
	visitor("rageMarkWidth", self.bossHpRageMarkWidth_);
}

template <class Self, class Visitor>
void StagePlayScene::VisitTuning(Self& self, const Visitor& v) {

	v.Section("player", [&](const auto& p) {
		p("localOffset", self.playerLocalOffset_);
		p("moveSpeed", self.playerMoveSpeed_);
		p("clipMargin", self.playerClipMargin_);
		p("smoothTime", self.playerSmoothTime_);
		p("attackMoveSpeedScale", self.attackMoveSpeedScale_);
		p("moveStateDelay", self.moveStateDelay_);
		p("moveStateLeanDeg", self.moveStateLeanDeg_);
		p.Section("look", [&](const auto& look) {
			look("environmentCoefficient", self.playerLook_.environmentCoefficient);
			look("overrideMaterial", self.playerLook_.overrideMaterial);
			look("metallic", self.playerLook_.metallic);
			look("roughness", self.playerLook_.roughness);
			look("baseGlow", self.playerLook_.baseGlow);
		});
	});
	// 敵の弾の偏差射撃の割合（値は敵の弾の側が持つ）
	v.Section("enemyShot", [&](const auto& shot) {
		float leadRate = self.GetEnemyShotLeadRate();
		shot("leadRate", leadRate);
		if constexpr (Visitor::kIsReader) {
			self.SetEnemyShotLeadRate(leadRate);
		}
	});

	// レールカメラのチューニング（speed/rotKeys）は RailStagePart 側で読み書きする（キー名は不変）。
	// RailStagePart::SaveToJson は root["camera"] を丸ごと差し替えるので、クリップ面は必ずその後に書く。
	if constexpr (Visitor::kIsReader) {
		if (self.railStage_) {
			self.railStage_->LoadFromJson(v.Json());
		}
		const JsonValue& camera = v.Json()["camera"];
		self.cameraNearClip_ = static_cast<float>(camera["nearClip"].AsDouble(self.cameraNearClip_));
		self.cameraFarClip_  = static_cast<float>(camera["farClip"].AsDouble(self.cameraFarClip_));
		if (self.stageEnv_) {
			self.stageEnv_->LoadFromJson(v.Json());
		}
	} else {
		if (self.railStage_) {
			self.railStage_->SaveToJson(v.Json());
		}
		v.Json()["camera"]["nearClip"] = static_cast<double>(self.cameraNearClip_);
		v.Json()["camera"]["farClip"]  = static_cast<double>(self.cameraFarClip_);
		if (self.stageEnv_) {
			self.stageEnv_->SaveToJson(v.Json());
		}
	}

	v.Section("skybox", [&](const auto& sky) {
		sky("tint", self.skyboxTint_);
		sky("specialDarkColor", self.specialSkyboxDarkColor_);
		sky("specialFadeIn", self.specialSkyboxFadeIn_);
		sky("specialFadeOut", self.specialSkyboxFadeOut_);
		sky("bossBlendDuration", self.bossSkyboxBlendDuration_);
		sky("defaultPath", self.defaultSkyboxPath_);
		sky("bossPath", self.bossSkyboxPath_);
	});

	v.Section("aim", [&](const auto& aim) {
		aim("planeDistance", self.aimPlaneDistance_);
		aim("smoothTime", self.aimSmoothTime_);
		aim("assistPixelScale", self.aimAssistPixelScale_);
		aim("reticleOverlapRate", self.aimReticleOverlapRate_);
		aim("convergePx", self.aimConvergePx_);
		aim("reticleOuterMinPx", self.reticleOuterMinPx_);
		aim("reticleOuterMaxPx", self.reticleOuterMaxPx_);
		aim("reticleOuterSizeMinPx", self.reticleOuterSizeMinPx_);
		aim("reticleOuterSizeMaxPx", self.reticleOuterSizeMaxPx_);
		if constexpr (!Visitor::kIsReader) {
			// レティクルがあれば、ImGui で触った今の値を書く
			if (self.reticle_) {
				aim.Json()["reticleOuterMinPx"] = static_cast<double>(self.reticle_->GetLockOnMinPxOutside());
				aim.Json()["reticleOuterMaxPx"] = static_cast<double>(self.reticle_->GetLockOnMaxPxOutside());
				aim.Json()["reticleOuterSizeMinPx"] = static_cast<double>(self.reticle_->GetOuterSizeMin());
				aim.Json()["reticleOuterSizeMaxPx"] = static_cast<double>(self.reticle_->GetOuterSizeMax());
			}
		}
	});

	v.Section("idleSway", [&](const auto& sway) {
		sway("enabled", self.idleSwayEnabled_);
		sway("rotAmp", self.idleSwayRotAmp_);
		sway("posAmp", self.idleSwayPosAmp_);
		sway("speed", self.idleSwaySpeed_);
	});

	v.Section("damage", [&](const auto& dmg) {
		dmg("invincibilityDuration", self.playerInvincibilityDuration_);
		dmg("shootLockoutDuration", self.shootLockoutDuration_);
		dmg("blinkFrequency", self.damageBlinkFrequency_);
		dmg("blinkAlpha", self.damageBlinkAlpha_);
		dmg("blinkEmissive", self.damageBlinkEmissive_);
		dmg("dodgeBlinkEmissive", self.dodgeBlinkEmissive_);
		dmg("cameraShakeIntensity", self.damageCameraShakeIntensity_);
		dmg("cameraShakeDuration", self.damageCameraShakeDuration_);
		dmg("defaultContactDamage", self.defaultContactDamage_);
	});

	v.Section("bossHpBar", [&](const auto& bar) { VisitBossHpBarTuning(self, bar); });

	v.Section("shieldGuard", [&](const auto& guard) {
		guard("angleDeg", self.shieldGuardAngleDeg_);
		guard("moveSpeedScale", self.shieldGuardMoveSpeedScale_);
	});

	v.Section("dodge", [&](const auto& dodge) {
		dodge("justWindow", self.dodgeJustWindow_);
		dodge("iframeDuration", self.dodgeIFrameDuration_);
		dodge("cooldown", self.dodgeCooldown_);
		dodge("actionLock", self.dodgeActionLock_);
		dodge("impulseX", self.dodgeImpulse_.x);
		dodge("impulseY", self.dodgeImpulse_.y);
	});

	v.Section("melee", [&](const auto& melee) {
		melee("originHeight", self.meleeOriginHeight_);
		melee("bossSizeScale", self.meleeBossSizeScale_);
		melee("hitStopPlayerScale", self.meleeHitStopPlayerScale_);
		melee("hitStopWorldScale", self.meleeHitStopWorldScale_);
		melee("hitShakePerSecond", self.meleeHitShakePerSecond_);
		melee("hitShakeTail", self.meleeHitShakeTail_);
		melee.Section("bladeTrail", [&](const auto& trail) {
			trail("lifetime", self.bladeTrailLook_.lifetime);
			trail("intensity", self.bladeTrailLook_.intensity);
			trail("alpha", self.bladeTrailLook_.alpha);
			trail("fadePower", self.bladeTrailLook_.fadePower);
			trail("edgeSharpness", self.bladeTrailLook_.edgeSharpness);
			trail("innerAlpha", self.bladeTrailLook_.innerAlpha);
			trail("minSpeed", self.bladeTrailLook_.minSpeed);
			trail("fullSpeed", self.bladeTrailLook_.fullSpeed);
			trail("bloomScale", self.bladeTrailLook_.bloomScale);
		});
		melee.Section("bladeWave", [&](const auto& wave) {
			wave("prefab", self.bladeWavePrefab_);
			wave("damageScale", self.bladeWaveDamageScale_);
			wave("speed", self.bladeWaveSpeed_);
			wave("delayAfterSwing", self.bladeWaveDelayAfterSwing_);
			wave("strongDistance", self.bladeWaveStrongDistance_);
			wave("strongDamageScale", self.bladeWaveStrongDamageScale_);
			wave("falloffMinScale", self.bladeWaveFalloffMinScale_);
			wave("strongSizeScale", self.bladeWaveStrongSizeScale_);
			wave("strongEffect", self.bladeWaveStrongEffect_);
			wave("distance", self.bladeWaveDistance_);
			wave("rail", self.bladeWaveRail_);
			wave("boss", self.bladeWaveBoss_);
		});
	});

	v.Section("justDodge", [&](const auto& jd) {
		jd("slowWorld", self.justDodgeSlowWorld_);
		jd("receiptWindow", self.justDodgeReceiptWindow_);
		jd("fadeIn", self.justDodgeFadeIn_);
		jd("fadeOut", self.justDodgeFadeOut_);
		jd("score", self.justDodgeScore_);
		jd("cloneOffset", self.jdCloneOffset_);
		jd("camPullback", self.jdCamPullback_);
		jd("camFovAdd", self.jdCamFovAdd_);
		jd("selectThreshold", self.jdSelectThreshold_);
		jd("spreadDuration", self.jdSpreadDuration_);
		jd("mergeDuration", self.jdMergeDuration_);
		jd("meleeApproachDuration", self.jdMeleeApproachDuration_);
		jd("meleeReturnDuration", self.jdMeleeReturnDuration_);
		jd("meleeApproachDist", self.jdMeleeApproachDist_);
		jd("dodgeReturnDuration", self.jdDodgeReturnDuration_);
		jd("bossFacingTurnSmooth", self.bossFacingTurnSmoothTime_);
		jd("bossWarpDelay", self.jdBossWarpDelay_);
		jd("bossCamSwingDuration", self.jdBossCamSwingDuration_);
		jd("dodgeExpandedMargin", self.jdDodgeExpandedMargin_);
		jd("meleeCamOffset", self.jdMeleeCameraOffset_);
		jd("meleeCamLookOffset", self.jdMeleeCameraLookOffset_);
		jd("clonePaths", self.jdClonePath_);
		jd("cloneColor", self.jdCloneColor_);
		jd("clonePreviewSpeed", self.jdClonePreviewSpeed_);
		jd("clonePreviewEnd", self.jdClonePreviewEnd_);
		// 見せ方の切り替え（24 番 §16）：clones＝案 A／camera＝案 B。キーが無い時は案 B（既定）
		if constexpr (Visitor::kIsReader) {
			for (float& end : self.jdClonePreviewEnd_) {
				end = Easing::Clamp01(end);
			}
			self.jdPresentation_ = (jd.Json()["presentation"].AsString(kJdPresentationCamera) == kJdPresentationClones)
				? JdPresentation::kClones : JdPresentation::kCamera;
		} else {
			jd.Json()["presentation"] = JsonValue(std::string(self.IsJdCameraPresentation() ? kJdPresentationCamera : kJdPresentationClones));
		}
		jd("meleeWorldScale", self.jdMeleeWorldScale_);
		if constexpr (Visitor::kIsReader) {
			self.jdMeleeWorldScale_ = (std::max)(0.0f, self.jdMeleeWorldScale_);
			self.jdMenu_.LoadFromJson(jd.Json()["menu"]);
			self.jdCameraPart_.LoadFromJson(jd.Json()["camera"]);
		} else {
			jd.Json()["menu"]   = self.jdMenu_.ToJson();
			jd.Json()["camera"] = self.jdCameraPart_.ToJson();
		}
	});

	v.Section("heal", [&](const auto& heal) {
		heal("amount", self.healAmount_);
		heal("smallAmount", self.healSmallAmount_);
		heal("maxStg", self.healMaxStg_);
		heal("maxBoss", self.healMaxBoss_);
	});

	v.Section("special", [&](const auto& sg) {
		sg("gaugeMaxStormLock", self.specialGaugeMaxStormLock_);
		sg("gaugeMaxShatterline", self.specialGaugeMaxShatterline_);
		sg("cooldown", self.specialCooldown_);
		int equipped = static_cast<int>(self.equippedSpecial_);
		sg("equipped", equipped);
		if constexpr (Visitor::kIsReader) {
			self.equippedSpecial_ = (equipped == 1) ? SpecialKind::kShatterline : SpecialKind::kStormLock;
			// 装備中種別の実効上限をミラー
			self.specialGaugeMax_ = self.SpecialGaugeMaxFor(self.equippedSpecial_);
			self.shatterline_.LoadTuning(sg.Json());
		} else {
			self.shatterline_.SaveTuning(sg.Json());
		}
		sg("dodgeGain", self.dodgeSpecialGaugeGain_);
		sg("meleeLateRate", self.meleeLateGaugeRate_);
		if constexpr (Visitor::kIsReader) {
			self.stormLock_.LoadTuning(sg.Json());
		} else {
			self.stormLock_.SaveTuning(sg.Json());
		}
		// 両方の必殺技で使う自機の体の中心と、体を囲む楕円
		sg("centerOffset", self.specialPlayerCenterOffset_);
		// ボス戦で浮く高さと時間
		sg("bossLiftHeight", self.specialBossLiftHeight_);
		sg("bossLiftRiseTime", self.specialBossLiftRiseTime_);
		sg("bossLiftFallTime", self.specialBossLiftFallTime_);
		sg("bodyEllipseH", self.specialBodyEllipseH_);
		sg("bodyEllipseV", self.specialBodyEllipseV_);
		// ゲージ UI
		sg.Section("bar", [&](const auto& bar) {
			bar("maxWidth", self.gaugeBarMaxWidth_);
			bar("height", self.gaugeBarHeight_);
			bar("posX", self.gaugeBarPosX_);
			bar("posY", self.gaugeBarPosY_);
			bar("bgColor", self.gaugeBarBgColor_);
			bar("fgColor", self.gaugeBarFgColor_);
			bar("fullColor", self.gaugeBarFullColor_);
		});
	});

	v.Section("hpBar", [&](const auto& hpb) {
		hpb("maxWidth", self.hpBarMaxWidth_);
		hpb("height", self.hpBarHeight_);
		hpb("lerpSpeed", self.hpBarLerpSpeed_);
		hpb("posX", self.hpBarPosX_);
		hpb("posY", self.hpBarPosY_);
	});

	v.Section("score", [&](const auto& sc) {
		sc.Section("label", [&](const auto& lb) {
			lb("scale", self.scoreLabelScale_);
			lb("offsetX", self.scoreLabelOffsetX_);
			lb("offsetY", self.scoreLabelOffsetY_);
			lb("color", self.scoreLabelColor_);
			lb("outlineThickness", self.scoreLabelOutlineThickness_);
			lb("outlineColor", self.scoreLabelOutlineColor_);
		});
		sc.Section("number", [&](const auto& nb) {
			nb("scale", self.scoreNumberScale_);
			nb("offsetX", self.scoreNumberOffsetX_);
			nb("offsetY", self.scoreNumberOffsetY_);
			nb("color", self.scoreNumberColor_);
			nb("outlineThickness", self.scoreNumberOutlineThickness_);
			nb("outlineColor", self.scoreNumberOutlineColor_);
		});
	});

	// レティクルのチャージアニメーション
	v.Section("reticle", [&](const auto& ret) {
		ret("outerChargeStartRadius", self.outerChargeStartRadius_);
		ret("outerChargeEndRadius", self.outerChargeEndRadius_);
		ret("outerChargeEasingDuration", self.outerChargeEasingDuration_);
		ret("outerRotationSpeed", self.outerRotationSpeed_);
		ret("outerRotationSpeedStage2", self.outerRotationSpeedStage2_);
	});

	// 精密射撃モード
	v.Section("precision", [&](const auto& pa) {
		pa("fovY", self.precisionFovY_);
		pa("camOffset", self.precisionCamOffset_);
		pa("fadeSpeed", self.precisionFadeSpeed_);
		pa("stickScale", self.precisionStickScale_);
		pa("vignette", self.precisionVignette_);
		pa("blurIntensity", self.precisionBlurIntensity_);
		pa("blurInnerRadius", self.precisionBlurInnerRadius_);
		pa("blurFalloff", self.precisionBlurFalloff_);
		pa("blurMaxPx", self.precisionBlurMaxPx_);
	});

	// ステージ進行ステートマシン
	v.Section("phase", [&](const auto& ph) {
		ph("seekMaxSec", self.seekMaxSec_);
		ph("landingDurationSec", self.landingDuration_);
	});

	// 部品が自分の欄を読み書きする（streaming＝11 番 L9、stageStart など＝16_StageStart.md、
	// playerDeath＝19_GameOverAndDifficulty.md §1、clearSequence＝23_StageClear.md §4 B）
	auto& root = v.Json();
	auto tuning = [&](auto* part, const char* key) {
		if (!part) {
			return;
		}
		if constexpr (Visitor::kIsReader) {
			part->LoadTuning(root[key]);
		} else {
			part->SaveTuning(root[key]);
		}
	};
	tuning(self.streaming_.get(), "streaming");
	tuning(self.stageStart_.get(), "stageStart");
	tuning(self.cloudTopIntro_.get(), "cloudTopIntro");
	tuning(self.playerWings_.get(), "playerWings");
	tuning(&self.playerThrusters_, "playerThrusters");
	tuning(self.playerDeath_.get(), "playerDeath");
	tuning(&self.clearSeq_, "clearSequence");
	// ロックオンの照準マーカーとボス戦の水は、読み込みはそれぞれの Initialize で行う
	if constexpr (!Visitor::kIsReader) {
		tuning(self.bossLockOnMarker_.get(), "bossLockOnMarker");
		tuning(self.bossWater_.get(), "bossWater");
	}
}

void StagePlayScene::LoadTuningFromJson() {
	JsonValue root;
	if (!JsonTuning::LoadFile(kStagePlayTuningPath, root)) {
		return;
	}
	VisitTuning(*this, JsonTuning::Reader(root));
}

void StagePlayScene::SaveTuningToJson() const {
	JsonValue root = JsonValue::MakeObject();
	VisitTuning(*this, JsonTuning::Writer(root));
	JsonTuning::SaveFile(kStagePlayTuningPath, root);
}

void StagePlayScene::PlayJustDodgeEffect(IImGuiEditable* targetEnemy, float duration)
{
	justDodgeActive_ = true;
	justDodgeTimer_ = 0.0f;
	justDodgeDuration_ = duration;
	justDodgeTarget_ = targetEnemy;
	justDodgeFadeOutTimer_ = -1.0f;

	// プレイヤー + 対象敵をハイライト登録
	ClearHighlights();
	if (player_) {
		AddHighlight(player_);
	}
	if (targetEnemy) {
		AddHighlight(targetEnemy);
	}

	// PostEffect の MaskedGrayscale を有効化（intensity は Update で制御）
	if (auto* pe = Game::GetPostEffect(); pe && pe->maskedGrayscale_) {
		pe->maskedGrayscale_->SetEnabled(true);
		pe->maskedGrayscale_->SetIntensity(0.0f);
		pe->maskedGrayscale_->UpdateConstantBuffer();
	}
}

void StagePlayScene::TriggerJustDodge(IImGuiEditable* attacker)
{
	// 演出：プレイヤー＋攻撃元をハイライトしてグレースケール。受付期間ぶん保持する。
	PlayJustDodgeEffect(attacker, justDodgeReceiptWindow_);
	SoundManager::GetInstance()->Play2DSound("se_just_dodge");
	// World だけスロー（Player/UI は等速）。終了は UpdateJustDodgeEffect が元に戻す。
	SetTimeScale(TimeGroup::kWorld, justDodgeSlowWorld_);
	// （ストック制廃止：左派生＝小回復・無制限、デフォルトHeal＝大回復・固定回数制に再設計）
	// スコア加点
	GetGameSession()->GetScoreManager()->AddScore(justDodgeScore_);
	// 道中の緊張度（33 番）
	pacing_.OnJustDodge();
	// ボスのスタン（30 番 §3.1.5）
	if (phase_ == Phase::kBoss && bossStage_) {
		bossStage_->AddBossStun(BossStunAction::kJustDodge);
	}
	// 機動系の飛行ユニット：ジャスト回避で必殺技ゲージを足す（20 番 §3.3）
	if (flightUnit_) {
		specialGauge_ = (std::min)(specialGaugeMax_, specialGauge_ + flightUnit_->GetJustDodgeGaugeBonus());
	}

	// 分身カウンター：4方向に分身プレビューを出し、方向入力での確定待ちに入る。
	// （上=近接強 / 右=近接弱 / 下=追加回避 / 左=回復。各アクションは Phase2 で実装）
	jdCounterTarget_        = attacker;
	jdChosen_               = CounterDir::kNone;
	justDodgeCounterActive_ = false; // 派生が確定するまでは false（無入力なら受付期限で自然終了）
	jdMerging_              = false;
	// 分身プレビューは STG／ボス戦どちらでも出す。
	// ボス戦では配置基底を地上（XZ射影）に切り替え（UpdateJustDodgeClones 内で phase 分岐）、
	// 各派生の「実効果」（近接詰め寄り／追加回避ダッシュ）は次イテレーションで実装する。
	// 現状ボス戦での選択確定は TriggerCloneCounterAction 側で「UIを閉じるだけ」に留める
	// （実効果を進行させると誰も EndJustDodgeCounterAction を呼ばずワールド停止で固まるため）。
	jdSelecting_ = true;
	// 成功の閃光・JUST・電気の音と、次の行動のひし形（両案共通。案 A は分身へ電気の線を引く）
	jdMenu_.Begin(GetInput()->GetActionMap(), !IsJdCameraPresentation());
	if (IsJdCameraPresentation()) {
		// 案 B：分身は出さず、自機がその場で構えをスローで流す。カメラは自機左／UI 中央／敵右へ回る
		StartJdStance();
		jdCameraPart_.Begin();
	} else {
		SpawnJustDodgeClones();
	}
}

// ----- 道中の緩急（33 番）の配線。中身は Pacing/PacingPart -----

void StagePlayScene::NotifyPacingKills() {
	if (!player_ || phase_ != Phase::kRail) {
		return;
	}
	const Vector3 playerPos = GameScene::GetShotAimPoint(player_);
	ForEachEnemyController([&](const EnemyController& ctrl) {
		IImGuiEditable* e = ctrl.GetEntity();
		if (!e || Gameplay::Of(e).GetTag() != EntityTag::kEnemy || !Gameplay::Of(e).GetHP().IsDead()) {
			return;
		}
		if (railStage_ && railStage_->IsObstacleWaveEntry(ctrl.GetWaveEntryIndex())) {
			return;
		}
		if (const Vector3* pos = e->GetEditableTranslate()) {
			pacing_.OnEnemyKilled(Length(Subtract(*pos, playerPos)));
		}
	});
}

TensionFrameInput StagePlayScene::GatherPacingInput() const {
	TensionFrameInput input;
	if (player_) {
		const HP& hp = Gameplay::Of(player_).GetHP();
		input.currentHP = hp.currentHP;
		input.maxHP = hp.maxHP;
	}
	if (!camera_) {
		return input;
	}
	const Frustum frustum = Frustum::FromViewProjection(camera_->GetViewProjectionMatrix());
	ForEachEnemyController([&](const EnemyController& ctrl) {
		IImGuiEditable* e = ctrl.GetEntity();
		if (!e || Gameplay::Of(e).GetTag() != EntityTag::kEnemy || Gameplay::Of(e).GetHP().IsDead()) {
			return;
		}
		if (railStage_ && railStage_->IsObstacleWaveEntry(ctrl.GetWaveEntryIndex())) {
			return;
		}
		const Vector3* pos = e->GetEditableTranslate();
		if (pos && frustum.ContainsPoint(*pos)) {
			++input.enemiesOnScreen;
		}
	});
	ForEachEnemyBullet([&](PrimitiveInstance* bullet) {
		const Vector3* pos = bullet->GetEditableTranslate();
		if (pos && frustum.ContainsPoint(*pos)) {
			++input.bulletsOnScreen;
		}
	});
	return input;
}

void StagePlayScene::UpdatePacing() {
	PacingFrame frame;
	frame.active = phase_ == Phase::kRail && railStage_ && !IsPlayerDying();
	if (frame.active) {
		frame.dt = GetScaledDeltaTime();
		frame.stageSec = railStage_->GetStageSeconds();
		frame.purity = GetGameSession()->GetEtherState()->GetDifficulty();
		frame.peakScale = GetGameSession()->GetDifficultyProfile()->GetPeakHeightScale();
		frame.tension = GatherPacingInput();
		// Director の敵＝Wave に無い敵（SpawnFreeEnemy で出した敵。エントリ番号が負）
		ForEachEnemyController([&frame](const EnemyController& ctrl) {
			IImGuiEditable* e = ctrl.GetEntity();
			if (e && ctrl.GetWaveEntryIndex() < 0 && !Gameplay::Of(e).GetHP().IsDead()) {
				++frame.directorAlive;
			}
		});
		frame.spawnFreeEnemy = [this](const std::string& prefab, const OffscreenApproachParams& params) {
			return railStage_->SpawnFreeEnemy(prefab, params) != nullptr;
		};
	}
	pacing_.Update(frame);
}

void StagePlayScene::OnImGuiPacing() {
#ifdef _DEBUG
	PacingImGuiHost host;
	host.nowSec = railStage_ ? railStage_->GetStageSeconds() : 0.0f;
	host.totalSec = seekMaxSec_;
	host.wave = railStage_ ? &railStage_->GetWave() : nullptr;
	host.peakScale = GetGameSession()->GetDifficultyProfile()->GetPeakHeightScale();
	host.seek = [this](float sec) { Seek(sec); };
	if (phase_ == Phase::kRail && railStage_) {
		host.spawnFreeEnemy = [this](const std::string& prefab, const OffscreenApproachParams& params) {
			railStage_->SpawnFreeEnemy(prefab, params);
		};
	}
	pacing_.OnImGui(host);
#endif
}

void StagePlayScene::ApplyJustDodgeCamera(const Vector3& playerWorldPos)
{
	(void)playerWorldPos; // Phase3 の端寄せ構図補正で使用予定
	// 案 B は後ろへ引かず、JustDodgeCameraPart の構図を使う
	if (!camera_ || IsJdCameraPresentation()) {
		return;
	}
	const float b = jdEffectIntensity_;
	if (b <= kVisibleEpsilon) {
		return;
	}

	// 精密カメラ適用後の現在 eye を基準に、forward 逆方向へ引く（後退＝視野が広がる）。
	// clip 判定は引き前の通常カメラで済んでいるので、本体の可動範囲は変わらない（端固まり防止）。
	const Vector3 eye = camera_->GetTranslate();
	const Matrix4x4 rot = MakeCameraRotateMatrix(camera_->GetRotate());
	const Vector3 forward = { rot.m[2][0], rot.m[2][1], rot.m[2][2] };
	camera_->SetTranslate({
		eye.x - forward.x * jdCamPullback_ * b,
		eye.y - forward.y * jdCamPullback_ * b,
		eye.z - forward.z * jdCamPullback_ * b,
	});
	camera_->SetFovY(camera_->GetFovY() + jdCamFovAdd_ * b);
	camera_->Update();
}

void StagePlayScene::ToSphericalAroundPivot(const Vector3& p, const Vector3& pivot, float& outYaw, float& outPitch, float& outRadius) const
{
	Vector3 d = Subtract(p, pivot);
	outRadius = Length(d);
	if (outRadius < kTinyEpsilon) { outYaw = 0.0f; outPitch = 0.0f; return; }
	outYaw   = std::atan2(d.x, d.z);
	outPitch = std::asin(std::clamp(d.y / outRadius, -1.0f, 1.0f));
}

Vector3 StagePlayScene::FromSphericalAroundPivot(const Vector3& pivot, float yaw, float pitch, float radius) const
{
	const float cp = std::cos(pitch);
	return {
		pivot.x + radius * std::sin(yaw) * cp,
		pivot.y + radius * std::sin(pitch),
		pivot.z + radius * std::cos(yaw) * cp,
	};
}

void StagePlayScene::ApplyJustDodgeMeleeCamera(const Vector3& playerWorldPos)
{
	if (!camera_ || !jdMeleeCameraActive_) {
		return;
	}
	// ボス戦：ワープ前（詰め寄り待機中）はまだ通常の自由/ロックオンカメラに任せる。
	// ワープした瞬間から jdBossMeleeCamActive_ が true になり、以降はこの関数が乗っ取る。
	if (phase_ == Phase::kBoss && !jdBossMeleeCamActive_) {
		return;
	}

	// プレイヤー→対象敵を forward に取って、その基底（right/up/forward）で
	// jdMeleeCameraOffset_ ぶんプレイヤーから離れた位置にカメラを置く。
	// 注視点は (player+target)/2 + jdMeleeCameraLookOffset_。
	Vector3 target = playerWorldPos;
	if (IImGuiEditable* focus = CounterFocusEntity()) {
		if (Vector3* tp = focus->GetEditableTranslate()) {
			target = *tp;
		}
	}
	// ボス戦は自機が地面から攻撃するので、高さをそろえて水平の基底で斜め上から撮る
	// （ボスの中心の高さへ向けると見上げる基底になり、ほぼ地面しか映らなかった）
	if (phase_ == Phase::kBoss) {
		target.y = playerWorldPos.y;
	}

	Vector3 fwd = Subtract(target, playerWorldPos);
	float flen = Length(fwd);
	if (flen < kTinyEpsilon) { fwd = { 0.0f, 0.0f, 1.0f }; flen = 1.0f; }
	fwd.x /= flen; fwd.y /= flen; fwd.z /= flen;

	constexpr Vector3 kWorldUp{ 0.0f, 1.0f, 0.0f };
	Vector3 rgt = Cross(kWorldUp, fwd);
	float rlen = Length(rgt);
	if (rlen < kTinyEpsilon) { rgt = { 1.0f, 0.0f, 0.0f }; rlen = 1.0f; }
	rgt.x /= rlen; rgt.y /= rlen; rgt.z /= rlen;
	Vector3 up = Cross(fwd, rgt);

	const Vector3& off = jdMeleeCameraOffset_;
	Vector3 eye{
		playerWorldPos.x + rgt.x * off.x + up.x * off.y + fwd.x * off.z,
		playerWorldPos.y + rgt.y * off.x + up.y * off.y + fwd.y * off.z,
		playerWorldPos.z + rgt.z * off.x + up.z * off.y + fwd.z * off.z,
	};

	// ボス戦：ワープ直後は対象（ボス）中心の球面座標で最短ヨーを通しながら最終フレーミングへ寄せる。
	// プレイヤーはワープ済みで player→target 方向（fwd）はもう最終値に固定されているため、
	// ここで補間するのは eye の位置だけでよい（look は下で mid ベースに計算し直され、常に対象へ収束する）。
	if (phase_ == Phase::kBoss && jdBossCamSwingDuration_ > kTinyEpsilon) {
		float targetYaw, targetPitch, targetRadius;
		ToSphericalAroundPivot(eye, target, targetYaw, targetPitch, targetRadius);

		float t = jdBossCamSwingTimer_ / jdBossCamSwingDuration_;
		if (t < 1.0f) {
			const float e = Easing::SmoothStep01(t);
			float dyaw = targetYaw - jdBossCamSwingStartYaw_;
			dyaw = WrapAngle(dyaw);
			const float yawB    = jdBossCamSwingStartYaw_    + dyaw * e;
			const float pitchB  = jdBossCamSwingStartPitch_  + (targetPitch  - jdBossCamSwingStartPitch_)  * e;
			const float radiusB = jdBossCamSwingStartRadius_ + (targetRadius - jdBossCamSwingStartRadius_) * e;
			eye = FromSphericalAroundPivot(target, yawB, pitchB, radiusB);
		}
	}

	// 注視点 = 中点 + lookOffset（基底空間で）
	Vector3 mid{
		(playerWorldPos.x + target.x) * 0.5f,
		(playerWorldPos.y + target.y) * 0.5f,
		(playerWorldPos.z + target.z) * 0.5f,
	};
	const Vector3& lo = jdMeleeCameraLookOffset_;
	Vector3 look{
		mid.x + rgt.x * lo.x + up.x * lo.y + fwd.x * lo.z,
		mid.y + rgt.y * lo.x + up.y * lo.y + fwd.y * lo.z,
		mid.z + rgt.z * lo.x + up.z * lo.y + fwd.z * lo.z,
	};

	// look ←→ eye から yaw/pitch を逆算
	Vector3 dir = Subtract(look, eye);
	float dlen = Length(dir);
	if (dlen < kTinyEpsilon) {
		return;
	}
	dir.x /= dlen; dir.y /= dlen; dir.z /= dlen;
	float yaw   = std::atan2(dir.x, dir.z);
	float pitch = -std::asin(dir.y);

	camera_->SetTranslate(eye);
	camera_->SetRotate({ pitch, yaw, 0.0f });
	camera_->Update();
}

void StagePlayScene::SpawnJustDodgeClones()
{
	ClearJustDodgeClones();
	if (!player_ || !camera_) {
		return;
	}

	// 分身は自機と同じスキン付きのモデル。方向ごとに次の行動のクリップを頭からスローで流し、序盤のコマで止める
	// （24 番 §11）。位置は UpdateJustDodgeClones が毎フレーム本体へ追従させる。
	const Vector3 ppos = player_->GetTranslate();
	jdSpreadTimer_ = 0.0f; // 中心→各方向へ分裂するアニメをやり直し
	jdClones_.assign(kJdCloneCount, nullptr); // index: 0=Up,1=Right,2=Down,3=Left
	for (int i = 0; i < kJdCloneCount; ++i) {
		// パスを「dir/file」に分割（AddDynamicObject の引数仕様）。
		// ローダ側で dir + "/" + filename を行うため、dir 末尾の '/' は付けない（二重スラッシュ防止）。
		const std::string& full = jdClonePath_[i];
		const auto slash = full.find_last_of('/');
		const std::string dir  = (slash == std::string::npos) ? std::string()  : full.substr(0, slash);
		const std::string file = (slash == std::string::npos) ? full           : full.substr(slash + 1);

		// 分身は自機と同じ新モデル（スキニング）。2026-10-19：自機を新モデルにしたのに分身が古い人型（walk.mesh）のままだった
		AnimatedObject3DInstance* clone = AddDynamicAnimated(dir, file, ppos);
		if (!clone) { // 生成失敗時は視覚なしで継続
			continue;
		}
		Gameplay::Of(clone).GetCollider().enabled = false; // 当たり判定なし
		// 次の行動のクリップを頭から流す（クリップが複数あるモデルは既定のアニメが付かないので必ず差す）。
		// UI の時間で進めるので、ワールドのスローとは別に jdClonePreviewSpeed_ だけで速さが決まる
		std::string clip;
		float clipSpeed = 1.0f;
		if (GetJdCloneClip(static_cast<CounterDir>(i + 1), clip, clipSpeed)) {
			clone->PlayAnimation(clip, 0.0f);
			clone->SetLoop(false);
			clone->SetAnimationTime(0.0f);
			clone->SetPlaybackSpeed(clipSpeed * jdClonePreviewSpeed_);
			const auto anim = AnimatedMeshCache::GetInstance()->GetAnimation(clip);
			jdCloneHoldTime_[i] = (anim ? anim->duration : 0.0f) * jdClonePreviewEnd_[i];
		} else {
			// クリップが無い時は動かさない（土台の姿勢だけ付ける）
			std::string baseClip;
			float baseSpeed = 1.0f;
			const PlayerAnimState base = (CurrentPlayerAnimMode() == PlayerAnimMode::kGround)
				? PlayerAnimState::kBossIdle : PlayerAnimState::kRailStand;
			if (playerAnim_.GetStateClip(base, baseClip, baseSpeed)) {
				clone->PlayAnimation(baseClip, 0.0f);
			}
			clone->SetLoop(false);
			clone->SetAnimationTime(0.0f);
			clone->SetPlaybackSpeed(0.0f);
			jdCloneHoldTime_[i] = 0.0f;
		}
		clone->SetTimeGroup(TimeGroup::kUI);
		// STG は自機と同じ向き（照準の向き）。ボス戦はボスの本体へ向ける
		clone->SetRotate(player_->GetRotate());
		FaceJdCloneToCounterTarget(clone);
		clone->SetScale(player_->GetScale());
		clone->SetMaterialColor(jdCloneColor_); // 半透明色（alpha<1 で半透明）
		clone->Update(0.0f); // 初フレームの CB を確定（原点描画バグ回避）
		AddHighlight(clone); // 分身はグレースケール対象外（色つきのまま）にする
		jdClones_[i] = clone;
	}

	// 中心のプレイヤーは描画しない（分身に分裂した見た目にする）。
	// ハイライトからも外す＝非描画プレイヤーのシルエットがグレースケールに残らないように。
	player_->SetVisible(false);
	RemoveHighlight(player_);
}

void StagePlayScene::ClearJustDodgeClones()
{
	for (auto* c : jdClones_) {
		if (!c) {
			continue;
		}
		RemoveHighlight(c);     // ハイライト一覧から外す（破棄前に）
		DestroyDynamicEntity(c);
	}
	jdClones_.clear();
	// 中心プレイヤーの描画を戻す
	if (player_) {
		player_->SetVisible(true);
	}
}

bool StagePlayScene::GetJdCloneClip(CounterDir dir, std::string& outPath, float& outSpeed) const
{
	// 本体が選んだ時に鳴らすのと同じクリップ（上・右＝StartChargeAttack の溜めの構え、下＝TriggerDodgeAnim、左＝回復）。
	// 下はスティックの向きがまだ決まらないので、分身の置き場所に合わせて STG は下・地上は後ろ（手前）の回避を見せる
	const bool ground = CurrentPlayerAnimMode() == PlayerAnimMode::kGround;
	switch (dir) {
		case CounterDir::kUp: {
			return meleeCombo_.GetAutoChargeHoldClip(MeleeComboPart::ChargeKind::kAfterY4, outPath, outSpeed);
		}
		case CounterDir::kRight: {
			return meleeCombo_.GetAutoChargeHoldClip(MeleeComboPart::ChargeKind::kAfterB4, outPath, outSpeed);
		}
		case CounterDir::kDown: {
			return playerAnim_.GetStateClip(ground ? PlayerAnimState::kGroundDodgeBack : PlayerAnimState::kRailDodgeDown, outPath, outSpeed);
		}
		case CounterDir::kLeft: {
			return playerAnim_.GetStateClip(PlayerAnimState::kHeal, outPath, outSpeed);
		}
		default: {
			return false;
		}
	}
}

void StagePlayScene::FaceJdCloneToCounterTarget(IImGuiEditable* clone) const
{
	if (!clone || phase_ != Phase::kBoss) {
		return;
	}
	IImGuiEditable* target = CounterFocusEntity();
	const Vector3* tp = target ? target->GetEditableTranslate() : nullptr;
	const Vector3* cp = clone->GetEditableTranslate();
	if (!tp || !cp) {
		return;
	}
	const float dx = tp->x - cp->x;
	const float dz = tp->z - cp->z;
	if (dx * dx + dz * dz <= kSquaredEpsilon) {
		return;
	}
	// 自機と同じく水平の向きだけ（pitch/roll は 0＝地上に立つ）
	clone->SetRotate({ 0.0f, std::atan2(dx, dz), 0.0f });
}

bool StagePlayScene::TrySelectCloneByAction(InputActionMap* actions, Vector2 moveDelta)
{
	if (!actions) {
		return false;
	}

	// アクションボタン→分身方向：通常移動入力(WASD/スティック)とは別系統。
	// WASD は移動・追加回避の方向指定に温存する設計。
	CounterDir dir = CounterDir::kNone;
	if      (actions->IsTriggered(static_cast<int>(Action::kMeleeStrong))) {
		dir = CounterDir::kUp;
	} else if (actions->IsTriggered(static_cast<int>(Action::kMeleeWeak))) {
		dir = CounterDir::kRight;
	} else if (actions->IsTriggered(static_cast<int>(Action::kDodge))) {
		dir = CounterDir::kDown;
	} else if (actions->IsTriggered(static_cast<int>(Action::kHeal))) {
		dir = CounterDir::kLeft;
	}

	if (dir == CounterDir::kNone) {
		return false;
	}

	TriggerCloneCounterAction(dir, moveDelta);
	return true;
}

void StagePlayScene::TriggerCloneCounterAction(CounterDir dir, Vector2 moveDelta)
{
	if (dir == CounterDir::kNone) {
		return;
	}

	bool hasClonePos = false;
	Vector3 clonePos{ 0.0f, 0.0f, 0.0f };
	const float cloneClipTime = PrepareCloneCounterAction(dir, hasClonePos, clonePos);

	// ボス戦（地上文脈）の派生。
	if (phase_ == Phase::kBoss) {
		BeginBossCounterAction(dir, moveDelta, cloneClipTime, hasClonePos, clonePos);
		return;
	}
	BeginRailCounterAction(dir, moveDelta, cloneClipTime);
}

float StagePlayScene::PrepareCloneCounterAction(CounterDir dir, bool& hasClonePos, Vector3& clonePos)
{
	// 選んだ分身の今のコマと位置を覚える（本体はその続きから・その位置で動き出す）
	float cloneClipTime = 0.0f;
	hasClonePos = false;
	clonePos = { 0.0f, 0.0f, 0.0f };
	const int chosenIndex = static_cast<int>(dir) - 1;
	if (chosenIndex >= 0 && chosenIndex < static_cast<int>(jdClones_.size()) && jdClones_[chosenIndex]) {
		const auto* chosen = static_cast<AnimatedObject3DInstance*>(jdClones_[chosenIndex]);
		cloneClipTime = chosen->GetAnimationTime();
		clonePos = chosen->GetTranslate();
		hasClonePos = true;
	}
	// 案 B：分身はいない。構えと同じ行動（上）は自機の構えの続きから、他は頭から鳴らす。位置はその場のまま
	if (IsJdCameraPresentation()) {
		cloneClipTime = (dir == CounterDir::kUp && jdStanceActive_ && player_) ? player_->GetAnimationTime() : 0.0f;
		EndJdStance();
	}
	// ひし形を閉じ（選んだ項目が光る）、案 B のカメラを戻し始める（近接は近接派生のカメラへつながる）
	jdMenu_.Close(chosenIndex);
	jdCameraPart_.Release();
	// 近接は詰め寄り・ワープの間も構えの続きを鳴らし、溜めもその分進んだ所から始める
	jdChargeStartTime_ = 0.0f;
	if (dir == CounterDir::kUp || dir == CounterDir::kRight) {
		std::string holdClip;
		float holdSpeed = 1.0f;
		if (GetJdCloneClip(dir, holdClip, holdSpeed)) {
			playerAnim_.PlayMelee(holdClip, holdSpeed, 0.0f, true, cloneClipTime);
			jdChargeStartTime_ = cloneClipTime / (std::max)(holdSpeed, kNearZero);
		}
	}

	// 全分身を破棄（選択された分身も含む）。以降は実プレイヤーモデル（AnimatedObject3D）を表示する。
	for (auto* c : jdClones_) {
		if (!c) {
			continue;
		}
		RemoveHighlight(c);
		DestroyDynamicEntity(c);
	}
	jdClones_.clear();

	// プレイヤーを再表示（SpawnJustDodgeClones で非表示にしていた）。
	if (player_) {
		player_->SetVisible(true);
		AddHighlight(player_); // ジャスト回避演出のグレースケール除外対象に戻す
	}
	// 派生を選んだら、ジャスト回避になった元の回避のアニメの続きは出さない（選ばなければ続きをそのまま鳴らす）
	StopDodgeAnim();
	return cloneClipTime;
}

void StagePlayScene::HealPlayer(int amount)
{
	if (!player_ || amount <= 0) {
		return;
	}
	// 無敵の間は RefreshPlayerHpInvincibility が HP.enabled を切っている（HP::Heal は無効だと何もしない）。
	// 回復は無敵と関係なく効かせたいので、enabled を見ずに最大 HP までで止めて足す
	HP& hp = Gameplay::Of(player_).GetHP();
	hp.currentHP = (std::min)(hp.maxHP, hp.currentHP + amount);
}

void StagePlayScene::ApplyCounterHeal(float cloneClipTime)
{
	HealPlayer(healSmallAmount_);
	SoundManager::GetInstance()->Play2DSound("se_player_heal");
	playerAnim_.Trigger(PlayerAnimState::kHeal, cloneClipTime);
}

void StagePlayScene::BeginBossCounterAction(CounterDir dir, Vector2 moveDelta, float cloneClipTime, bool hasClonePos, const Vector3& clonePos)
{
	jdChosen_            = dir;
	jdSelecting_         = false;
	jdMerging_           = false;
	jdActionPhase_       = JdActionPhase::kNone;
	jdActionPhaseTimer_  = 0.0f;
	jdMeleeCameraActive_ = false;

	// 回復・追加回避は、選んだ分身の位置（地面の上・高さは今のまま）へ本体を移してボスへ向ける
	// （近接はボスの背後へワープするので移さない）。闘技場の外は次のフレームの地上移動が中へ戻す
	if ((dir == CounterDir::kLeft || dir == CounterDir::kDown) && player_) {
		if (hasClonePos) {
			Vector3 p = player_->GetTranslate();
			p.x = clonePos.x;
			p.z = clonePos.z;
			player_->SetTranslate(p);
		}
		float yaw = bossFacingYaw_;
		if (CounterTargetYaw(yaw)) {
			bossFacingYaw_ = yaw;
			bossFacingInit_ = true;
			player_->SetRotate({ 0.0f, bossFacingYaw_, 0.0f });
		}
	}

	switch (dir) {
		case CounterDir::kLeft: {
			// 回復（小回復・無制限）。HP 操作は座標系に依存しないので STG と同一。即終了。
			ApplyCounterHeal(cloneClipTime);
			LogBuffer::GetInstance()->Add("JustDodge derive (Boss): Left(回復)", LogBuffer::Level::kInfo);
			justDodgeCounterActive_ = false;
			EndJustDodgeCounterAction();
		} break;
		case CounterDir::kDown: {
			// 追加回避：地上ダッシュ＋無敵窓＋射撃禁止＋必殺技ゲージ。即終了。
			// ダッシュ初速は groundVelocity_ に入り、justDodgeActive_ 中は移動入力がゼロ化される
			// ため、以降の指数減衰でダッシュだけが乗って自然停止する（通常回避と同じ手触り）。
			dodgeActive_          = true;
			dodgeTimer_           = 0.0f;
			dodgeCooldownTimer_   = dodgeCooldown_;
			dodgeActionLockTimer_ = dodgeActionLock_;
			if (bossStage_) {
				bossStage_->ApplyDashImpulse(moveDelta);
			}
			TriggerDodgeAnim(moveDelta, cloneClipTime);   // 新しい回避として、分身のコマの続きから
			shootLockoutTimer_ = (std::max)(shootLockoutTimer_, dodgeIFrameDuration_);
			specialGauge_ = (std::min)(specialGaugeMax_, specialGauge_ + dodgeSpecialGaugeGain_);
			LogBuffer::GetInstance()->Add("JustDodge derive (Boss): Down(追加回避)", LogBuffer::Level::kInfo);
			justDodgeCounterActive_ = false;
			EndJustDodgeCounterAction();
		} break;
		case CounterDir::kUp:
		case CounterDir::kRight: {
			// 近接（強=Up / 弱=Right）：ボスの背後へワープして攻撃し、戻らない。
			// 詰め寄り終点＝ボス中心から「ボス→プレイヤー方向の逆符号」に jdMeleeApproachDist_ 離した点
			// （STGは同符号＝手前に接近。符号を反転するだけで背後になる）。
			if (player_) {
				jdApproachWorldStart_ = player_->GetTranslate();
			}
			// 回避した攻撃の持ち主（腕・拳など）ではなくボスの本体を基準に、水平だけで決める
			// （手足の後ろや宙に出て、判定がボスに届かないことがあった）。高さは今の地面のまま。
			// 「背後」はボスの向きの後ろ（自機から見た反対側だと、突進がすれ違った後はボスの進む先になり、
			// ワープした所へ突っ込んできた）。ボスの向きが取れなければ自機から見た反対側
			jdApproachWorldGoal_ = jdApproachWorldStart_;
			ComputeBossWarpGoal(jdApproachWorldStart_, jdApproachWorldGoal_);
			// Approach はここでは「ワープ待ち」の意味で流用（jdBossWarpDelay_ 経過で
			// UpdateJustDodgeCounterAction が実際のワープ＋攻撃発生を行う）。
			jdActionPhase_       = JdActionPhase::kApproach;
			jdActionPhaseTimer_  = 0.0f;
			jdMeleeCameraActive_ = true;
			if (bossStage_) { // 残留速度が派生後に持ち越されないように
				bossStage_->StopGroundVelocity();
			}
			// 0＝世界を止める／0 より大きい＝止めずに進める（ワープ先はワープの瞬間のボスの位置で決め直す。24 番 §16.2）
			SetTimeScale(TimeGroup::kWorld, jdMeleeWorldScale_);
			justDodgeCounterActive_ = true; // UpdateJustDodgeCounterAction に進行を委ねる
			LogBuffer::GetInstance()->Add(
				std::string("JustDodge derive (Boss): ") + ((dir == CounterDir::kUp) ? "Up(近接強)" : "Right(近接弱)"),
				LogBuffer::Level::kInfo);
		} break;
		default: {
			justDodgeCounterActive_ = false;
			EndJustDodgeCounterAction();
		} break;
	}
}

void StagePlayScene::BeginRailCounterAction(CounterDir dir, Vector2 moveDelta, float cloneClipTime)
{
	// 復帰用に「派生開始時の playerInputOffset_」を保存（近接派生の元位置復帰で使う）。
	jdReturnOffset_ = playerInputOffset_;

	// プレイヤーを選択された分身位置へテレポート（視覚的に分身→プレイヤーへ切替）。案 B は分身がいないのでその場
	const int cloneIndex = static_cast<int>(dir) - kJdFirstCounterDir;
	if (!IsJdCameraPresentation() && cloneIndex >= 0 && cloneIndex < kJdCloneCount) {
		const JdCloneDirection& d = kJdCloneDirections[cloneIndex];
		playerInputOffset_.x += d.horizontal * jdCloneOffset_;
		playerInputOffset_.y += d.vertical * jdCloneOffset_;
	}

	jdChosen_               = dir;
	jdSelecting_            = false;
	jdMerging_              = false;
	justDodgeCounterActive_ = true; // 派生中は受付期限を延長＋世界スロー継続
	jdActionPhase_          = JdActionPhase::kNone;
	jdActionPhaseTimer_     = 0.0f;
	jdMeleeCameraActive_    = false;

	// 該当アクション発動
	switch (dir) {
		case CounterDir::kUp:
		case CounterDir::kRight: {
			SetupRailMeleeApproach();

			jdActionPhase_       = JdActionPhase::kApproach;
			jdActionPhaseTimer_  = 0.0f;
			jdMeleeCameraActive_ = true; // 近接派生中は専用カメラに切替

			// 近接派生中のワールド時間：0＝完全停止（敵がずれて当たらない事故を防ぐ）／0 より大きい＝止めずに進め、
			// 行き先を毎フレーム取り直す（RefreshJdMeleeGoal。24 番 §16.2）。
			// Player グループは等倍のままなので、プレイヤーの詰め寄り/攻撃は動く。
			SetTimeScale(TimeGroup::kWorld, jdMeleeWorldScale_);
		} break;

		case CounterDir::kDown: {
			// 追加回避：moveDelta(WASD/スティック)方向へダッシュ＋無敵窓開始＋許容枠拡張＋射撃禁止
			SoundManager::GetInstance()->Play2DSound("se_dodge");
			TriggerDodgeAnim(moveDelta, cloneClipTime);   // 新しい回避として、分身のコマの続きから
			dodgeActive_          = true;
			dodgeTimer_           = 0.0f;
			dodgeCooldownTimer_   = dodgeCooldown_;
			dodgeActionLockTimer_ = dodgeActionLock_;
			const float mlen = std::sqrt(moveDelta.x * moveDelta.x + moveDelta.y * moveDelta.y);
			if (mlen > kNearZero) {
				playerVelocity_.x += (moveDelta.x / mlen) * dodgeImpulse_.x;
				playerVelocity_.y += (moveDelta.y / mlen) * dodgeImpulse_.y;
			}
			// 許容枠を一時拡張。回避＋無敵が終わってから戻し補間を開始する（UpdateJustDodgeCounterAction）。
			jdDodgeMarginActive_ = true;
			jdDodgeReturning_    = false;
			jdDodgeMarginTimer_  = 0.0f;
			// 射撃禁止：ダッシュ＋追加無敵中ずっと（UpdateJustDodgeCounterAction で毎フレ上書き）
			shootLockoutTimer_ = (std::max)(shootLockoutTimer_, dodgeIFrameDuration_);
			// 必殺技ゲージ加算
			specialGauge_ = (std::min)(specialGaugeMax_, specialGauge_ + dodgeSpecialGaugeGain_);
			// Down のフェーズ：直接 Active 扱いで、終了は dodgeActive_ が落ちたら判定する
			jdActionPhase_      = JdActionPhase::kActive;
			jdActionPhaseTimer_ = 0.0f;
		} break;

		case CounterDir::kLeft: {
			// 回復（小回復・無制限）：上限チェックなし
			ApplyCounterHeal(cloneClipTime);
			// 即座に派生終了（演出はジャスト回避のフェードアウトに任せる）
			EndJustDodgeCounterAction();
		} break;

		default: break;
	}

	const char* name =
		dir == CounterDir::kUp    ? "Up(近接強)" :
		dir == CounterDir::kRight ? "Right(近接弱)" :
		dir == CounterDir::kDown  ? "Down(追加回避)" : "Left(回復)";
	LogBuffer::GetInstance()->Add(std::string("JustDodge derive: ") + name, LogBuffer::Level::kInfo);
}

void StagePlayScene::SetupRailMeleeApproach()
{
	// 近接（強=Up は Y1〜Y4 / 弱=Right は B1〜B4 の自動連撃）。
	// フロー：ワールド空間で詰め寄り(Approach) → 攻撃発生(Active=既存meleeパイプ) → 元位置へ復帰(Return)。
	// camera-local 平面（z 固定）では z 差で melee 判定が届かないので、ワールド座標で直接補間する。
	if (player_) {
		Vector3* pp = player_->GetEditableTranslate();
		jdApproachWorldStart_ = pp ? *pp : Vector3{0.0f, 0.0f, 0.0f}; // テレポート後の現位置
		// 派生終了で戻すワールド位置 = jdReturnOffset_ をワールドへ変換
		if (camera_) {
			jdReturnWorldPos_ = TransformCoordinate(
				{ playerLocalOffset_.x + jdReturnOffset_.x,
				  playerLocalOffset_.y + jdReturnOffset_.y,
				  playerLocalOffset_.z }, camera_->GetWorldMatrix());
		} else {
			jdReturnWorldPos_ = jdApproachWorldStart_;
		}
	}
	// 詰め寄り終点 = 敵から「プレイヤー方向」へ jdMeleeApproachDist_ 離した位置
	jdApproachWorldGoal_ = jdApproachWorldStart_;
	jdApproachDir_ = { 0.0f, 0.0f, 0.0f };
	if (jdCounterTarget_) {
		if (Vector3* tp = jdCounterTarget_->GetEditableTranslate()) {
			Vector3 epos = *tp;
			Vector3 d{ jdApproachWorldStart_.x - epos.x,
			           jdApproachWorldStart_.y - epos.y,
			           jdApproachWorldStart_.z - epos.z };
			float dl = Length(d);
			if (dl > kNearZero) {
				d.x /= dl;
				d.y /= dl;
				d.z /= dl;
				jdApproachDir_ = d; // 世界を止めない時は、この向きのまま行き先を毎フレーム取り直す
				jdApproachWorldGoal_ = {
					epos.x + d.x * jdMeleeApproachDist_,
					epos.y + d.y * jdMeleeApproachDist_,
					epos.z + d.z * jdMeleeApproachDist_,
				};
			}
		}
	}
}

void StagePlayScene::EndJustDodgeCounterAction()
{
	// 近接派生でワールドを停止していた場合は元のスロー値へ戻す。
	// （フェードアウト処理側で最終的に 1.0 に戻る）
	if (jdMeleeCameraActive_) {
		SetTimeScale(TimeGroup::kWorld, justDodgeSlowWorld_);
	}
	justDodgeCounterActive_ = false;
	jdActionPhase_          = JdActionPhase::kNone;
	jdActionPhaseTimer_     = 0.0f;
	jdMeleeCameraActive_    = false;
	jdBossMeleeCamActive_   = false;
	jdBossCamSwingTimer_    = 0.0f;
}

void StagePlayScene::UpdateJustDodgeCounterAction(float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateJustDodgeCounterAction");
	if (!justDodgeCounterActive_) {
		return;
	}
	jdActionPhaseTimer_ += dt;
	if (phase_ == Phase::kBoss && jdBossMeleeCamActive_) {
		jdBossCamSwingTimer_ += dt;
	}

	switch (jdChosen_) {
		case CounterDir::kUp:
		case CounterDir::kRight: {
			// Approach → Active（溜め攻撃 1 発の発生〜スキ待ち） → Return → 終了
			// ワールド位置の補間は描画直前の SetTranslate 上書きで行う（ここではフェーズ管理だけ）。
			// 4 段の自動連撃はテンポが悪いので、上＝Y4 の後・右＝B4 の後の溜め攻撃の最後の段階を溜めずにすぐ放つ
			// 世界を止めない時（meleeWorldScale > 0）は、STG の行き先・戻り先を今の敵・カメラで取り直す
			if (jdMeleeWorldScale_ > 0.0f && phase_ != Phase::kBoss) {
				RefreshJdMeleeGoal();
			}

			if (jdActionPhase_ == JdActionPhase::kApproach) {
				// ボスはここを「ワープ待ち」として使う（詰め寄りダッシュの移動補間はしない）。
				const float waitDur = (phase_ == Phase::kBoss) ? jdBossWarpDelay_ : jdMeleeApproachDuration_;
				if (jdActionPhaseTimer_ >= waitDur) {
					if (phase_ == Phase::kBoss && player_) {
						// 世界を止めない時は、ボスが動いているのでワープ先をこの瞬間のボスの位置で決め直す
						if (jdMeleeWorldScale_ > 0.0f) {
							ComputeBossWarpGoal(player_->GetTranslate(), jdApproachWorldGoal_);
						}
						// ワープ実行：位置は瞬間移動、カメラはここから最短経路で寄せ始める
						// （直前のカメラ実位置をスイング開始状態として採取）。
						// カメラを寄せる中心は ApplyJustDodgeMeleeCamera と同じ（ボスの本体・自機の高さ）
						Vector3 targetPos{ 0.0f, 0.0f, 0.0f };
						if (IImGuiEditable* focus = CounterFocusEntity()) {
							if (Vector3* tp = focus->GetEditableTranslate()) {
								targetPos = *tp;
							}
						}
						targetPos.y = jdApproachWorldGoal_.y;
						if (camera_) {
							ToSphericalAroundPivot(camera_->GetTranslate(), targetPos,
								jdBossCamSwingStartYaw_, jdBossCamSwingStartPitch_, jdBossCamSwingStartRadius_);
						}
						jdBossCamSwingTimer_  = 0.0f;
						jdBossMeleeCamActive_ = true;
						player_->SetTranslate(jdApproachWorldGoal_);
					}
					// 分身が溜めていた分と、詰め寄り・ワープの間に構えを鳴らしていた分だけ進んだ所から溜めを続ける
					meleeCombo_.StartChargeAttack(jdChosen_ == CounterDir::kUp
						? MeleeComboPart::ChargeKind::kAfterY4 : MeleeComboPart::ChargeKind::kAfterB4,
						MeleeChargeSet::kLevelCount, jdChargeStartTime_ + jdActionPhaseTimer_);
					jdActionPhase_      = JdActionPhase::kActive;
					jdActionPhaseTimer_ = 0.0f;
				}
			} else if (jdActionPhase_ == JdActionPhase::kActive) {
				// 技のクリップが待機の姿勢へ戻り始めたら（無ければスキが明けたら）時間停止を終えて通常の画面へ戻す
				if (!meleeCombo_.IsLocked() || meleeCombo_.IsReturningToPose()) {
					if (phase_ == Phase::kBoss) {
						// 戻らない：攻撃した場所（ボス背後）にそのまま留まる。
						// 通常カメラ（BossStagePart::UpdateCamera）へ制御を戻す前に、乗っ取っていた
						// 近接カメラの最終角度を camYaw_/camPitch_ へ同期しておく（古い角度への瞬間戻り防止）。
						meleeCombo_.ResetCombo();
						if (bossStage_) {
							bossStage_->SyncYawPitchFromCamera();
						}
						EndJustDodgeCounterAction();
					} else {
						jdActionPhase_      = JdActionPhase::kReturn;
						jdActionPhaseTimer_ = 0.0f;
					}
				}
			} else if (jdActionPhase_ == JdActionPhase::kReturn) {
				// STG専用（Bossはこのフェーズに来ない＝戻らない設計）。
				if (jdActionPhaseTimer_ >= jdMeleeReturnDuration_) {
					playerInputOffset_ = jdReturnOffset_;
					playerVelocity_    = { 0.0f, 0.0f };
					meleeCombo_.ResetCombo(); // 連撃終了でコンボ状態リセット
					EndJustDodgeCounterAction();
				}
			}
		} break;

		case CounterDir::kDown: {
			// 回避が落ちる（dodgeActive_=false）まで Active 継続。
			// ダッシュ＋追加無敵中は射撃禁止を上書きし続ける（既存shootLockoutTimer_を流用）。
			if (dodgeActive_) {
				shootLockoutTimer_ = (std::max)(shootLockoutTimer_, kDodgeShootLockoutSeconds);
			} else {
				// 回避＋追加無敵終了 → 戻り開始フラグだけ立てる。
				// 押し戻し＆終了判定はメイン Update 側のコライダー 8 角チェックで行う
				// （ここで中心 NDC ベースに終了すると collider 端がはみ出したまま次フレで固まる）。
				if (!jdDodgeReturning_) {
					jdDodgeReturning_        = true;
					jdDodgeMarginTimer_      = 0.0f;
					jdDodgeReturnFromOffset_ = playerInputOffset_;
				}
				jdDodgeMarginTimer_ += dt;
			}
		} break;

		default: break;
	}
}

void StagePlayScene::UpdateJustDodgeClones(InputActionMap* actions, Vector2 moveDelta, float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateJustDodgeClones");
	if (!jdSelecting_ && !jdMerging_) {
		return;
	}
	if (!player_ || !camera_) {
		return;
	}

	// spread: 0=中心, 1=各方向に最大展開。分裂は ease-out で広がり、集合は中心へ戻る。
	float spread;
	if (jdMerging_) {
		jdMergeTimer_ += dt;
		float mt = (jdMergeDuration_ > kTinyEpsilon) ? (jdMergeTimer_ / jdMergeDuration_) : 1.0f;
		if (mt > 1.0f) {
			mt = 1.0f;
		}
		spread = 1.0f - mt * mt * mt; // 1→0（中心へ吸い込まれる）
	} else {
		jdSpreadTimer_ += dt;
		float st = (jdSpreadDuration_ > kTinyEpsilon) ? (jdSpreadTimer_ / jdSpreadDuration_) : 1.0f;
		if (st > 1.0f) {
			st = 1.0f;
		}
		spread = 1.0f - (1.0f - st) * (1.0f - st) * (1.0f - st); // EaseOutCubic 0→1
	}

	// 分身位置 = 本体位置 ± 基底 × オフセット × spread（ダッシュ滑り中も本体に追従）。
	// STG：カメラ視点平面（right/up）でダイヤモンド配置。
	// ボス戦：地上（XZ射影）基底で地面と平行なリング配置＝奥=Up/手前=Down/右=Right/左=Left。
	//         ピッチを振っても傾かず床にめり込まない（ヨーのみ追従）。
	const Vector3 ppos = player_->GetTranslate();
	Vector3 axisH; // Up/Down に使う軸（STG=カメラ上, ボス=地上forward）
	Vector3 axisV; // Right/Left に使う軸（STG=カメラ右, ボス=地上right）
	if (phase_ == Phase::kBoss && bossStage_) {
		Vector3 gfwd, gright;
		bossStage_->ComputeGroundBasis(gfwd, gright);
		axisH = gfwd;
		axisV = gright;
	} else {
		const Matrix4x4 rot = MakeCameraRotateMatrix(camera_->GetRotate());
		axisV = { rot.m[0][0], rot.m[0][1], rot.m[0][2] }; // カメラ右
		axisH = { rot.m[1][0], rot.m[1][1], rot.m[1][2] }; // カメラ上
	}
	const float o = jdCloneOffset_ * spread;
	for (int i = 0; i < static_cast<int>(jdClones_.size()) && i < kJdCloneCount; ++i) {
		if (!jdClones_[i]) {
			continue;
		}
		if (Vector3* t = jdClones_[i]->GetEditableTranslate()) {
			const float v = kJdCloneDirections[i].vertical * o;
			const float h = kJdCloneDirections[i].horizontal * o;
			t->x = ppos.x + axisH.x * v + axisV.x * h;
			t->y = ppos.y + axisH.y * v + axisV.y * h;
			t->z = ppos.z + axisH.z * v + axisV.z * h;
		}
		// ImGui で色を編集中でもライブ反映するため毎フレーム適用（clones は AnimatedObject3DInstance）
		auto* anim = static_cast<AnimatedObject3DInstance*>(jdClones_[i]);
		anim->SetMaterialColor(jdCloneColor_);
		// 序盤のコマまで来たらそこで止める
		if (anim->GetAnimationTime() >= jdCloneHoldTime_[i]) {
			anim->SetAnimationTime(jdCloneHoldTime_[i]);
			anim->SetPlaybackSpeed(0.0f);
		}
		FaceJdCloneToCounterTarget(jdClones_[i]);
	}

	// 集合アニメ完了 → 分身を消してプレイヤーを戻す
	if (jdMerging_ && jdMergeTimer_ >= jdMergeDuration_) {
		ClearJustDodgeClones();
		jdMerging_ = false;
		return;
	}

	// 案 B：自機の構えを止めるコマで止める
	UpdateJdStance();

	// 選択中のみアクションボタンで方向確定（MeleeStrong=Up / MeleeWeak=Right / Dodge=Down / Heal=Left）
	if (jdSelecting_) {
		TrySelectCloneByAction(actions, moveDelta);
	}
}

void StagePlayScene::StartJdStance()
{
	jdStanceActive_ = false;
	if (!player_) {
		return;
	}
	// 上の分身と同じ構え（Y4 の後の溜めの構え）を、分身と同じ速さ・同じ止めるコマで流す
	std::string clip;
	float speed = 1.0f;
	if (!GetJdCloneClip(CounterDir::kUp, clip, speed)) {
		return;
	}
	StopDodgeAnim();
	playerAnim_.PlayMelee(clip, speed * jdClonePreviewSpeed_, kJdStanceFade, false);
	const auto anim = AnimatedMeshCache::GetInstance()->GetAnimation(clip);
	jdStanceHoldTime_ = (anim ? anim->duration : 0.0f) * jdClonePreviewEnd_[0];
	jdStanceActive_ = true;
}

void StagePlayScene::UpdateJdStance()
{
	if (!jdStanceActive_ || !player_) {
		return;
	}
	if (player_->GetAnimationTime() >= jdStanceHoldTime_) {
		player_->SetAnimationTime(jdStanceHoldTime_);
		player_->SetPlaybackSpeed(0.0f);
	}
}

void StagePlayScene::EndJdStance()
{
	if (!jdStanceActive_) {
		return;
	}
	jdStanceActive_ = false;
	playerAnim_.EndMelee();
}

bool StagePlayScene::ComputeBossWarpGoal(const Vector3& from, Vector3& outGoal) const
{
	// 回避した攻撃の持ち主（腕・拳など）ではなくボスの本体を基準に、水平だけで決める
	// （手足の後ろや宙に出て、判定がボスに届かないことがあった）。高さは今の地面のまま。
	// 「背後」はボスの向きの後ろ（自機から見た反対側だと、突進がすれ違った後はボスの進む先になり、
	// ワープした所へ突っ込んできた）。ボスの向きが取れなければ自機から見た反対側
	IImGuiEditable* center = CounterFocusEntity();
	const Vector3* tp = center ? center->GetEditableTranslate() : nullptr;
	if (!tp) {
		return false;
	}
	float dx = from.x - tp->x;
	float dz = from.z - tp->z;
	if (const Vector3* br = center->GetEditableRotate()) {
		dx = std::sin(br->y);
		dz = std::cos(br->y);
	}
	const float dl = std::sqrt(dx * dx + dz * dz);
	if (dl <= kNearZero) {
		return false;
	}
	dx /= dl;
	dz /= dl;
	outGoal = { tp->x - dx * jdMeleeApproachDist_, from.y, tp->z - dz * jdMeleeApproachDist_ };
	return true;
}

void StagePlayScene::RefreshJdMeleeGoal()
{
	// 詰め寄り・攻撃中：敵の今の位置から、最初に決めた向きへ jdMeleeApproachDist_ 離した所
	const bool towardEnemy = jdActionPhase_ == JdActionPhase::kApproach || jdActionPhase_ == JdActionPhase::kActive;
	const float dirLenSq = LengthSquared(jdApproachDir_);
	if (towardEnemy && dirLenSq > kSquaredEpsilon && jdCounterTarget_ && IsSpecialTargetAlive(jdCounterTarget_)) {
		if (const Vector3* tp = jdCounterTarget_->GetEditableTranslate()) {
			jdApproachWorldGoal_ = {
				tp->x + jdApproachDir_.x * jdMeleeApproachDist_,
				tp->y + jdApproachDir_.y * jdMeleeApproachDist_,
				tp->z + jdApproachDir_.z * jdMeleeApproachDist_,
			};
		}
	}
	// 戻り先：レールのカメラが進んでいるので、派生前の画面上の位置を今のカメラで置き直す
	if (camera_) {
		jdReturnWorldPos_ = TransformCoordinate(
			{ playerLocalOffset_.x + jdReturnOffset_.x,
			  playerLocalOffset_.y + jdReturnOffset_.y,
			  playerLocalOffset_.z }, camera_->GetWorldMatrix());
	}
}

void StagePlayScene::UpdateJustDodgeMenu(InputActionMap* actions, float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateJustDodgeMenu");
	jdCameraPart_.Update(dt);
	// 受付の残り（選んだ後・時間切れの後はひし形が閉じていくだけ）
	const float remain = (justDodgeActive_ && jdSelecting_ && justDodgeReceiptWindow_ > kTinyEpsilon)
		? 1.0f - justDodgeTimer_ / justDodgeReceiptWindow_ : 0.0f;

	// ひし形の中心：案 A は自機の元の位置（分身の真ん中）、案 B は画面の中央寄り
	Vector2 center = jdMenu_.GetScreenCenter();
	const Vector3 bodyOffset = player_ ? Gameplay::Of(player_).GetCollider().offset : Vector3{ 0.0f, 0.0f, 0.0f };
	if (!IsJdCameraPresentation() && player_ && camera_) {
		const Vector3 p = player_->GetTranslate();
		Vector2 px;
		if (JustDodgeMenuPart::ProjectToScreen(Add(p, bodyOffset), camera_.get(), px)) {
			center = px;
		}
	}
	jdMenu_.SetCenter(center);
	// 電気の線の行き先：各分身の胸のあたり（案 A だけ。分身がいなければ引かない）
	for (int i = 0; i < JustDodgeMenuPart::kItemCount; ++i) {
		const bool hasClone = i < static_cast<int>(jdClones_.size()) && jdClones_[i] && camera_;
		Vector2 px;
		if (hasClone) {
			const Vector3* cp = jdClones_[i]->GetEditableTranslate();
			if (cp && JustDodgeMenuPart::ProjectToScreen({ cp->x + bodyOffset.x, cp->y + bodyOffset.y, cp->z + bodyOffset.z }, camera_.get(), px)) {
				jdMenu_.SetCloneTarget(i, &px);
				continue;
			}
		}
		jdMenu_.SetCloneTarget(i, nullptr);
	}
	jdMenu_.Update(dt, actions, remain);
}

void StagePlayScene::ApplyJustDodgeCameraB(const Vector3& playerWorldPos)
{
	if (!camera_ || !jdCameraPart_.IsActive()) {
		return;
	}
	// 右に置く相手：STG＝回避した攻撃の持ち主、ボス戦＝ボスの本体（消えていたらカメラの前の遠く）
	IImGuiEditable* focus = CounterFocusEntity();
	if (focus && phase_ != Phase::kBoss && !IsSpecialTargetAlive(focus)) {
		focus = nullptr;
	}
	const Vector3* tp = focus ? focus->GetEditableTranslate() : nullptr;
	jdCameraPart_.Apply(camera_.get(), playerWorldPos, tp, phase_ == Phase::kBoss);
}

void StagePlayScene::UpdateDodge(InputActionMap* actions, Vector2 moveDelta, float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateDodge");
	// クールダウン・行動ロックを実時間で減衰
	if (dodgeCooldownTimer_ > 0.0f) {
		dodgeCooldownTimer_   -= dt;
	}
	if (dodgeActionLockTimer_ > 0.0f) {
		dodgeActionLockTimer_ -= dt;
	}

	// 回避無敵の経過。dodgeIFrameDuration_ を超えたら無敵終了。
	if (dodgeActive_) {
		dodgeTimer_ += dt;
		if (dodgeTimer_ > dodgeIFrameDuration_) {
			dodgeActive_ = false;
		}
	}

	// 入力で回避開始（行動ロック中・CD中・ジャスト回避演出中は不可）
	if (actions && actions->IsTriggered(static_cast<int>(Action::kDodge))
		&& !IsActionLocked() && dodgeCooldownTimer_ <= 0.0f && !justDodgeActive_) {
		SoundManager::GetInstance()->Play2DSound("se_dodge");
		TriggerDodgeAnim(moveDelta);
		dodgeActive_          = true;
		dodgeTimer_           = 0.0f;
		dodgeCooldownTimer_   = dodgeCooldown_;
		dodgeActionLockTimer_ = dodgeActionLock_;

		// 移動入力方向へダッシュ（入力なしはその場）。
		// ボス戦は地上速度（BossStagePart::groundVelocity_）へダッシュ初速を入れる
		// ＝camera-local の playerVelocity_ は地上移動に反映されないため。
		// STG は playerVelocity_ に初速インパルスを足す（以降の移動クリップで画面外に出ない）。
		if (phase_ == Phase::kBoss && bossStage_) {
			bossStage_->ApplyDashImpulse(moveDelta);
		} else {
			const float mlen = std::sqrt(moveDelta.x * moveDelta.x + moveDelta.y * moveDelta.y);
			if (mlen > kNearZero) {
				playerVelocity_.x += (moveDelta.x / mlen) * dodgeImpulse_.x;
				playerVelocity_.y += (moveDelta.y / mlen) * dodgeImpulse_.y;
			}
		}
	}
}

void StagePlayScene::ResetDodgeState()
{
	dodgeActive_          = false;
	dodgeTimer_           = 0.0f;
	dodgeCooldownTimer_   = 0.0f;
	dodgeActionLockTimer_ = 0.0f;
	wasInvincible_        = false;
	playerInvincibilityTimer_ = -kInvincibilityResetTimer;

	// 近接派生の詰め寄り・ワープ待ちで構えを鳴らしたまま止めた時は、近接の姿勢を戻す
	if (justDodgeCounterActive_ && jdActionPhase_ == JdActionPhase::kApproach) {
		playerAnim_.EndMelee();
	}
	jdChargeStartTime_ = 0.0f;
	// 止めていた時間も戻す（シーク・リトライの後に止まったままにならないように）
	ClearHitStop();
	// 分身まわりは状態に関わらず確実に掃除
	jdSelecting_       = false;
	jdMerging_         = false;
	jdMergeTimer_      = 0.0f;
	jdChosen_          = CounterDir::kNone;
	jdCounterTarget_   = nullptr;
	jdEffectIntensity_ = 0.0f;
	jdActionPhase_     = JdActionPhase::kNone;
	jdActionPhaseTimer_ = 0.0f;
	jdMeleeCameraActive_ = false;
	jdBossMeleeCamActive_ = false;
	jdBossCamSwingTimer_  = 0.0f;
	jdDodgeMarginActive_ = false;
	jdDodgeReturning_    = false;
	jdDodgeMarginTimer_  = 0.0f;
	ClearJustDodgeClones();
	// ジャスト回避の UI・案 B のカメラと構え（24 番 §16）
	jdMenu_.Reset();
	jdCameraPart_.Reset();
	EndJdStance();

	if (justDodgeActive_) {
		justDodgeActive_        = false;
		justDodgeTimer_         = 0.0f;
		justDodgeFadeOutTimer_  = -1.0f;
		justDodgeCounterActive_ = false;
		justDodgeTarget_        = nullptr;
		ClearHighlights();
		SetTimeScale(TimeGroup::kWorld, 1.0f);
		if (auto* pe = Game::GetPostEffect(); pe && pe->maskedGrayscale_) {
			pe->maskedGrayscale_->SetEnabled(false);
			pe->maskedGrayscale_->SetIntensity(1.0f);
			pe->maskedGrayscale_->UpdateConstantBuffer();
		}
	}
}

void StagePlayScene::UpdateHeal(InputActionMap* actions)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateHeal");
	if (!actions || !player_) {
		return;
	}
	// ジャスト回避演出中は通常Healを発動しない（左派生で消費される＝同フレ二重消費を防ぐ）
	if (justDodgeActive_) {
		return;
	}
	if (!actions->IsTriggered(static_cast<int>(Action::kHeal))) {
		return;
	}

	// デフォルトHeal = 大回復・固定回数制（STG/ボスで別カウント）。ストック制は廃止。
	const bool isBoss = (phase_ == Phase::kBoss);
	int&      used = isBoss ? healUsedBoss_ : healUsedStg_;
	const int cap  = isBoss ? healMaxBoss_  : healMaxStg_;
	if (used >= cap) {
		return;
	}

	HealPlayer(healAmount_);
	SoundManager::GetInstance()->Play2DSound("se_player_heal");
	++used;
	playerAnim_.Trigger(PlayerAnimState::kHeal);
}

void StagePlayScene::ComputeAimBasis(Vector3& right, Vector3& up, Vector3& forward) const
{
	// 前 = 自機 → firingTarget。
	// 近接派生中（Up/Right）は firingTarget ではなく対象敵を直接向く（melee 判定オフセットも敵方向に展開される）。
	Vector3 fwd{ 0.0f, 0.0f, 1.0f };
	if (player_) {
		const Vector3 ppos = player_->GetTranslate();
		Vector3 tgt = firingTarget_;
		if (jdMeleeCameraActive_ && jdCounterTarget_) {
			if (Vector3* tp = jdCounterTarget_->GetEditableTranslate()) {
				tgt = *tp;
			}
		}
		fwd = Subtract(tgt, ppos);
	}
	float flen = Length(fwd);
	if (flen < kBasisEpsilon) { fwd = { 0.0f, 0.0f, 1.0f }; flen = 1.0f; }
	fwd.x /= flen; fwd.y /= flen; fwd.z /= flen;

	// 右 = kWorldUp × 前
	constexpr Vector3 kWorldUp{ 0.0f, 1.0f, 0.0f };
	Vector3 rgt = Cross(kWorldUp, fwd);
	float rlen = Length(rgt);
	if (rlen < kBasisEpsilon) { rgt = { 1.0f, 0.0f, 0.0f }; rlen = 1.0f; } // 前が真上/真下のときの保険
	rgt.x /= rlen; rgt.y /= rlen; rgt.z /= rlen;

	// 上 = 前 × 右
	up = Cross(fwd, rgt);
	forward = fwd;
	right = rgt;
}

void StagePlayScene::SpawnComboMelee(const std::string& prefab, float damageScale, float rehitInterval, float durationScale, int maxHits)
{
	if (!player_) {
		return;
	}
	// 振りの音は MeleeComboPart が鳴らす（Y の 1 段目だけ盾の音にするため）
	// 向きは技が始まった時に決めた物（OnComboAttackStarted）。2 回目以降の判定も同じ向きに出る
	const Vector3& right = meleeBasisRight_;
	const Vector3& up = meleeBasisUp_;
	const Vector3& forward = meleeBasisForward_;
	// 技の威力＝攻撃力 × damageScale（当たった時の本あて/持続あての倍率はプレハブ側で掛かる）
	const int baseAtk = ScaledPlayerAttack();
	const int atk = baseAtk > 0
		? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(baseAtk) * damageScale)))
		: 0;
	// プレイヤー原点は足元なので、判定を world-up に meleeOriginHeight_ 持ち上げて体の中心から出す。
	// サイズは STG=プレハブ基準(1.0)、ボス戦は当てやすすぎるので meleeBossSizeScale_ で縮小。
	const float meleeSize = (phase_ == Phase::kBoss) ? meleeBossSizeScale_ : 1.0f;
	SpawnPlayerMelee(player_, right, up, forward, prefab, atk,
		{ 0.0f, meleeOriginHeight_, 0.0f }, meleeSize, rehitInterval, durationScale, maxHits);
	// 刃に判定を付けた振りは、飛ぶビームの刃も撃つ（全方位の回転・溜めの放出・突進は振りではないので撃たない）。
	// 撃つのは振り切った（判定が消えた）後。近くの敵には刃のとどめが先に入り、吹っ飛ばし（31 番 §3）が起きる
	const PrefabDef* meleeDef = PrefabManager::GetInstance()->Find(prefab);
	const bool waveEnabled = (phase_ == Phase::kBoss) ? bladeWaveBoss_ : bladeWaveRail_;
	if (meleeDef && meleeDef->hasMelee && meleeDef->meleeFollowBlade && waveEnabled) {
		PendingBladeWave wave;
		wave.wait = meleeDef->meleeActiveDuration * durationScale + bladeWaveDelayAfterSwing_;
		wave.attackPower = atk;
		wave.blowAway = meleeCombo_.GetCurrentBlowAway();
		pendingBladeWaves_.push_back(wave);
	}
}

void StagePlayScene::UpdatePendingBladeWaves(float dt)
{
	for (auto it = pendingBladeWaves_.begin(); it != pendingBladeWaves_.end();) {
		it->wait -= dt;
		if (it->wait > 0.0f) {
			++it;
			continue;
		}
		// 撃つ所と向きは、撃つ時の刃とレティクルで決める（レールで進んでも置いていかれない）
		FireBladeWave(it->attackPower, it->blowAway);
		it = pendingBladeWaves_.erase(it);
	}
	UpdateBladeWaves();
}

float StagePlayScene::BladeWaveTraveled(PrimitiveInstance* bullet, const BladeWaveRuntime& wave) const
{
	const Vector3* p = bullet ? bullet->GetEditableTranslate() : nullptr;
	return p ? Length(Subtract(*p, wave.origin)) : 0.0f;
}

void StagePlayScene::EndBladeWaveStrong(PrimitiveInstance* bullet, BladeWaveRuntime& wave)
{
	wave.strong = false;
	if (wave.effectHandle != 0) {
		EffectManager::GetInstance()->Stop(wave.effectHandle);
		wave.effectHandle = 0;
	}
	if (bullet) {
		if (const PrefabDef* def = PrefabManager::GetInstance()->Find(bladeWavePrefab_)) {
			bullet->SetScale(def->defaultScale);
		}
	}
}

void StagePlayScene::UpdateBladeWaves()
{
	EffectManager* em = EffectManager::GetInstance();
	for (auto it = bladeWaves_.begin(); it != bladeWaves_.end();) {
		PrimitiveInstance* bullet = it->first;
		BladeWaveRuntime& wave = it->second;
		// 弾が消えた（当たって消えた・届く距離を飛びきった）。同じアドレスに別の弾が出た時も忘れる
		if (!IsSpecialTargetAlive(bullet) || Gameplay::Of(bullet).GetPrefabName() != bladeWavePrefab_) {
			if (wave.effectHandle != 0) {
				em->Stop(wave.effectHandle);
			}
			it = bladeWaves_.erase(it);
			continue;
		}
		if (wave.strong) {
			if (BladeWaveTraveled(bullet, wave) > bladeWaveStrongDistance_) {
				EndBladeWaveStrong(bullet, wave);
			} else if (wave.effectHandle != 0) {
				if (!em->IsAlive(wave.effectHandle)) {
					wave.effectHandle = 0;
				} else if (const Vector3* p = bullet->GetEditableTranslate()) {
					em->SetPosition(wave.effectHandle, *p);
				}
			}
		}
		++it;
	}
}

int StagePlayScene::AdjustPlayerBulletDamage(PrimitiveInstance* bullet, IImGuiEditable* target, int damage)
{
	(void)target;
	auto found = bladeWaves_.find(bullet);
	if (found == bladeWaves_.end() || damage <= 0) {
		return damage;
	}
	// 強い範囲は上げる。その後は届く距離の端へ向けて falloffMinScale まで下げていく
	const float traveled = BladeWaveTraveled(bullet, found->second);
	float scale = bladeWaveStrongDamageScale_;
	if (traveled > bladeWaveStrongDistance_) {
		const float span = (std::max)(bladeWaveDistance_ - bladeWaveStrongDistance_, kNearZero);
		const float t = std::clamp((traveled - bladeWaveStrongDistance_) / span, 0.0f, 1.0f);
		scale = Lerp(1.0f, bladeWaveFalloffMinScale_, t);
	}
	return (std::max)(1, static_cast<int>(std::lround(static_cast<float>(damage) * scale)));
}

void StagePlayScene::OnPlayerBulletHit(PrimitiveInstance* bullet, IImGuiEditable* target)
{
	auto found = bladeWaves_.find(bullet);
	if (found == bladeWaves_.end() || !launchedEnemy_ || !target) {
		return;
	}
	const BladeWaveRuntime& wave = found->second;
	if (wave.blowAway <= 0.0f || BladeWaveTraveled(bullet, wave) > bladeWaveStrongDistance_) {
		return;
	}
	// 強い範囲のとどめだけ吹っ飛ばす（倒れていない相手は RequestLaunch が断る）
	IImGuiEditable* root = Gameplay::DamageRootOf(target);
	if (Gameplay::Of(root).GetHP().IsDead()) {
		launchedEnemy_->RequestLaunch(root, wave.blowAway, wave.attackPower);
	}
}

float StagePlayScene::OnPlayerBulletSweep(const Vector3& from, const Vector3& to, float radius, int damage, bool penetrate, bool blade)
{
	if (!enemyBall_ || !enemyBarrier_) {
		return -1.0f;
	}
	float barrierRatio = 0.0f;
	const bool touchesBarrier = enemyBarrier_->FindBlock(from, to, radius, &barrierRatio);
	// 貫通射撃だけがバリアを通る（飛ぶ斬撃は貫通弾だが近接なので止まる）
	const bool stopsAtBarrier = touchesBarrier && (!penetrate || blade);
	if (blade) {
		// 飛ぶ斬撃は爆弾を素通りする（打ち返した近接の後に出るので、当てると残りの爆弾まで壊してしまう）
	} else if (penetrate) {
		enemyBall_->ShootAllOnSegment(from, stopsAtBarrier ? Lerp(from, to, barrierRatio) : to, radius, damage);
	} else {
		// 普通の弾は手前の 1 つに当たって消える
		float bombRatio = 0.0f;
		const EnemyBallPart::BallId bomb = enemyBall_->FindShootableOnSegment(from, to, radius, bombRatio);
		if (bomb != EnemyBallPart::kInvalidBall && (!touchesBarrier || bombRatio <= barrierRatio)) {
			enemyBall_->Shoot(bomb, damage);
			return bombRatio;
		}
	}
	if (touchesBarrier) {
		enemyBarrier_->HitOnSegment(from, to, radius, damage, blade ? EnemyBarrierPart::HitKind::kMelee : EnemyBarrierPart::HitKind::kShot);
	}
	return stopsAtBarrier ? barrierRatio : -1.0f;
}

bool StagePlayScene::ShouldPlayDeathSound(IImGuiEditable* dead) const
{
	return !(launchedEnemy_ && launchedEnemy_->IsLaunchSource(dead));
}

void StagePlayScene::LaunchComboProjectile(const MeleeLaunch& launch, float damageScale)
{
	if (!player_ || launch.type == MeleeLaunchType::kNone) {
		return;
	}
	PendingMeleeLaunch l;
	l.launch = launch;
	const int baseAtk = ScaledPlayerAttack();
	l.attackPower = baseAtk > 0
		? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(baseAtk) * damageScale * launch.damageScale)))
		: 0;
	AimMeleeLaunch(l);
	// 溜め：放つ所の少し前に溜めのエフェクト（UpdateMeleeLaunches が自機に付けていく）
	if (!launch.chargeEffect.empty()) {
		l.chargeHandle = EffectManager::GetInstance()->Play(launch.chargeEffect, MeleeLaunchFront(l));
		EffectManager::GetInstance()->SetRotation(l.chargeHandle, DirectionToEuler(l.dir));
	}
	if (launch.delay <= 0.0f) {
		FireMeleeLaunch(l);
	}
	// 飛ぶ斬撃は放ったら弾に任せる。待ち・ビーム・溜めのエフェクトがある物は付けていくので覚えておく
	if (!l.fired || l.beamId != PlayerBeamPart::kInvalidBeam || l.chargeHandle != 0) {
		meleeLaunches_.push_back(l);
	}
}

void StagePlayScene::AimMeleeLaunch(PendingMeleeLaunch& l) const
{
	// 放つ所は刃の根元（刃が無い武器は銃口）、向きはレティクルへ（射撃と同じ）、三日月の幅は刃の向き
	Vector3 root = PlayerShotOrigin();
	Vector3 tip = root;
	if (GetMeleeBladeSegment(0.0f, 0.0f, root, tip)) {
		l.span = Subtract(tip, root);
	} else {
		l.span = meleeBasisRight_;
	}
	l.origin = root;
	Vector3 dir = Subtract(firingTarget_, root);
	const float len = Length(dir);
	l.dir = (len > kNearZero) ? Vector3{ dir.x / len, dir.y / len, dir.z / len } : meleeBasisForward_;
}

Vector3 StagePlayScene::MeleeLaunchFront(const PendingMeleeLaunch& l) const
{
	return {
		l.origin.x + l.dir.x * meleeLaunchChargeOffset_,
		l.origin.y + l.dir.y * meleeLaunchChargeOffset_,
		l.origin.z + l.dir.z * meleeLaunchChargeOffset_,
	};
}

void StagePlayScene::FireMeleeLaunch(PendingMeleeLaunch& l)
{
	l.fired = true;
	if (l.launch.type == MeleeLaunchType::kWave) {
		const float speed = (std::max)(l.launch.speed, kNearZero);
		SpawnPlayerBullet(l.origin, l.dir, speed, l.launch.distance / speed, 0.0f, nullptr, 0.0f, l.launch.distance,
			l.launch.prefab, l.attackPower, l.launch.sizeScale, &l.span);
	} else if (l.launch.type == MeleeLaunchType::kBeam && playerBeam_) {
		l.beamId = playerBeam_->Fire(PlayerBeamPart::Kind::kMeleeB4, l.origin, l.dir, l.attackPower, l.launch.sizeScale);
	}
}

void StagePlayScene::UpdateMeleeLaunches(float dt)
{
	EffectManager* em = EffectManager::GetInstance();
	for (auto it = meleeLaunches_.begin(); it != meleeLaunches_.end();) {
		PendingMeleeLaunch& l = *it;
		l.timer += dt;
		// STG はレールで自機が進むので、毎フレーム今の刃の根元とレティクルに付け直す（置いていかれないように）
		if (player_) {
			AimMeleeLaunch(l);
		}
		const Vector3 front = MeleeLaunchFront(l);
		const Vector3 euler = DirectionToEuler(l.dir);
		if (l.chargeHandle != 0) {
			if (em->IsAlive(l.chargeHandle)) {
				em->SetPosition(l.chargeHandle, front);
				em->SetRotation(l.chargeHandle, euler);
			} else {
				l.chargeHandle = 0;
			}
		}
		if (!l.fired) {
			if (l.timer < l.launch.delay) {
				++it;
				continue;
			}
			FireMeleeLaunch(l);
		}
		// ビームは撃っている間ずっと自機から付いていく
		if (l.beamId != PlayerBeamPart::kInvalidBeam && playerBeam_ && playerBeam_->IsActive(l.beamId)) {
			playerBeam_->SetPose(l.beamId, l.origin, l.dir);
			++it;
			continue;
		}
		// 撃ち終わったら溜めた所へ収束のエフェクト（これも付いていく）
		if (l.beamId != PlayerBeamPart::kInvalidBeam && !l.ended) {
			l.ended = true;
			if (!l.launch.endEffect.empty()) {
				l.endHandle = em->Play(l.launch.endEffect, front);
				em->SetRotation(l.endHandle, euler);
			}
		}
		if (l.endHandle != 0) {
			if (em->IsAlive(l.endHandle)) {
				em->SetPosition(l.endHandle, front);
				em->SetRotation(l.endHandle, euler);
			} else {
				l.endHandle = 0;
			}
		}
		// 溜め・収束のエフェクトが残っている間は覚えておく
		if (l.endHandle != 0 || l.chargeHandle != 0) {
			++it;
			continue;
		}
		it = meleeLaunches_.erase(it);
	}
}

void StagePlayScene::FireBladeWave(int attackPower, float blowAway)
{
	Vector3 root, tip;
	if (!GetMeleeBladeSegment(0.0f, 0.0f, root, tip)) {
		return;
	}
	// 射撃弾と同じく、レティクルの先（firingTarget_）へ飛ばす。レティクルが無い向きなら近接の判定の前
	Vector3 dir = Subtract(firingTarget_, root);
	const float dirLen = Length(dir);
	if (dirLen > kNearZero) {
		dir = { dir.x / dirLen, dir.y / dirLen, dir.z / dirLen };
	} else {
		dir = meleeBasisForward_;
	}
	// 三日月の幅＝刃の向き（飛ぶ向きに直交させるのは弾の側）
	Vector3 span = Subtract(tip, root);

	const int damage = attackPower > 0
		? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(attackPower) * bladeWaveDamageScale_)))
		: 0;
	const float speed = (std::max)(bladeWaveSpeed_, kNearZero);
	// 曲がらない（ホーミングなし）。遅く大きいので、狙いを付けて置くように撃つ
	PrimitiveInstance* bullet = SpawnPlayerBullet(root, dir, speed, bladeWaveDistance_ / speed, 0.0f, nullptr, 0.0f, bladeWaveDistance_,
		bladeWavePrefab_, damage, 1.0f, &span);
	if (!bullet) {
		return;
	}
	// 強い範囲（31 番 §3）：見た目を大きくし、エフェクトを付けていく。距離での威力と吹っ飛ばしは当たった時に見る
	BladeWaveRuntime wave;
	wave.origin = root;
	wave.blowAway = blowAway;
	wave.attackPower = attackPower;
	if (const PrefabDef* def = PrefabManager::GetInstance()->Find(bladeWavePrefab_)) {
		bullet->SetScale(Scale(def->defaultScale, bladeWaveStrongSizeScale_));
	}
	if (!bladeWaveStrongEffect_.empty()) {
		wave.effectHandle = EffectManager::GetInstance()->Play(bladeWaveStrongEffect_, root);
		EffectManager::GetInstance()->SetRotation(wave.effectHandle, DirectionToEuler(dir));
	}
	bladeWaves_[bullet] = wave;
}

bool StagePlayScene::GetMeleeBladeSegment(float reachRail, float reachBoss, Vector3& outRoot, Vector3& outTip) const
{
	const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
	if (!weaponBlade_ || !mw || !mw->blade) {
		return false;
	}
	// 伸び切った長さで取る（技の出始めは刃がまだ伸びている途中でも、判定は刃の長さで出す）
	outRoot = weaponBlade_->GetRootWorld();
	const Vector3 tip = weaponBlade_->GetTipWorld(true);
	Vector3 dir = Subtract(tip, outRoot);
	const float len = Length(dir);
	if (len <= kNearZero) {
		return false;
	}
	const float reach = (phase_ == Phase::kBoss) ? reachBoss : reachRail;
	const float s = (len + reach) / len;
	outTip = { outRoot.x + dir.x * s, outRoot.y + dir.y * s, outRoot.z + dir.z * s };
	return true;
}

void StagePlayScene::OnComboAttackStarted()
{
	MarkPlayerAttack();
	// STG は狙い（ジャスト回避の派生中は相手）へ向ける
	if (phase_ != Phase::kBoss || !bossStage_) {
		ComputeAimBasis(meleeBasisRight_, meleeBasisUp_, meleeBasisForward_);
		return;
	}
	// ボス戦：ジャスト回避の派生中はボスへ、そうでなければスティックが倒れている方へ、すぐ向き直ってから技を出す
	// （どちらも無ければ今の向き）
	float yaw = bossFacingYaw_;
	const bool turn = justDodgeCounterActive_ ? CounterTargetYaw(yaw) : MoveInputToBossYaw(playerMoveInput_, yaw);
	if (turn) {
		bossFacingYaw_ = yaw;
		bossFacingInit_ = true;
		if (player_) {
			player_->SetRotate({ 0.0f, bossFacingYaw_, 0.0f });
		}
	}
	const float s = std::sin(bossFacingYaw_);
	const float c = std::cos(bossFacingYaw_);
	meleeBasisForward_ = { s, 0.0f, c };
	meleeBasisRight_ = { c, 0.0f, -s };
	meleeBasisUp_ = { 0.0f, 1.0f, 0.0f };
}

void StagePlayScene::PlayComboClip(const std::string& clip, float speed, float fade, bool loop, float startClipTime)
{
	// 近接の優先度は PlayerAnim の common.json（被弾・必殺技は近接より上）
	playerAnim_.PlayMelee(clip, speed, fade, loop, startClipTime);
}

void StagePlayScene::RestoreComboPose()
{
	// 案 B の構えを流している間は、コンボの受付が切れても構えを止めない（構えは EndJdStance が止める）
	if (jdStanceActive_) {
		return;
	}
	playerAnim_.EndMelee();
}

void StagePlayScene::UpdateJustDodgeEffect(float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateJustDodgeEffect");
	if (!justDodgeActive_) { jdEffectIntensity_ = 0.0f; return; }

	// 回避した攻撃の持ち主が消えたら外す（世界を止めない近接派生・案 B のカメラが消えた物を読まないように）
	if (jdCounterTarget_ && !IsSpecialTargetAlive(jdCounterTarget_)) {
		jdCounterTarget_ = nullptr;
	}

	justDodgeTimer_ += dt;

	const float fi = justDodgeFadeIn_;
	const float fo = justDodgeFadeOut_;

	// 受付期間中（または追加入力アクション進行中）はフェードアウトせず保持する。
	// → 追加入力なしなら受付期間(=justDodgeReceiptWindow_)でフェードアウトへ。
	//    追加入力があれば justDodgeCounterActive_ を立てている間は延長される（次フェーズの分身カウンター用）。
	const bool holding = (justDodgeTimer_ < justDodgeReceiptWindow_) || justDodgeCounterActive_;

	float intensity = 1.0f;

	if (!holding) {
		// 受付終了 → フェードアウト開始。開始時に World 時間を通常へ戻してゲームを再開する。
		if (justDodgeFadeOutTimer_ < 0.0f) {
			justDodgeFadeOutTimer_ = 0.0f;
			SetTimeScale(TimeGroup::kWorld, 1.0f);
			// 無選択で受付終了 → 分身を中心へ集合させてから消す
			if (jdSelecting_) {
				jdSelecting_  = false;
				jdMerging_    = true;
				jdMergeTimer_ = 0.0f;
				// 選ばずに時間切れ：ひし形を閉じ、案 B は構えをやめてカメラを戻す
				jdMenu_.Close(-1);
				jdCameraPart_.Release();
				EndJdStance();
			}
		}
		justDodgeFadeOutTimer_ += dt;
		intensity = (fo > 0.0f) ? (std::max)(0.0f, 1.0f - justDodgeFadeOutTimer_ / fo) : 0.0f;

		if (justDodgeFadeOutTimer_ >= fo && !jdMerging_) {
			// 完全終了（集合アニメ中は待つ）
			justDodgeActive_       = false;
			justDodgeTimer_        = 0.0f;
			justDodgeFadeOutTimer_ = -1.0f;
			justDodgeTarget_       = nullptr;
			jdEffectIntensity_     = 0.0f;
			jdSelecting_           = false;
			jdChosen_              = CounterDir::kNone;
			ClearJustDodgeClones();
			ClearHighlights();
			SetTimeScale(TimeGroup::kWorld, 1.0f); // 念のため確実に戻す
			if (auto* pe = Game::GetPostEffect(); pe && pe->maskedGrayscale_) {
				pe->maskedGrayscale_->SetEnabled(false);
				pe->maskedGrayscale_->SetIntensity(1.0f);
				pe->maskedGrayscale_->UpdateConstantBuffer();
			}
			return;
		}
	} else if (justDodgeTimer_ < fi && fi > 0.0f) {
		// フェードイン
		intensity = justDodgeTimer_ / fi;
	}

	// intensity 反映（カメラ引きブレンドにも流用）
	jdEffectIntensity_ = intensity;
	if (auto* pe = Game::GetPostEffect(); pe && pe->maskedGrayscale_) {
		pe->maskedGrayscale_->SetIntensity(intensity);
		pe->maskedGrayscale_->UpdateConstantBuffer();
	}
}

void StagePlayScene::UpdatePrecisionAim(InputActionMap* actions, float dt)
{
	ARC_PROFILE_SCOPE("StagePlayScene::UpdatePrecisionAim");
	if (!actions) {
		return;
	}

	// LT / 右クリックのホールドでモード ON（トグルは将来追加）
	bool held = actions->IsPressed(static_cast<int>(Action::kPrecisionAim));
#ifdef _DEBUG
	// Debug：マウスが Viewport 外で ImGui がマウスをキャプチャ中なら抑制（Fire と同じ扱い）
	{
		bool mouseOverViewport = false;
		if (auto* vp = ImGuiManager::GetInstance()->GetViewportWindow()) {
			mouseOverViewport = vp->IsHovered();
		}
		if (!mouseOverViewport && ImGui::GetIO().WantCaptureMouse) {
			held = false;
		}
	}
#endif
	const float target = held ? 1.0f : 0.0f;
	precisionHeld_ = held;

	// blend を target へ線形フェード
	if (precisionFadeSpeed_ <= 0.0f) {
		precisionBlend_ = target;
	} else {
		const float step = precisionFadeSpeed_ * dt;
		if (precisionBlend_ < target) {
			precisionBlend_ = (std::min)(target, precisionBlend_ + step);
		} else {
			precisionBlend_ = (std::max)(target, precisionBlend_ - step);
		}
	}

	// FOV ズームとカメラ寄せは ApplyPrecisionCamera（プレイヤー配置後）でまとめて行う

	// ----- エイム感度低下（右スティックのみ。マウスは絶対ワープなので FOV ズームで自然に精密化）-----
	if (reticle_) {
		const float scale = 1.0f + (precisionStickScale_ - 1.0f) * precisionBlend_;
		reticle_->SetStickSpeed(reticleBaseStickSpeed_ * scale);
	}

	// ----- 演出（PrecisionBlur：周辺ぼかし＋周辺減光を内蔵。intensity でフェード）-----
	if (auto* pe = Game::GetPostEffect(); pe && pe->precisionBlur_) {
		const bool active = precisionBlend_ > kVisibleEpsilon;
		pe->precisionBlur_->SetEnabled(active);
		if (active) {
			pe->precisionBlur_->SetInnerRadius(precisionBlurInnerRadius_);
			pe->precisionBlur_->SetFalloff(precisionBlurFalloff_);
			pe->precisionBlur_->SetMaxBlurPx(precisionBlurMaxPx_);
			pe->precisionBlur_->SetVignette(precisionVignette_);
			pe->precisionBlur_->SetIntensity(precisionBlurIntensity_ * precisionBlend_);
			pe->precisionBlur_->UpdateConstantBuffer();
		}
	}
}

void StagePlayScene::ApplyPrecisionCamera(const Vector3& playerWorldPos)
{
	if (!camera_) {
		return;
	}

	// 基準（レール）カメラの状態。ここに来る時点で camera_ はレール位置・通常 FovY
	const Vector3 baseEye = camera_->GetTranslate();
	const Matrix4x4 rot = MakeCameraRotateMatrix(camera_->GetRotate());
	const Vector3 right   = { rot.m[0][0], rot.m[0][1], rot.m[0][2] };
	const Vector3 up      = { rot.m[1][0], rot.m[1][1], rot.m[1][2] };
	const Vector3 forward = { rot.m[2][0], rot.m[2][1], rot.m[2][2] };

	// プレイヤー位置を基準にした肩越しオフセット位置（カメラローカル R/U/F）
	const Vector3 targetEye = {
		playerWorldPos.x + right.x * precisionCamOffset_.x + up.x * precisionCamOffset_.y + forward.x * precisionCamOffset_.z,
		playerWorldPos.y + right.y * precisionCamOffset_.x + up.y * precisionCamOffset_.y + forward.y * precisionCamOffset_.z,
		playerWorldPos.z + right.z * precisionCamOffset_.x + up.z * precisionCamOffset_.y + forward.z * precisionCamOffset_.z,
	};

	const float b = precisionBlend_;
	camera_->SetTranslate(Lerp(baseEye, targetEye, b));
	// FOV ズーム併用（向き＝GetRotate は変えない＝レール注視点方向を維持）
	camera_->SetFovY(baseFovY_ + (precisionFovY_ - baseFovY_) * b);
	camera_->Update();
}

void StagePlayScene::OnImGuiTuning() {
#ifdef _DEBUG
	// 調整の画面はボス戦・大河・自機などを全部触るので、開いたら後回しの初期化を済ませる
	CompleteDeferredInit();
	bool changed = false;
	ImGui::TextDisabled("Auto-saved to: %s", kStagePlayTuningPath);

	changed |= DrawTuningPlayerSections();
	changed |= DrawTuningStageSections();
	changed |= DrawTuningSkyAndShootingSections();
	changed |= DrawTuningAimSection();
	changed |= DrawTuningSpecialSection();
	changed |= DrawTuningDamageSections();
	changed |= DrawTuningHudSections();
	changed |= DrawTuningPresentationSections();

	// 末尾で一括保存（変更があれば即書き出し）
	if (changed) {
		SaveTuningToJson();
	}
#endif
}

#ifdef _DEBUG
bool StagePlayScene::DrawTuningPlayerSections() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Player")) {
		ImGui::DragFloat3("Local Offset", &playerLocalOffset_.x, 0.05f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat2("Move Speed (X/Y)", &playerMoveSpeed_.x, 0.05f, 0.0f, 50.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat2("Clip Margin (X/Y)", &playerClipMargin_.x, 0.01f, -1.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Smooth Time (s)", &playerSmoothTime_, 0.005f, 0.0f, 1.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Attack Move Scale", &attackMoveSpeedScale_, 0.01f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Move State Delay (s)", &moveStateDelay_, 0.05f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Glide Hit Lean (deg)", &moveStateLeanDeg_, 0.5f, 0.0f, 90.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Text("Move State: %s", (timeSinceAttack_ >= moveStateDelay_) ? "Move" : "Attack");
		ImGui::SeparatorText("Look (material)");
		ImGui::SliderFloat("Environment (IBL) Coefficient##look", &playerLook_.environmentCoefficient, 0.0f, 2.0f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Checkbox("Override Metallic / Roughness##look", &playerLook_.overrideMaterial);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::TextDisabled("切ると .mat の値（体は金属度 0.976・粗さ 0.4）。切り替えは再起動で戻る");
		ImGui::SliderFloat("Metallic##look", &playerLook_.metallic, 0.0f, 1.0f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::SliderFloat("Roughness##look", &playerLook_.roughness, 0.0f, 1.0f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::SliderFloat("Base Glow (fill)##look", &playerLook_.baseGlow, 0.0f, 0.5f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		{ float lead = GetEnemyShotLeadRate(); if (ImGui::DragFloat("Enemy Shot Lead Rate", &lead, 0.01f, 0.0f, 1.0f, "%.2f")) SetEnemyShotLeadRate(lead); }
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Text("InputOffset: (%.2f, %.2f)  Vel: (%.2f, %.2f)",
			playerInputOffset_.x, playerInputOffset_.y,
			playerVelocity_.x, playerVelocity_.y);

		// シーン停止中（エディタ Pause）のみレティクル追従を止めてこの向きで固定（確認用）
		ImGui::DragFloat3("Paused Facing (rad)", &fixedPlayerFacing_.x, 0.01f);
	}

	// 自機のスラスター（カタパルトと同じポイント制。エフェクトは PlayerThruster_S/M/L）
	if (ImGui::CollapsingHeader("Player Thrusters")) {
		ImGui::Text("Move Input: (%.2f, %.2f)", playerMoveInput_.x, playerMoveInput_.y);
		playerThrusters_.OnImGui();
	}

	// 武器（ソケット追従）の設定は Hierarchy でプレイヤーを選択 → Inspector の "Weapon" セクションへ移設。
	// 編集後は Inspector の "Save as Prefab" で player.json に保存する。

	if (ImGui::CollapsingHeader("Melee")) {
		// 近接判定をプレイヤー足元原点から world-up に持ち上げる高さ（地上戦のめり込み対策）。
		ImGui::DragFloat("Origin Height (up)", &meleeOriginHeight_, 0.02f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		// ボス戦での判定＋見た目サイズ倍率（STG=1.0固定。ボスは当てやすすぎるので縮小）。
		ImGui::DragFloat("Boss Size Scale", &meleeBossSizeScale_, 0.01f, 0.05f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::TextDisabled("STG=1.0 固定 / Boss=この倍率（判定と見た目の両方）");
		// 当たった時の手応え（止める長さは技ごと＝Combo の Hit Stop）
		changed |= ImGui::DragFloat("Hit Stop Player Scale", &meleeHitStopPlayerScale_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("Hit Stop World Scale", &meleeHitStopWorldScale_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("Hit Shake / s", &meleeHitShakePerSecond_, 0.05f, 0.0f, 10.0f, "%.2f");
		changed |= ImGui::DragFloat("Hit Shake Tail", &meleeHitShakeTail_, 0.01f, 0.0f, 1.0f, "%.2f s");
		// 技の表・溜め攻撃（Resources/Json/Tuning/MeleeCombo.json。Save は Part 側のボタン）
		if (ImGui::TreeNode("Combo")) {
			meleeCombo_.OnImGui();
			ImGui::TreePop();
		}
		// 飛ぶビームの刃（刃に判定を付けた振りのたびに撃つ）
		if (ImGui::TreeNode("Blade Wave")) {
			changed |= ImGui::DragFloat("Damage Scale##Wave", &bladeWaveDamageScale_, 0.01f, 0.0f, 10.0f, "%.2f x");
			changed |= ImGui::DragFloat("Speed##Wave", &bladeWaveSpeed_, 0.5f, 1.0f, 500.0f, "%.1f m/s");
			// 振り切った後に足す待ちの上限 [秒]
			constexpr float kBladeWaveDelayMax = 1.0f;
			changed |= ImGui::DragFloat("Delay After Swing##Wave", &bladeWaveDelayAfterSwing_, 0.005f, 0.0f, kBladeWaveDelayMax, "%.3f s");
			// 強い範囲・威力の倍率の上限
			constexpr float kBladeWaveScaleMax = 5.0f;
			// エフェクト名を打つ欄の文字数
			constexpr size_t kBladeWaveEffectNameSize = 64;
			ImGui::SeparatorText("Strong (31)");
			changed |= ImGui::DragFloat("Strong Distance##Wave", &bladeWaveStrongDistance_, 0.1f, 0.0f, bladeWaveDistance_, "%.1f m");
			changed |= ImGui::DragFloat("Strong Damage Scale##Wave", &bladeWaveStrongDamageScale_, 0.01f, 0.0f, kBladeWaveScaleMax, "%.2f x");
			changed |= ImGui::DragFloat("Falloff Min Scale##Wave", &bladeWaveFalloffMinScale_, 0.01f, 0.0f, kBladeWaveScaleMax, "%.2f x");
			changed |= ImGui::DragFloat("Strong Size Scale##Wave", &bladeWaveStrongSizeScale_, 0.01f, 0.0f, kBladeWaveScaleMax, "%.2f x");
			changed |= ImGuiInput::InputString<kBladeWaveEffectNameSize>("Strong Effect##Wave", bladeWaveStrongEffect_);
			ImGui::Text("Flying waves %d", static_cast<int>(bladeWaves_.size()));
			changed |= ImGui::DragFloat("Distance##Wave", &bladeWaveDistance_, 0.5f, 1.0f, 300.0f, "%.1f m");
			changed |= ImGui::Checkbox("Rail (STG)##Wave", &bladeWaveRail_);
			changed |= ImGui::Checkbox("Boss##Wave", &bladeWaveBoss_);
			ImGui::TreePop();
		}
		// 刃の軌跡（色は刃の色を使う）
		if (ImGui::TreeNode("Blade Trail")) {
			changed |= BladeTrailRenderer::EditAppearance(bladeTrailLook_);
			ImGui::TreePop();
		}
	}
	return changed;
}

bool StagePlayScene::DrawTuningStageSections() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Stage Phase", ImGuiTreeNodeFlags_DefaultOpen)) {
		static const char* kPhaseNames[] = { "Rail", "Landing", "Boss", "StageStart" };
		ImGui::TextColored(ImVec4(kPhaseTextR, kPhaseTextGB, kPhaseTextGB, 1.0f), "Phase: %s", kPhaseNames[(int)phase_]);
		if (phase_ == Phase::kRail) {
			ImGui::Text("Stage: %.1f / %.1f s", railStage_ ? railStage_->GetStageSeconds() : 0.0f, seekMaxSec_);
		} else if (phase_ == Phase::kLanding) {
			ImGui::Text("Landing: %.1f / %.1f s", landingTimer_, landingDuration_);
		} else if (phase_ == Phase::kStageStart) {
			ImGui::Text("Stage Start (16_StageStart.md)");
		} else {
			ImGui::Text("Boss: %s", (bossStage_ && bossStage_->IsBossAlive()) ? "alive" : "down");
		}
		if (ImGui::DragFloat("Seek Max (s)", &seekMaxSec_, 1.0f, 5.0f, 1800.0f, "%.0f")) {}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::DragFloat("Landing Duration (s)", &landingDuration_, 0.5f, 0.0f, 120.0f, "%.1f")) {}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		ImGui::SeparatorText("ストリーミング（11 番 L9）");
		if (streaming_ && streaming_->OnImGui()) {
			changed = true;
		}

		ImGui::SeparatorText("クリップ面");
		ImGui::TextDisabled("Camera の既定は near=0.1 / far=100（=100m先が描画されない）。");
		if (ImGui::DragFloat("Near Clip", &cameraNearClip_, 0.05f, 0.01f, 10.0f, "%.2f")) {
			if (camera_) {
				camera_->SetNearClip(cameraNearClip_);
			}
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::DragFloat("Far Clip", &cameraFarClip_, 25.0f, 10.0f, 50000.0f, "%.0f")) {
			if (camera_) {
				camera_->SetFarClip(cameraFarClip_);
			}
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
	}
	if (stageEnv_) {
		// "Jump" は Rail タイムラインのシーク。Seek() 側で環境も即時適用される。
		stageEnv_->OnImGuiTuning(changed, [this](float sec) { Seek(sec); });
		stageEnv_->OnImGuiClouds(changed);
		stageEnv_->OnImGuiRaymarchClouds();
	}
	if (railStage_) { // 既存の Rail Camera / Wave Editor セクション
		railStage_->OnImGuiTuning(changed);
	}
	if (bossStage_) { // ボス戦（アリーナ/移動/カメラ）調整
		bossStage_->OnImGuiTuning(changed);
	}
	if (ImGui::CollapsingHeader("Boss Finisher (致命の一撃)")) {
		bossFinisher_.OnImGui();
	}
	if (bossLockOnMarker_ && ImGui::CollapsingHeader("Boss Lock-on Marker")) {
		bossLockOnMarker_->OnImGui(changed);
	}
	if (ImGui::CollapsingHeader("Stage Clear (23 B)")) { // 撃破の段取り・STAGE CLEAR
		clearSeq_.OnImGui(changed);
	}
	if (ImGui::CollapsingHeader("Boss Intro")) { // ボスの登場ムービー（Replay はボス戦の間だけ）
		if (bossIntro_.OnImGui() && phase_ == Phase::kBoss && bossStage_) {
			bossIntro_.Begin(bossStage_->GetBossStartPos(), bossStage_->GetPlayerStartPos(), bossStage_->GetGroundY());
		}
	}
	if (bossWater_ && ImGui::CollapsingHeader("Boss Water")) {
		bossWater_->OnImGui(changed);
	}
	if (gravityOrb_ && ImGui::CollapsingHeader("Boss GravityOrb（必殺技）")) {
		gravityOrb_->OnImGui();
	}
	return changed;
}

bool StagePlayScene::DrawTuningSkyAndShootingSections() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Skybox")) {
		// 候補 Cubemap（手持ちの3枚）。新しい dds を足したらここに追記する。
		static const char* kCubemaps[] = {
			"Resources/Cubemaps/title_clear_sky.dds",
			"Resources/Cubemaps/rogland_clear_night_8k.dds",
			"Resources/Cubemaps/rogland_clear_night_4k.dds",
			"Resources/Cubemaps/passendorf_snow_8k.dds",
			"Resources/Cubemaps/TrueHDRI_YamagataField_181231_1137_L1000_Unclipped_sRGB.dds",
		};

		// --- 常時の着色（即反映）---
		if (ImGui::ColorEdit4("Tint (常時着色)", &skyboxTint_.x)) {
			if (skybox_) {
				skybox_->SetColor(skyboxTint_);
			}
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		// --- Cubemap 切替（即 / クロスフェード）---
		ImGui::SeparatorText("Cubemap 切替（テスト）");
		static int sSel = 0;
		ImGui::Combo("Cubemap", &sSel, kCubemaps, IM_ARRAYSIZE(kCubemaps));
		if (ImGui::Button("Apply (即差替)")) {
			if (skybox_) {
				skybox_->SetCubemap(kCubemaps[sSel]);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Blend (クロスフェード)")) {
			if (skybox_) {
				skybox_->BlendTo(kCubemaps[sSel], bossSkyboxBlendDuration_);
			}
		}
		if (skybox_) {
			ImGui::Text("Now: %s%s", skybox_->GetCubemapFilePath().c_str(),
				skybox_->IsBlending() ? "  (blending...)" : "");
		}

		// --- 必殺技中の暗転 ---
		ImGui::SeparatorText("必殺技中の暗転");
		ImGui::ColorEdit4("Dark Color", &specialSkyboxDarkColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Fade In (s)", &specialSkyboxFadeIn_, 0.01f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Fade Out (s)", &specialSkyboxFadeOut_, 0.01f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		// --- ボス戦（フラグ未実装のためテスト用チェックで疑似トリガー）---
		ImGui::SeparatorText("ボス戦（テスト）");
		static int sBossSel = 2;
		if (ImGui::Combo("Boss Cubemap", &sBossSel, kCubemaps, IM_ARRAYSIZE(kCubemaps))) {
			bossSkyboxPath_ = kCubemaps[sBossSel];
			changed = true;
		}
		ImGui::DragFloat("Blend Duration (s)", &bossSkyboxBlendDuration_, 0.05f, 0.0f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		// チェックの立ち上がり/下がりを Update 側が拾って BlendTo する
		ImGui::Checkbox("Boss Battle Active (test)", &bossBattleActive_);
		ImGui::TextDisabled("  ON で boss空へ / OFF で平常時の空へクロスフェード");
	}

	if (ImGui::CollapsingHeader("Camera Idle Sway")) {
		if (ImGui::Checkbox("Enabled##idleSway", &idleSwayEnabled_)) {
			changed = true;
		}
		ImGui::DragFloat3("Rot Amp (rad)", &idleSwayRotAmp_.x, 0.0005f, 0.0f, 0.1f, "%.4f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Pos Amp (m)", &idleSwayPosAmp_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Speed", &idleSwaySpeed_, 0.05f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
	}

	if (ImGui::CollapsingHeader("Shooting")) {
		ImGui::TextDisabled("弾パラメータ（速度/寿命/collider拡大/ホーミング/貫通）は\n弾プレハブの BulletParams で設定する。");
		ImGui::TextDisabled("連射間隔(Fire Rate)はプレイヤープレハブの ChargeParams で設定する。");
	}

	if (ImGui::CollapsingHeader("Precision Aim (精密射撃)")) {
		ImGui::TextDisabled("LT / 右クリック ホールドで発動。射撃間隔・チャージ・マルチロックは通常と同一。");
		ImGui::Text("Blend: %.2f  (BaseFovY: %.3f)", precisionBlend_, baseFovY_);
		ImGui::SeparatorText("カメラ / 操作");
		ImGui::DragFloat3("Camera Offset (R/U/F)", &precisionCamOffset_.x, 0.05f);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Zoom FovY (rad)", &precisionFovY_, 0.005f, 0.05f, 1.5f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Fade Speed (/s)", &precisionFadeSpeed_, 0.1f, 0.0f, 30.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Stick Sensitivity x", &precisionStickScale_, 0.01f, 0.05f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::SeparatorText("演出（周辺ぼかし＋減光）");
		ImGui::DragFloat("Vignette", &precisionVignette_, 0.01f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blur Intensity", &precisionBlurIntensity_, 0.01f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blur Inner Radius", &precisionBlurInnerRadius_, 0.01f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blur Falloff", &precisionBlurFalloff_, 0.01f, 0.01f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blur Max (px)", &precisionBlurMaxPx_, 0.1f, 0.0f, 32.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
	}
	return changed;
}

bool StagePlayScene::DrawTuningAimSection() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Aim / Lock-on")) {
		ImGui::DragFloat("Aim Plane Distance (m)", &aimPlaneDistance_, 1.0f, 5.0f, 500.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("(?)");
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("カメラからの『狙いの面』距離。\n"
			                  "弾速・寿命とは独立。\n"
			                  "非ロックオン時、レティクルが指すこの面上の点へ弾が向かう。");
		}
		ImGui::DragFloat("Smooth Time (s)", &aimSmoothTime_, 0.005f, 0.0f, 1.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Assist Pixel Scale", &aimAssistPixelScale_, 0.05f, 0.5f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Reticle Overlap Rate", &aimReticleOverlapRate_, 0.05f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Aim Converge Px", &aimConvergePx_, 1.0f, 0.0f, 800.0f, "%.0f px");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		ImGui::DragFloat("Boss Facing Turn Smooth (s)", &bossFacingTurnSmoothTime_, 0.005f, 0.0f, 1.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("ボス戦のプレイヤー旋回の指数減衰時定数（秒）。\n小さいほど機敏に移動方向/ボス方向を向く。");
		}
		ImGui::DragFloat("Boss Melee Warp Delay (s)", &jdBossWarpDelay_, 0.005f, 0.0f, 1.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("ボス戦の近接派生（Up/Right）：トリガーからボス背後へワープするまでの待機秒数。");
		}
		ImGui::DragFloat("Boss Melee Cam Swing (s)", &jdBossCamSwingDuration_, 0.01f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("ワープ直後、カメラが最短ヨーでボス周りを回り込んで最終フレーミングへ寄りきるまでの秒数。");
		}

		ImGui::Separator();
		ImGui::TextDisabled("Reticle Outer Particle");
		if (reticle_) {
			// Reticle のメンバを直接編集（中間変数を経由しない）
			ImGui::DragFloat("Outer Min Offset (px)", reticle_->GetLockOnMinPxOutsidePtr(), 1.0f, 0.0f, 512.0f, "%.0f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Outer Max Offset (px)", reticle_->GetLockOnMaxPxOutsidePtr(), 1.0f, 0.0f, 1024.0f, "%.0f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("外側パーツの中心からの配置オフセット（内側レティクル半径連動）の最小/最大 (pixel)");
			}
			ImGui::DragFloat("Outer Min Size (px)", reticle_->GetOuterSizeMinPtr(), 1.0f, 0.0f, 512.0f, "%.0f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Outer Max Size (px)", reticle_->GetOuterSizeMaxPtr(), 1.0f, 0.0f, 1024.0f, "%.0f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("外側パーツのスプライトサイズの最小/最大 (pixel)");
			}
		}
		ImGui::DragFloat("Charge Initial Offset (px)", &outerChargeStartRadius_, 1.0f, 0.0f, 1024.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("チャージ完了の瞬間、外側パーツが寄ってくる前の初期追加オフセット (pixel)。\nここから 0 へ減衰して内側へ収束する。");
		}
		ImGui::DragFloat("Outer Easing Duration (s)", &outerChargeEasingDuration_, 0.01f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("チャージ完了時に外側パーツの追加広がりが最大→0へ収束する時間 (秒)");
		}
		ImGui::DragFloat("Outer Spin Stage1 (deg/s)", &outerRotationSpeed_, 1.0f, -720.0f, 720.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Outer Spin Stage2 (deg/s)", &outerRotationSpeedStage2_, 1.0f, -720.0f, 720.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("チャージ中の外枠の回る速さ。1 段階目は対角の 2 つ、2 段階目でもう一方の対角の 2 つがそろう");
		}
	}
	return changed;
}

bool StagePlayScene::DrawTuningSpecialSection() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Special (Shatterline) / Heal", ImGuiTreeNodeFlags_DefaultOpen)) {
		ImGui::TextUnformatted("必殺技（装備・ゲージ・クールタイム）");
		// 装備中種別（Storm Lock / Shatterline）。本来は2択装備制で発動ボタン共通。
		{
			const char* kindNames[] = { "StormLock", "Shatterline" };
			int kindIdx = static_cast<int>(equippedSpecial_);
			if (ImGui::Combo("Equipped Special", &kindIdx, kindNames, IM_ARRAYSIZE(kindNames))) {
				SetEquippedSpecial(static_cast<SpecialKind>(kindIdx));
				changed = true;
			}
			ImGui::Text("Active Gauge Max: %.1f", specialGaugeMax_);
		}
		ImGui::DragFloat("Gauge Max (Shatterline)", &specialGaugeMaxShatterline_, 1.0f, 1.0f, 1000.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) { SetEquippedSpecial(equippedSpecial_); changed = true; }
		ImGui::DragFloat("Cooldown",            &specialCooldown_,      0.5f, 0.0f, 120.0f, "%.1f sec");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (specialCooldownTimer_ > 0.0f) {
			ImGui::TextColored(ImVec4(1.0f, kCooldownTextG, kCooldownTextB, 1.0f), "Cooldown: %.1f sec 残り（発動不可）", specialCooldownTimer_);
		} else {
			ImGui::TextColored(ImVec4(kReadyTextR, 1.0f, kReadyTextB, 1.0f), "Cooldown: Ready");
		}
		ImGui::DragFloat("Dodge Gauge Gain",    &dodgeSpecialGaugeGain_,0.1f, 0.0f, 100.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::TextDisabled("近接の 1 ヒットのゲージ量は技ごと（Melee > Combo の Gauge Gain）");
		ImGui::DragFloat("Melee Late Rate",     &meleeLateGaugeRate_,   0.05f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ProgressBar(specialGauge_ / (std::max)(1.0f, specialGaugeMax_), ImVec2(-1.0f, 0.0f));

		// ボス戦で浮く（両方の必殺技で共通）
		ImGui::DragFloat("Boss Lift Height",    &specialBossLiftHeight_,   0.05f, 0.0f, 20.0f, "%.2f m");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Boss Lift Rise Time", &specialBossLiftRiseTime_, 0.05f, 0.0f, 5.0f, "%.2f sec");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Boss Lift Fall Time", &specialBossLiftFallTime_, 0.05f, 0.0f, 5.0f, "%.2f sec");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Text("Boss Lift: %.2f", specialBossLiftT_);

		// ----- Shatterline -----
		shatterline_.OnImGui(changed);

		// デバッグボタン
		if (ImGui::Button("Fill Gauge")) {
			specialGauge_ = specialGaugeMax_;
		}
		ImGui::SameLine();
		if (ImGui::Button("Trigger Now") && !specialActive_) {
			specialGauge_ = specialGaugeMax_;
			TriggerSpecialMove();
		}
		ImGui::SameLine();
		if (ImGui::Button("Force End"))    {
			EndSpecialMove();
		}
		ImGui::SameLine();
		if (ImGui::Button("Clear Cooldown")) {
			specialCooldownTimer_ = 0.0f;
		}

		// ゲージ UI 位置・サイズ
		ImGui::Separator();
		ImGui::TextUnformatted("Gauge Bar UI");
		ImGui::DragFloat("Bar Width",  &gaugeBarMaxWidth_, 1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Bar Height", &gaugeBarHeight_,   0.5f, 0.0f, 200.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Bar Pos X",  &gaugeBarPosX_,     1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Bar Pos Y",  &gaugeBarPosY_,     1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Bar BG Color",   &gaugeBarBgColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Bar FG Color",   &gaugeBarFgColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Bar Full Color", &gaugeBarFullColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}

		ImGui::Separator();
		ImGui::TextUnformatted("回復（デフォルト Heal = 大・固定回数 / 左派生 = 小・無制限）");
		ImGui::DragInt("Heal Amount (大・R/X)",   &healAmount_,      1.0f, 0, 999);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragInt("Heal Small (小・左派生)", &healSmallAmount_, 1.0f, 0, 999);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragInt("Max Heals (STG)",  &healMaxStg_,  1.0f, 0, 99);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragInt("Max Heals (Boss)", &healMaxBoss_, 1.0f, 0, 99);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::Text("usedSTG=%d/%d  usedBoss=%d/%d  gauge=%.1f/%.1f",
			healUsedStg_, healMaxStg_, healUsedBoss_, healMaxBoss_,
			specialGauge_, specialGaugeMax_);
	}
	return changed;
}

bool StagePlayScene::DrawTuningDamageSections() {
	bool changed = false;
	if (ImGui::CollapsingHeader("Boss HP Bar")) {
		ImGui::DragFloat("Width##BossHp", &bossHpBarWidth_, 1.0f, 0.0f, 1600.0f, "%.0f px");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::DragFloat("Height##BossHp", &bossHpBarHeight_, 0.5f, 0.0f, 100.0f, "%.1f px");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::DragFloat("Pos Y##BossHp", &bossHpBarPosY_, 0.5f, 0.0f, 900.0f, "%.1f px");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::DragFloat("Delay Speed##BossHp", &bossHpDelaySpeed_, 0.01f, 0.0f, 5.0f, "%.2f /s");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::ColorEdit4("Back##BossHp", &bossHpBackColor_.x);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::ColorEdit4("Delay##BossHp", &bossHpDelayColor_.x);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::ColorEdit4("Fill##BossHp", &bossHpFillColor_.x);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::ColorEdit4("Rage Fill##BossHp", &bossHpRageFillColor_.x);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::ColorEdit4("Rage Mark##BossHp", &bossHpRageMarkColor_.x);
		changed |= ImGui::IsItemDeactivatedAfterEdit();
		ImGui::DragFloat("Rage Mark Width##BossHp", &bossHpRageMarkWidth_, 0.1f, 0.0f, 20.0f, "%.1f px");
		changed |= ImGui::IsItemDeactivatedAfterEdit();
	}
	if (ImGui::CollapsingHeader("Damage / Invincibility")) {
		ImGui::DragFloat("Invincibility (s)", &playerInvincibilityDuration_, 0.05f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Shoot Lockout (s)", &shootLockoutDuration_, 0.05f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blink Frequency (Hz)", &damageBlinkFrequency_, 0.5f, 0.0f, 40.0f, "%.1f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Blink Alpha", &damageBlinkAlpha_, 0.02f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit3("Damage Blink Glow", &damageBlinkEmissive_.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit3("Dodge Blink Glow", &dodgeBlinkEmissive_.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Shake Intensity", &damageCameraShakeIntensity_, 0.02f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Shake Duration (s)", &damageCameraShakeDuration_, 0.02f, 0.0f, 2.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragInt("Default Contact Damage", &defaultContactDamage_, 1.0f, 0, 1000);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::Button("Test: Take 10 Damage") && player_) {
			OnPlayerTakeDamage(kTestDamage);
		}
		ImGui::SeparatorText("Shield Guard (LB / LShift)");
		ImGui::Text("guarding: %s", shieldGuarding_ ? "yes" : "no");
		ImGui::DragFloat("Guard Angle (deg)", &shieldGuardAngleDeg_, 1.0f, 0.0f, 180.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Guard Move Scale", &shieldGuardMoveSpeedScale_, 0.02f, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (player_) {
			const HP& hp = Gameplay::Of(player_).GetHP();
			ImGui::Text("Player HP: %d / %d  (invuln=%.2f, lockout=%.2f)",
				hp.currentHP, hp.maxHP, playerInvincibilityTimer_, shootLockoutTimer_);
		}
	}
	return changed;
}

bool StagePlayScene::DrawTuningHudSections() {
	bool changed = false;
	if (ImGui::CollapsingHeader("HP Bar UI")) {
		// 大きさ・位置を変えたら赤い帯（目標）と緑の帯（今）の両方へすぐ反映する
		auto applyBarSize = [this]() {
			if (hpBarBackground_) {
				hpBarBackground_->SetSize({ hpBarMaxWidth_ * hpBarTargetRatio_, hpBarHeight_ });
			}
			if (hpBarForeground_) {
				hpBarForeground_->SetSize({ hpBarMaxWidth_ * hpBarCurrentRatio_, hpBarHeight_ });
			}
		};
		auto applyBarPosition = [this]() {
			if (hpBarBackground_) {
				hpBarBackground_->SetPosition({ hpBarPosX_, hpBarPosY_ });
			}
			if (hpBarForeground_) {
				hpBarForeground_->SetPosition({ hpBarPosX_, hpBarPosY_ });
			}
		};
		if (ImGui::DragFloat("Bar Max Width", &hpBarMaxWidth_, 2.0f, 50.0f, 1000.0f, "%.0f")) {
			applyBarSize();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::DragFloat("Bar Height", &hpBarHeight_, 1.0f, 4.0f, 80.0f, "%.0f")) {
			applyBarSize();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Red Bar Lerp Speed", &hpBarLerpSpeed_, 0.02f, 0.0f, 5.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::DragFloat("Bar Pos X", &hpBarPosX_, 1.0f, 0.0f, 2000.0f, "%.0f")) {
			applyBarPosition();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		if (ImGui::DragFloat("Bar Pos Y", &hpBarPosY_, 1.0f, 0.0f, 2000.0f, "%.0f")) {
			applyBarPosition();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
	}

	if (ImGui::CollapsingHeader("Loot (22)")) {
		GetGameSession()->GetLootLedger()->OnImGui();
	}

	if (ImGui::CollapsingHeader("Stage Clear Record (23)")) {
		GetGameSession()->GetStageClearRecord()->OnImGui();
	}

	if (ImGui::CollapsingHeader("Score UI")) {
		ImGui::Text("Score: %d", GetGameSession()->GetScoreManager()->GetScore());
		if (ImGui::Button("Reset Score")) {
			GetGameSession()->GetScoreManager()->Reset();
		}
		ImGui::SameLine();
		if (ImGui::Button("+1000")) {
			GetGameSession()->GetScoreManager()->AddScore(kTestScoreAdd);
		}

		ImGui::TextDisabled("位置は画面右端基準の (X, Y) オフセット");

		ImGui::TextUnformatted("Label (\"SCORE\")");
		ImGui::PushID("scoreLabel");
		ImGui::DragFloat("Scale",    &scoreLabelScale_,   0.02f, 0.1f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Offset X", &scoreLabelOffsetX_, 1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Offset Y", &scoreLabelOffsetY_, 1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Color",   &scoreLabelColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Outline Thickness", &scoreLabelOutlineThickness_, 0.1f, 0.0f, 10.0f, "%.1f px");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Outline Color", &scoreLabelOutlineColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::PopID();

		ImGui::TextUnformatted("Number");
		ImGui::PushID("scoreNumber");
		ImGui::DragFloat("Scale",    &scoreNumberScale_,   0.02f, 0.1f, 10.0f, "%.2f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Offset X", &scoreNumberOffsetX_, 1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Offset Y", &scoreNumberOffsetY_, 1.0f, 0.0f, 2000.0f, "%.0f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Color",   &scoreNumberColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::DragFloat("Outline Thickness", &scoreNumberOutlineThickness_, 0.1f, 0.0f, 10.0f, "%.1f px");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::ColorEdit4("Outline Color", &scoreNumberOutlineColor_.x);
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
		}
		ImGui::PopID();
	}
	return changed;
}

bool StagePlayScene::DrawTuningPresentationSections() {
	bool changed = false;
	// ----- LightningRuntime テスト（Phase2B動作確認用、必殺技実装後に削除予定） -----
	if (ImGui::CollapsingHeader("Lightning Runtime Test")) {
		ImGui::TextDisabled("動的雷ランタイム（毎寿命でランダム再生成）。");
		ImGui::Text("State: %s", (lightningTest_ && lightningTest_->IsActive()) ? "Active" : "Inactive");
		if (ImGui::Button("Spawn (camera forward 30u)")) {
			lightningTest_ = std::make_unique<LightningRuntime>();
			PrimitiveGenerator::LightningBoltParams lp{};
			lp.appearance.startWidth = kTestBoltWidth;
			lp.appearance.endWidth   = kTestBoltWidth;
			lp.appearance.planeCount = kTestBoltPlaneCount;
			lp.appearance.fadeStartLength = kTestBoltFadeLength;
			lp.appearance.fadeEndLength   = kTestBoltFadeLength;
			lp.appearance.startColor = { kTestBoltColorR, kTestBoltColorG, 1.0f, 1.0f };
			lp.appearance.endColor   = { kTestBoltColorR, kTestBoltColorG, 1.0f, 1.0f };
			lp.generations = kTestBoltGenerations;
			lp.maxOffsetRatio = kTestBoltMaxOffsetRatio;
			lp.branchProbability = kTestBoltBranchProbability;
			lp.branchLengthScale = kTestBoltBranchLengthScale;
			lightningTest_->Initialize(lp, DefaultTextures::kWhite, PrimitivePipeline::kBlendModeAdd);
			// 始終点
			if (camera_) {
				Vector3 camPos = camera_->GetTranslate();
				Vector3 fwd    = camera_->GetForward();
				Vector3 endP = { camPos.x + fwd.x * kTestBoltDistance, camPos.y + fwd.y * kTestBoltDistance, camPos.z + fwd.z * kTestBoltDistance };
				lightningTest_->SetEndpoints(camPos, endP);
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Stop")) {
			if (lightningTest_) {
				lightningTest_->Stop();
			}
		}
		ImGui::TextDisabled("※ 始終点はSpawn時のカメラに固定。動的追従の正式版はStorm Lock実装時に。");
	}

	if (stageStart_ && ImGui::CollapsingHeader("Stage Start (16 F3 / 18-3 IN)")) {
		stageStart_->OnImGui();
		if (ImGui::Button("Play From Descent (Phase)")) {
			stageStart_->BeginDescent(stageStart_->MakeDefaultHandoff());
			phase_ = prevPhase_ = Phase::kStageStart;
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Stage Start")) {
			changed = true;
		}
		ImGui::TextDisabled("コクピットの灯りは Hub.json（HUB の Hub Tuning で保存）");
	}
	if (cloudTopIntro_ && ImGui::CollapsingHeader("Cloud Top Intro (16 F6)")) {
		// レールを t=0 に戻し、HUB を通らずに来たときと同じ雲の上から流す
		if (ImGui::Button("Play From Cloud Top")) {
			Seek(0.0f);
			if (stageStart_) {
				stageStart_->BeginFromCloudTop();
				phase_ = prevPhase_ = Phase::kStageStart;
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Cloud Top")) {
			changed = true;
		}
		cloudTopIntro_->OnImGui();
		if (playerWings_ && ImGui::TreeNode("Player Wings")) {
			playerWings_->OnImGui();
			ImGui::TreePop();
		}
	}
	if (playerDeath_ && ImGui::CollapsingHeader("Player Death (19 G1)")) {
		// 調整用：HP は減らさず、終わってもゲームオーバーへ行かない（自機を元に戻す）。種類はいまのフェーズで決まる
		if (ImGui::Button("Preview Death")) {
			BeginPlayerDeath(true);
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel")) {
			playerDeath_->Cancel();
		}
		ImGui::SameLine();
		if (ImGui::Button("Save Player Death")) {
			changed = true;
		}
		playerDeath_->OnImGui();
	}
	// 賭ける画面（19 番 §4.7）ができるまで、ここで賭け分と難易度を決めて始める（§4.8）
	if (ImGui::CollapsingHeader("Ether State (19 G6)")) {
		GetGameSession()->GetEtherState()->OnImGui();
	}
	if (ImGui::CollapsingHeader("Difficulty Profile (19 5)")) {
		GetGameSession()->GetDifficultyProfile()->OnImGui();
	}
	if (ImGui::CollapsingHeader("Flight Unit (20 3)") && flightUnit_) {
		flightUnit_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Player Beam") && playerBeam_) {
		playerBeam_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Enemy Rig (27)") && enemyRig_) {
		enemyRig_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Enemy Beam (27)") && enemyBeam_) {
		enemyBeam_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Enemy Ball (27)") && enemyBall_) {
		enemyBall_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Launched Enemy (31)") && launchedEnemy_) {
		launchedEnemy_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Enemy Barrier (31)") && enemyBarrier_) {
		enemyBarrier_->OnImGui();
	}
	if (ImGui::CollapsingHeader("Main Weapon (20 1)")) {
		ImGui::Checkbox("Preview Blade (show without melee)##MainWeapon", &weaponBladePreview_);
		if (GetGameSession()->GetLoadoutState()->OnImGuiMainWeapon()) {
			RebuildMainWeaponModel();
		}
	}
	if (ImGui::CollapsingHeader("Shield (20 2)") && GetGameSession()->GetLoadoutState()->OnImGuiShield()) {
		RebuildShieldModel();
	}
	// ジャスト回避の分身（24 番 §11）：次の行動のクリップをスローで見せる速さと止めるコマ
	if (ImGui::CollapsingHeader("Just Dodge Clones (24 11)")) {
		changed |= ImGui::DragFloat("Preview Speed", &jdClonePreviewSpeed_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::SliderFloat4("Preview End (U/R/D/L)", jdClonePreviewEnd_, 0.0f, 1.0f, "%.2f");
	}
	// ジャスト回避の作り直し（24 番 §16）：案 A（分身）／案 B（カメラ）の切り替え・近接派生中の世界の速さ・UI とカメラの値。
	// 見せ方の切り替えは次のジャスト回避から効く
	if (ImGui::CollapsingHeader("Just Dodge (24 16)")) {
		const char* presentationItems[] = { "clones (A)", "camera (B)" };
		int presentation = IsJdCameraPresentation() ? 1 : 0;
		if (ImGui::Combo("Presentation", &presentation, presentationItems, IM_ARRAYSIZE(presentationItems))) {
			jdPresentation_ = (presentation == 1) ? JdPresentation::kCamera : JdPresentation::kClones;
			changed = true;
		}
		changed |= ImGui::DragFloat("Melee World Scale (0=stop)", &jdMeleeWorldScale_, 0.01f, 0.0f, 1.0f, "%.2f");
		if (ImGui::TreeNode("Menu##JustDodge")) {
			changed |= jdMenu_.OnImGui();
			ImGui::TreePop();
		}
		if (ImGui::TreeNode("Camera (B)##JustDodge")) {
			changed |= jdCameraPart_.OnImGui();
			ImGui::TreePop();
		}
	}
	// 自機のアニメ（25 番）：今の状態・JSON の読み直し・試し鳴らし
	if (ImGui::CollapsingHeader("Player Anim (25)")) {
		playerAnim_.OnImGui();
	}
	return changed;
}
#endif

void StagePlayScene::Initialize() {
	ResetRunRecords();

	// ゲームオーバー画面の「ボス戦からリトライ」要求とスナップショットを読み出す。
	// このアタリで再取得されるまではチェックポイントを無効化しておく
	// （ボス到達前に力尽きた新しいアタリへ前回の値が漏れないように）。
	const bool bossRetryRequested = GetGameSession()->GetBossRetryState()->ConsumeBossRetryRequest();
	const bool haveBossCheckpoint = GetGameSession()->GetBossRetryState()->HasCheckpoint();
	const int  ckPlayerHP         = GetGameSession()->GetBossRetryState()->GetCheckpointPlayerHP();
	const float ckSpecialGauge    = GetGameSession()->GetBossRetryState()->GetCheckpointSpecialGauge();
	GetGameSession()->GetBossRetryState()->ClearCheckpoint();

	CreateStageParts();

	// 調整値の読み込み（プレイヤー生成 / RailCamera 設定より前に行う）
	// 区間 StagePlay/* は差し替えの重さの内訳（SceneManager が profile.log の scene_phase 行に出す）
	{
		LOAD_PHASE("StagePlay/Tuning");
		LoadTuningFromJson();
	}

	// HUB から渡された値は必ずここで取って捨てる（リトライなどで古い値を拾わないように）
	StageStartHandoff handoff;
	const bool fromHub = StageStartHandoff::Take(handoff);
	// HUB の降下の続き（③IN）から始めるときは、降下に要らない物の初期化を降下中のフレームへ回す（16 番 F7 C'）
	const bool deferRest = fromHub && !handoff.skipToCloudTop && !bossRetryRequested
		&& FindCommandLineValue(L"--bench-hold").empty();
	deferredInit_.clear();
	deferredInitNext_ = 0;
	deferredInitActive_ = false;
	deferredInitFrames_ = 0;
	deferredInitWallMs_ = 0.0;

	InitializeCameraAndSky();

	InitializeRailCloudsAndStart();

	phase_ = Phase::kRail;
	prevPhase_ = Phase::kRail;
	landingTimer_ = 0.0f;
	paused_ = false;
	SoundManager::GetInstance()->Play2DSoundLooped("bgm_stage", kBgmVolume);

	QueueDeferredPartSteps();
	QueueDeferredSceneSteps();
	// 「ボス戦からリトライ」：Rail/Landing を飛ばしてボス戦開始時点のHP・必殺技ゲージへ復元する。
	// prevPhase_ は Phase::kRail のまま（上で設定済み）なので、Update() 初回のフェーズ遷移エッジ検出で
	// bossStage_->Enter() が自動的に走る。（後回しにするのは HUB から来たときだけなのでここは必ず Initialize の中）
	if (bossRetryRequested && haveBossCheckpoint) {
		deferredInit_.push_back({ "StagePlay/BossRetry", [this, ckPlayerHP, ckSpecialGauge]() {
			if (!player_) {
				return true;
			}
			phase_ = Phase::kBoss;
			HP& hp = Gameplay::Of(player_).GetHP();
			hp.currentHP = std::clamp(ckPlayerHP, 0, hp.maxHP);
			specialGauge_ = std::clamp(ckSpecialGauge, 0.0f, specialGaugeMax_);
			return true;
		} });
	}
	if (!deferRest) {
		CompleteDeferredInit();
	}

	BeginStageStartSequence(fromHub, handoff);

	// 自機の姿勢（ボス戦からのリトライは Stand）
	if (deferRest) {
		// 配置（SceneJson）がレールを本物に差し替えるので、射出口の向こうの雲の上の位置も取り直す
		deferredInit_.push_back({ "StagePlay/PlayerPose", [this]() {
			if (railStage_ && stageStart_) {
				stageStart_->SetSkyAnchor(railStage_->SampleCameraPathAtSec(0.0f));
			}
			ApplyPlayerPose();
			return true;
		} });
		deferredInitActive_ = true;
		deferredInitSkipFrame_ = true;
	}
	else {
		ApplyPlayerPose();
	}

	// --bench-hold <秒>：その秒へシークしてレールを止める（同じ画面のまま GPU 時間を測る用）
	if (const std::wstring w = FindCommandLineValue(L"--bench-hold"); !w.empty()) {
		benchHoldSec_ = static_cast<float>(std::wcstod(w.c_str(), nullptr));
		Seek(benchHoldSec_);
	}
}

void StagePlayScene::ResetRunRecords() {
	Game::GetPostEffect()->ResetEffects();
	// 画面の水滴の値（川・雲の縦穴の 2 組）。ResetEffects で既定に戻るので、ここで読み直す
	Game::GetPostEffect()->screenDroplet_->LoadSettings("Resources/Json/Tuning/ScreenDroplet.json");

	// スコアをリセット（再ロード時の累積防止）
	GetGameSession()->GetScoreManager()->Reset();
	// 手に入れたアイテムとエーテルの集計も（リザルトが読む。22_ItemDrop.md）
	GetGameSession()->GetLootLedger()->Reset();
	lootLog_.Clear();
	// クリアタイムと撃破の瞬間のキャプチャ（リザルトが読む。23_StageClear.md §2・§3）。
	// ボス戦からのリトライでもここを通るので、タイムはその回の分だけになる
	GetGameSession()->GetStageClearRecord()->ResetForNewRun();
	clearSeq_.Reset();
	bossIntro_.Reset();
	bossFinisher_.Reset();
}

void StagePlayScene::CreateStageParts() {
	// RailStagePart を先に construct（LoadTuningFromJson が内部で railStage_->LoadFromJson を呼ぶため）。
	railStage_ = std::make_unique<RailStagePart>();
	// StageEnvironment も同様（LoadTuningFromJson で root["sections"] を読む）。
	// Skybox の紐付けは実体が出来てから Initialize() で行う。
	stageEnv_ = std::make_unique<StageEnvironment>();
	// スタート演出も同様（LoadTuningFromJson で root["stageStart"] を読む）
	stageStart_ = std::make_unique<StageStartPart>();
	cloudTopIntro_ = std::make_unique<CloudTopIntro>();
	playerWings_ = std::make_unique<PlayerWingUnit>();
	playerDeath_ = std::make_unique<PlayerDeathPart>();
	flightUnit_ = std::make_unique<FlightUnitPart>();
	// 自機のビーム（チャージ射撃・ファンネル大）。調整値は Resources/Json/Tuning/PlayerBeam.json
	playerBeam_ = std::make_unique<PlayerBeamPart>();
	playerBeam_->Initialize(this);
	// 敵の部品・ビーム・球（27_EnemyModels.md）。調整値は Resources/Json/Tuning/EnemyRig.json / EnemyBeam.json / EnemyBall.json
	enemyRig_ = std::make_unique<EnemyRigPart>();
	enemyRig_->Initialize(this);
	enemyBeam_ = std::make_unique<EnemyBeamPart>();
	enemyBeam_->Initialize(this);
	enemyBall_ = std::make_unique<EnemyBallPart>();
	enemyBall_->Initialize(this, enemyRig_.get());
	// 吹っ飛ばし（31 番 §3）。調整値は Resources/Json/Tuning/LaunchedEnemy.json
	launchedEnemy_ = std::make_unique<LaunchedEnemyPart>();
	launchedEnemy_->Initialize(this);
	// バリアの敵（31 番 §7）。調整値は Resources/Json/Tuning/EnemyBarrier.json
	enemyBarrier_ = std::make_unique<EnemyBarrierPart>();
	enemyBarrier_->Initialize(this, enemyBall_.get());
	enemyBall_->SetPartners(launchedEnemy_.get(), enemyBarrier_.get());
	launchedEnemy_->SetPartners(enemyBall_.get(), enemyBarrier_.get());
	// 近接コンボ（24 番）。技の表は Resources/Json/Tuning/MeleeCombo.json
	meleeCombo_.Initialize(this);
	// 道中の緩急（33 番）。調整値は Resources/Json/Tuning/Pacing.json、山と解放の印は Resources/Json/Pacing/stage1_pacing.json
	pacing_.Initialize();
	playerAnim_.Initialize(player_);
	// ストリーミングの時刻表（LoadTuningFromJson で root["streaming"] を読む。配置を読む前に要る＝どれを後回しにするか）
	streaming_ = std::make_unique<StageStreaming>();
	streaming_->Initialize(this, "STAGEPLAY");
}

void StagePlayScene::InitializeCameraAndSky() {
	camera_ = std::make_unique<Camera>();
	camera_->SetTranslate({ 0.0f, 0.0f, -kInitialCameraBackZ });
	camera_->SetRotate({ 0.0f, 0.0f, 0.0f });
	// Camera の既定は near=0.1 / far=100。100m 先までしか描画されないので明示的に広げる。
	camera_->SetNearClip(cameraNearClip_);
	camera_->SetFarClip(cameraFarClip_);
	GetObject3DManager()->SetDefaultCamera(camera_.get());
	baseFovY_ = camera_->GetFovY();   // 精密射撃モードのズーム基準（通常時 FovY）

	GetSkyboxManager()->SetDefaultCamera(camera_.get());

	// Skybox 生成（平常時の空。LoadTuningFromJson 後なので保存値が反映される）
	LoadProfiler::GetInstance()->BeginPhase("StagePlay/SkyEnv");
	skybox_ = std::make_unique<Skybox>();
	skybox_->Initialize(GetSkyboxManager(), GetDxCore(), defaultSkyboxPath_);
	skybox_->SetColor(skyboxTint_);  // 保存済みの常時着色を適用
	GetObject3DManager()->SetEnvironmentTexture(defaultSkyboxPath_);

	// 道中の環境セクション。Cubemap が切り替わったら環境マップも追従させる。
	stageEnv_->Initialize(skybox_.get(), GetObject3DManager(), [this](const std::string& path) {
		if (GetObject3DManager()) {
			GetObject3DManager()->SetEnvironmentTexture(path);
		}
	});
	stageEnv_->InitializeClouds(GetDxCore());
	stageEnv_->Reset(0.0f);   // ステージ先頭のセクションを即時適用（セクション0件なら無効果）
	LoadProfiler::GetInstance()->EndPhase("StagePlay/SkyEnv");
}

void StagePlayScene::InitializeRailCloudsAndStart() {
	// STG（Rail）専用ロジック一式の初期化（レールカメラ用スプライン・向きキー・Wave定義ロード）。
	// LoadTuningFromJson() で読み込み済みの speed/rotKeys を使ってセットアップする。
	{
		LOAD_PHASE("StagePlay/RailStage");
		railStage_->Initialize(this, camera_.get());
	}

	// 雲海のレイマーチ。降下の縦穴はシーン読み込みでレールが本物に差し替わった後に RebuildCloudShaft で拾い直す
	{
		LOAD_PHASE("StagePlay/RaymarchClouds");
		// 雲の RT は描画解像度ではなく UI の仮想解像度（1600×900）× 倍率で作る。
		// 描画解像度を上げても雲の重さは据え置き（合成は UV で引くので RT の大きさが違っても合う）
		stageEnv_->InitializeRaymarchClouds(GetDxCore(), GetSRVManager(),
			WindowsApplication::kUIWidth, WindowsApplication::kUIHeight, {});
		RebuildCloudShaft();
		// --no-raymarch-clouds：雲海なしで起動（run_cloud_bench.py で雲あり/なしを比べる用）
		if (std::wstring(::GetCommandLineW()).find(L"--no-raymarch-clouds") != std::wstring::npos) {
			CloudRaymarcher* raymarcher = stageEnv_->GetCloudRaymarcher();
			CloudRaymarcher::Params params = raymarcher->GetParams();
			params.enabled = false;
			raymarcher->SetParams(params);
		}
	}

	// スタート演出（カタパルト。施設はワールドの離れた所に置く）。コクピットの灯りは HUB と同じ値（Hub.json）
	{
		LOAD_PHASE("StagePlay/StageStart");
		stageStart_->Initialize(this, camera_.get(), GetObject3DManager(), GetDxCore(), GetSkinningComputeManager(), GetSRVManager());
	}
	{
		constexpr const char* kHubTuningPath = "Resources/Json/Tuning/Hub.json";
		JsonValue hub;
		if (JsonTuning::LoadFile(kHubTuningPath, hub)) {
			const JsonValue& hubRoot = hub;
			stageStart_->LoadCockpitTuning(hubRoot["cockpitLighting"]);
		}
	}
}

void StagePlayScene::QueueDeferredPartSteps() {
	// ここから下は降下に要らない物。並びは今までの Initialize と同じ（後の段は前の段の結果を使う）
	// 三人称で映すカタパルトの機体（一人称の降下では映らない。止まってから V で三人称にできる）
	deferredInit_.push_back({ "StageStart/Mech", [this]() {
		stageStart_->InitializeMech(GetObject3DManager(), GetSkinningComputeManager(), GetDxCore(), GetSRVManager());
		return true;
	} });
	// 必殺技（Shatterline は崩壊の破片レンダラ＝キャプチャ反転の 3D 片も作る）
	deferredInit_.push_back({ "StagePlay/SpecialMoves", [this]() {
		stormLock_.Initialize(this, camera_.get());
		shatterline_.Initialize(this, camera_.get());
		shatterline_.InitializeRenderer(GetDxCore(), PrimitivePipeline::GetInstance()->GetSRVManager());
		return true;
	} });
	// Boss（ボス戦）専用ロジックの初期化。突入までは何もスポーンしない（Enter で生成）。
	deferredInit_.push_back({ "StagePlay/BossStage", [this]() {
		bossStage_ = std::make_unique<BossStagePart>();
		bossStage_->Initialize(this, camera_.get());
		return true;
	} });
	// ボス戦の床。PSO 等はここで作っておき、ボス戦突入時にカクつかせない
	deferredInit_.push_back({ "StagePlay/BossWater", [this]() {
		bossWater_ = std::make_unique<BossArenaWater>();
		bossWater_->Initialize(GetDxCore(), GetSRVManager(), GetObject3DManager());
		bossWater_->LoadTuning(LoadStagePlayTuningSection("bossWater"));
		return true;
	} });
	// ボスの必殺技 GravityOrb：岩を読んでボロノイで割り、描画を用意する（ボス戦の途中で割らない）
	deferredInit_.push_back({ "StagePlay/BossGravityOrb", [this]() {
		gravityOrb_ = std::make_unique<BossGravityOrb>();
		gravityOrb_->Initialize(GetDxCore(), GetSRVManager(), GetObject3DManager(), this);
		return true;
	} });
	// 大河の水面。PSO 等はここで作り、川のデータは雲の中（loadStartSec）で別スレッドから読む
	deferredInit_.push_back({ "StagePlay/RiverWater", [this]() {
		riverWater_ = std::make_unique<RiverWater>();
		riverWater_->Initialize(GetDxCore(), GetSRVManager(), GetObject3DManager(), stageEnv_->GetCloudLayer());
		return true;
	} });
	// 自機の羽根（雲の上で展開し、レールの間は付けたまま。ボス戦では収納）
	deferredInit_.push_back({ "StagePlay/PlayerWings", [this]() {
		playerWings_->Initialize(GetObject3DManager(), GetSkinningComputeManager(), GetDxCore(), GetSRVManager());
		return true;
	} });
	// 死亡演出の昇る糸のメッシュ
	deferredInit_.push_back({ "StagePlay/PlayerDeath", [this]() {
		playerDeath_->Initialize(this);
		return true;
	} });
	// 飛行ユニット（ファンネル・バリアの形とクールタイムのバー。20_Loadout.md §3）
	deferredInit_.push_back({ "StagePlay/FlightUnit", [this]() {
		flightUnit_->Initialize(this, camera_.get(), GetSpriteManager(), GetObject3DManager(), GetDxCore());
		return true;
	} });
	deferredInit_.push_back({ "StagePlay/UI", [this]() {
		if (GetSpriteManager()) {
			pauseDimSprite_ = std::make_unique<SpriteInstance>();
			pauseDimSprite_->Initialize(GetSpriteManager(), DefaultTextures::kWhite, "PauseDim");
			pauseDimSprite_->SetPosition({ 0.0f, 0.0f });
			pauseDimSprite_->SetSize({ static_cast<float>(WindowsApplication::kUIWidth),
				static_cast<float>(WindowsApplication::kUIHeight) });
			pauseDimSprite_->SetColor({ 0.0f, 0.0f, 0.0f, kPauseDimAlpha });
			pauseDimSprite_->Update();
		}
		CreateBossHpBarUI();
		// ジャスト回避の UI（ひし形の並び：上＝Y 強斬り／右＝B 斬り／下＝A 回避／左＝X 回復。24 番 §16.2）
		jdMenu_.Initialize(GetSpriteManager(), {
			static_cast<int>(Action::kMeleeStrong), static_cast<int>(Action::kMeleeWeak),
			static_cast<int>(Action::kDodge), static_cast<int>(Action::kHeal) });
		return true;
	} });
	// レティクル（UI と合わせると 1 フレームで 13 ms かかっていたので分ける）
	deferredInit_.push_back({ "StagePlay/Reticle", [this]() {
		reticle_ = std::make_unique<Reticle>();
		reticle_->Initialize(GetSpriteManager());
		// JSON から読み込んだ外側オフセット範囲・サイズ範囲を Reticle に初期反映
		reticle_->SetLockOnSizeClampOutside(reticleOuterMinPx_, reticleOuterMaxPx_);
		reticle_->SetOuterSizeClamp(reticleOuterSizeMinPx_, reticleOuterSizeMaxPx_);
		reticleBaseStickSpeed_ = reticle_->GetStickSpeed();   // 精密射撃モードの感度低下の基準
		return true;
	} });
}

void StagePlayScene::QueueDeferredSceneSteps() {
	// 配置（StagePlay.json）：読む → 数個ずつ作る → 自機と武器 → レールと雲の縦穴 → HP の UI（後回しのときは別々のフレーム）
	deferredInit_.push_back({ "StagePlay/SceneJsonRead", [this]() {
		deferredSceneLoaded_ = false;
		std::string autoLoadPath = "Resources/Json/Scenes/StagePlay.json";
		// --scene-json <パス>：配置を差し替えて起動（板の雲を N 枚に増やした計測用シーンなど）。パスは ASCII 前提
		if (const std::wstring w = FindCommandLineValue(L"--scene-json"); !w.empty()) {
			autoLoadPath.clear();
			for (wchar_t c : w) autoLoadPath.push_back(static_cast<char>(c));
		}
		if (std::filesystem::exists(autoLoadPath)) {
			deferredSceneLoaded_ = BeginSceneLoadFromJson(autoLoadPath);
		}
		return true;
	} });
	deferredInit_.push_back({ "StagePlay/SceneJsonApply", [this]() {
		constexpr double kSceneApplyBudgetMs = 4.0;
		return ApplySceneLoadStep(kSceneApplyBudgetMs);
	} });
	deferredInit_.push_back({ "StagePlay/SceneJsonPlayer", [this]() {
		// 最初から置く地形の吸着の索引を裏で作り始める（streamGroup 付きの物は作った時に CreateStreamGroup で）
		SurfaceSnap::Prewarm(GetDynamicObjects());
		// 配置を読んだときは OnAfterSceneLoad と同じ（自機を貼り直す）。読めなかったときは既定の自機のプレハブ
		if (deferredSceneLoaded_) {
			RelinkPlayerAfterSceneLoad();
		}
		if (!player_) {
			player_ = dynamic_cast<AnimatedObject3DInstance*>(InstantiatePrefab("player", { 0.0f, 0.0f, 0.0f }));
			if (player_) {
				player_->SetName("Player");
			}
		}

		// 武器（ボーンソケット追従）：構成は player の WeaponParams コンポーネント（プレハブ由来）から読む。
		// プレハブに weapon ブロックが無ければ既定値をコンポーネントへ seed し、Inspector で編集→
		// プレイヤーの "Save as Prefab" で player.json に永続化できるようにする（リロードで初期化されない）。
		if (player_) {
			WeaponParams wp = Gameplay::Of(player_).GetWeaponParams();
			if (wp.modelFile.empty()) {
				wp.enabled         = true;
				wp.bone            = "mixamorig:RightHand";
				// 仮：手から突き出す細長い刃（playerBullet=0.5角の立方体を scale.z=6 で約3units の刃に）。
				wp.offsetScale     = { kTempBladeThickness, kTempBladeThickness, kTempBladeLength };
				wp.offsetRotate    = { 0.0f, 0.0f, 0.0f };
				wp.offsetTranslate = { 0.0f, 0.0f, kTempBladeOffsetZ };
				wp.modelDir        = "Resources/Models/Player/Bullet";
				wp.modelFile       = "playerBullet.mesh";
				Gameplay::Of(player_).SetWeaponParams(wp);
			}
			RebuildMainWeaponModel();
			RebuildShieldModel();
		}
		return true;
	} });
	deferredInit_.push_back({ "StagePlay/SceneJsonRail", [this]() {
		if (deferredSceneLoaded_) {
			RebindRailAfterSceneLoad();
		}
		return true;
	} });
	deferredInit_.push_back({ "StagePlay/SceneJsonUI", [this]() {
		// HP・ゲージの UI（配置を読んだときは OnAfterSceneLoad と同じ。読めなかったときも作る）
		RebuildUiAfterSceneLoad();
		return true;
	} });
	// Wave で出る敵（と撃つ弾）のモデルを先に読む。初めて出た時の読み込みで止まらないように
	// （11 秒の最初の敵で 46ms＝14 番 §4.7）。1 フレームに 1 プレハブずつ
	deferredInit_.push_back({ "StagePlay/WavePrefabs", [this, names = std::vector<std::string>{}, next = size_t{ 0 }, collected = false]() mutable {
		if (!collected) {
			if (railStage_) {
				names = railStage_->CollectWavePrefabs();
			}
			collected = true;
		}
		if (next < names.size()) {
			PreloadPrefabModels({ names[next++] });
		}
		return next >= names.size();
	} });
}

void StagePlayScene::BeginStageStartSequence(bool fromHub, const StageStartHandoff& handoff) {
	// スタート演出。HUB から来たら③IN の降下から、HUB を通らずに来たら（リトライ・デバッグの直接開始）雲の上から
	// （2026-10-18 ユーザー決定）。ボス戦からのリトライはスタート演出なし
	LOAD_PHASE("StagePlay/StageStartBegin");
	// 射出口の向こうに見せる雲の上＝レールの t=0 のカメラ位置（雲の上の場面 S4 と同じ景色）
	if (railStage_) {
		stageStart_->SetSkyAnchor(railStage_->SampleCameraPathAtSec(0.0f));
	}
	if (phase_ != Phase::kBoss) {
		if (fromHub && handoff.skipToCloudTop) {
			// HUB の降下中にスキップした：雲の上から（白フェードが開く）
			stageStart_->BeginFromCloudTop();
		}
		else if (fromHub) {
			stageStart_->BeginDescent(handoff);
		}
#ifdef _DEBUG
		else if (stageStart_->GetDebugStart() == StageStartPart::DebugStart::kDescent) {
			stageStart_->BeginDescent(stageStart_->MakeDefaultHandoff());
		}
		else if (stageStart_->GetDebugStart() == StageStartPart::DebugStart::kInspection) {
			stageStart_->BeginInspection(stageStart_->MakeDefaultHandoff());
		}
#endif
		else {
			stageStart_->BeginFromCloudTop();
		}
		phase_ = Phase::kStageStart;
		prevPhase_ = Phase::kStageStart;
	}
}

void StagePlayScene::RunDeferredInitStep() {
	const DeferredInitStep& step = deferredInit_[deferredInitNext_];
	const double start = LoadProfiler::NowMs();
	const size_t phaseBegin = LoadProfiler::GetInstance()->GetPhases().size();
#ifdef _DEBUG
	// 降下中のフレームで読んだ物も先読みのマニフェストに足す（Initialize の外なので SceneManager の記録に入らない）
	if (deferredInitActive_) {
		ScenePreloader::GetInstance()->BeginRecording();
	}
#endif
	bool stepDone = true;
	{
		LOAD_PHASE(step.name);
		stepDone = step.run();
	}
	if (stepDone) {
		++deferredInitNext_;
	}
#ifdef _DEBUG
	if (deferredInitActive_) {
		ScenePreloader::GetInstance()->EndRecording("STAGEPLAY");
	}
#endif
	const double ms = LoadProfiler::NowMs() - start;
	if (deferredInitActive_) {
		deferredInitWallMs_ += ms;
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kProfile, SessionLogger::Level::kInfo,
			std::format("LOAD kind=deferred_step scene=STAGEPLAY name={} frame={} wall_ms={:.2f}", step.name, deferredInitFrames_, ms));
		// 段の中で閉じた区間（SceneJson/* など。段そのものの区間は上の行と同じなので除く）
		const auto& phases = LoadProfiler::GetInstance()->GetPhases();
		for (size_t i = phaseBegin; i < phases.size(); ++i) {
			if (phases[i].name == step.name) {
				continue;
			}
			SessionLogger::GetInstance()->Write(SessionLogger::Category::kProfile, SessionLogger::Level::kInfo,
				std::format("LOAD kind=deferred_phase scene=STAGEPLAY step={} name={} wall_ms={:.2f}", step.name, phases[i].name, phases[i].wallMs));
		}
	}
}

void StagePlayScene::UpdateDeferredInit(double budgetMs) {
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateDeferredInit");
	const double start = LoadProfiler::NowMs();
	do {
		RunDeferredInitStep();
	} while (HasDeferredInit() && LoadProfiler::NowMs() - start < budgetMs);
	++deferredInitFrames_;
	if (!HasDeferredInit() && deferredInitActive_) {
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kProfile, SessionLogger::Level::kInfo,
			std::format("LOAD kind=deferred_init scene=STAGEPLAY frames={} wall_ms={:.2f}", deferredInitFrames_, deferredInitWallMs_));
		deferredInitActive_ = false;
	}
}

void StagePlayScene::CompleteDeferredInit() {
	if (!HasDeferredInit()) {
		return;
	}
	while (HasDeferredInit()) RunDeferredInitStep();
	if (deferredInitActive_) {
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kProfile, SessionLogger::Level::kInfo,
			std::format("LOAD kind=deferred_init scene=STAGEPLAY frames={} wall_ms={:.2f} completed_early=1", deferredInitFrames_, deferredInitWallMs_));
		deferredInitActive_ = false;
	}
}

void StagePlayScene::Finalize() {
	// 道中の緊張度の記録（33 番）を、レールの途中で抜けた時も書いておく
	pacing_.FinishRun();
	StopAllPlayerBeams();
	ClearEnemyRigs();
	// 画面の水滴は PostEffect（シーンをまたいで残る）にあるので消しておく
	if (auto* pe = Game::GetPostEffect(); pe && pe->screenDroplet_) {
		pe->screenDroplet_->Clear();
	}
	// 必殺技関連の GPU リソースを破棄する前に GPU 完了を待つ。
	// （ウィンドウ閉じ等でシーンが落ちる際、command list がまだ参照中の resource を
	//   解放すると D3D12 OBJECT_DELETED_WHILE_STILL_IN_USE になる）
	if (GetDxCore()) {
		GetDxCore()->WaitForGpu();
	}
	// スタート演出のポイントライト・共有のマテリアル（コクピット・液晶）を返す
	if (stageStart_) {
		stageStart_->Finalize();
	}
	// Object3DManager はシーンをまたいで生きているので、フォグを必ず切って返す
	// （切らないと DemoScene 等に StagePlay の霧が残る）。
	if (GetObject3DManager()) {
		GetObject3DManager()->DisableFog();
	}
	// 雲も同じ理由で外す（CloudLayer は stageEnv_ と一緒に消える）
	if (stageEnv_) {
		stageEnv_->Finalize();
	}
	if (playerDeath_) {
		playerDeath_->Finalize();
	}
	// EffectManager は全シーン共通で、Update するのはステージ等の一部のシーンだけ。残すと次のシーン
	// （ゲームオーバー等）で止まったまま描かれ、ボスの攻撃の歪み（Distortion）が画面に掛かり続ける
	if (auto* em = EffectManager::GetInstance()) {
		em->StopAll();
	}
	SoundManager::GetInstance()->Stop2DSound("bgm_stage");
	SoundManager::GetInstance()->Stop2DSound("bgm_boss");
	stormLock_.Finalize();
	shatterline_.Finalize();
	if (gravityOrb_) {
		gravityOrb_->Finalize();
		gravityOrb_.reset();
	}
	// 地形の吸着の索引（裏で作っている途中なら終わるのを待つ）
	SurfaceSnap::ClearCache();
}

size_t StagePlayScene::CreateStreamGroup(const std::string& group) {
	const size_t count = LoadStreamGroup(group);
	// 作った地形の吸着の索引を裏で作り始める（谷の地形は 140 万三角形あり、砲台が初めて出た時に 2 秒止まっていた）
	SurfaceSnap::Prewarm(GetDynamicObjects());
	return count;
}

bool StagePlayScene::IsPlayerAttacking(InputActionMap* actions) const {
	// 最後に撃つ／近接を出してから moveStateDelay_ 秒以内と、近接の発生〜後隙中を「攻撃中」とみなす。
	// チャージは射撃ボタンを離している間に進むので数えない（チャージしながら移動状態で動ける）
	(void)actions;
	return timeSinceAttack_ < moveStateDelay_ || meleeCombo_.IsLocked();
}

void StagePlayScene::ApplyCameraIdleSway(float dt) {
	// World 停止中（ポーズ / Aim オーサリング等）は揺らさない。オーサリング値に揺れが混ざるのを防ぐ
	if (!camera_ || !idleSwayEnabled_ || dt <= 0.0f) {
		return;
	}
	idleSwayTime_ += dt * idleSwaySpeed_;
	const float t = idleSwayTime_;

	// 軸ごとに周期と位相をずらした sin を重ね、規則的に見えないうねりにする
	const Vector3 rot = camera_->GetRotate();
	camera_->SetRotate({
		rot.x + idleSwayRotAmp_.x * std::sin(t * kIdleSwayFreqPitch),
		rot.y + idleSwayRotAmp_.y * std::sin(t * kIdleSwayFreqYaw + kIdleSwayPhaseYaw),
		rot.z + idleSwayRotAmp_.z * std::sin(t * kIdleSwayFreqRoll + kIdleSwayPhaseRoll),
	});

	const Matrix4x4 camRot = MakeCameraRotateMatrix(camera_->GetRotate());
	const float lift = idleSwayPosAmp_ * std::sin(t * kIdleSwayFreqLift + kIdleSwayPhaseLift);
	const Vector3 pos = camera_->GetTranslate();
	camera_->SetTranslate({
		pos.x + camRot.m[1][0] * lift,
		pos.y + camRot.m[1][1] * lift,
		pos.z + camRot.m[1][2] * lift,
	});
}

void StagePlayScene::CreateBossHpBarUI() {
	if (!GetSpriteManager()) {
		return;
	}
	// 発狂ラインはボスの行動と同じ値（BossAttack.json）から取る
	bossRageMarkRatio_ = BossStateMachine::LoadTuning().rageHpRatio;
	auto make = [&](const char* name, const Vector4& color) {
		auto s = std::make_unique<SpriteInstance>();
		s->Initialize(GetSpriteManager(), DefaultTextures::kWhite, name);
		s->SetColor(color);
		return s;
	};
	bossHpBarBack_     = make("BossHpBarBack",  bossHpBackColor_);
	bossHpBarDelay_    = make("BossHpBarDelay", bossHpDelayColor_);
	bossHpBarFill_     = make("BossHpBarFill",  bossHpFillColor_);
	bossHpBarRageMark_ = make("BossHpBarRage",  bossHpRageMarkColor_);

	bossLockOnMarker_ = std::make_unique<BossLockOnMarker>();
	bossLockOnMarker_->Initialize(GetSpriteManager());
	bossLockOnMarker_->LoadTuning(LoadStagePlayTuningSection("bossLockOnMarker"));

	bossStunBar_ = std::make_unique<BossStunBar>();
	bossStunBar_->Initialize(GetSpriteManager());
	bossCounterRing_ = std::make_unique<BossCounterRing>();
	bossCounterRing_->Initialize(GetSpriteManager());
	bossFinisher_.Initialize(GetSpriteManager());
}

void StagePlayScene::UpdateBossStunUI(float dt) {
	if (phase_ != Phase::kBoss || !bossStage_ || !bossStunBar_ || !bossCounterRing_) {
		return;
	}
	const BossStunGauge& stun = bossStage_->GetStunGauge();
	const float downRatio = bossStage_->GetDownRemainRatio();
	const bool down = downRatio >= 0.0f;
	const float left = (static_cast<float>(WindowsApplication::kUIWidth) - bossHpBarWidth_) * 0.5f;
	bossStunBar_->Update(dt, down ? downRatio : stun.GetRatio(), down, { left, bossHpBarPosY_ + bossHpBarHeight_ },
		bossHpBarWidth_, stun.GetBarParams());
	const BossCounter& counter = bossStage_->GetCounter();
	bossCounterRing_->Update(counter.GetCue().active, counter.IsOpen(), counter.GetCue().secondsToHit, counter.GetCue().pos, camera_.get(), counter.GetRingParams());
}

void StagePlayScene::UpdateBossLockOnMarker(float dt) {
	if (!bossLockOnMarker_) {
		return;
	}
	const bool show = phase_ == Phase::kBoss && bossStage_ && !clearSeq_.IsActive() && !IsPlayerDying();
	IImGuiEditable* boss = show ? bossStage_->GetBossEntity() : nullptr;
	const Vector3* bossPos = boss ? boss->GetEditableTranslate() : nullptr;
	// 部位ロック中はロックした部位に出す（レティクルは遅れて付いてくる方。30 番 §3.1.2）
	Vector3 partPos{ 0.0f, 0.0f, 0.0f };
	if (bossPos && bossStage_->IsPartLockActive()) {
		partPos = bossStage_->GetLockedPartAimPoint();
		bossPos = &partPos;
	}
	if (bossStage_ && bossStage_->ConsumePartRetarget()) {
		bossLockOnMarker_->RestartEngage();
	}
	bossLockOnMarker_->Update(dt, bossPos && bossStage_->IsLockOn(), bossPos, camera_.get());
}

void StagePlayScene::UpdateBossHpBarUI(float dt) {
	bossHpBarVisible_ = false;
	if (phase_ != Phase::kBoss || !bossStage_ || !bossHpBarFill_) {
		return;
	}
	IImGuiEditable* boss = bossStage_->GetBossEntity();
	if (!boss) {
		return;
	}
	const HP& hp = Gameplay::Of(boss).GetHP();
	if (!hp.enabled || hp.maxHP <= 0) {
		return;
	}
	bossHpBarVisible_ = true;

	bossHpRatio_ = (std::clamp)(static_cast<float>(hp.currentHP) / static_cast<float>(hp.maxHP), 0.0f, 1.0f);
	// 遅延ゲージは減った分だけ遅れて追う（回復方向は即時）
	if (bossHpDelayRatio_ < bossHpRatio_) {
		bossHpDelayRatio_ = bossHpRatio_;
	} else {
		bossHpDelayRatio_ = (std::max)(bossHpRatio_, bossHpDelayRatio_ - bossHpDelaySpeed_ * dt);
	}

	const float w = bossHpBarWidth_;
	const float h = bossHpBarHeight_;
	const float left = (static_cast<float>(WindowsApplication::kUIWidth) - w) * 0.5f;
	const float top = bossHpBarPosY_;
	constexpr float kFrame = 3.0f;

	bossHpBarBack_->SetPosition({ left - kFrame, top - kFrame });
	bossHpBarBack_->SetSize({ w + kFrame * 2.0f, h + kFrame * 2.0f });
	bossHpBarDelay_->SetPosition({ left, top });
	bossHpBarDelay_->SetSize({ w * bossHpDelayRatio_, h });
	bossHpBarFill_->SetPosition({ left, top });
	bossHpBarFill_->SetSize({ w * bossHpRatio_, h });
	// 発狂後はゲージ色を変えて「本気モード」を示す
	const bool rage = bossHpRatio_ <= bossRageMarkRatio_;
	bossHpBarFill_->SetColor(rage ? bossHpRageFillColor_ : bossHpFillColor_);
	// 色は ImGui で変えたらすぐ見えるよう毎フレーム入れる
	bossHpBarBack_->SetColor(bossHpBackColor_);
	bossHpBarDelay_->SetColor(bossHpDelayColor_);
	bossHpBarRageMark_->SetColor(bossHpRageMarkColor_);
	bossHpBarRageMark_->SetPosition({ left + w * bossRageMarkRatio_ - 1.0f, top - kFrame });
	bossHpBarRageMark_->SetSize({ bossHpRageMarkWidth_, h + kFrame * 2.0f });

	bossHpBarBack_->Update();
	bossHpBarDelay_->Update();
	bossHpBarFill_->Update();
	bossHpBarRageMark_->Update();
}

void StagePlayScene::UpdateStageClearCapture() {
	// 撃破のフレームに頼んだ 1 枚（PostEffect::RequestStillCapture）は、その Draw で撮れている。
	// RT は PostEffect が持ち、シーンをまたいで残る。名前を付けて登録し直して、リザルトへ「有る」と渡す
	auto* pe = Game::GetPostEffect();
	if (!pe || !pe->ConsumeStillCaptureDone()) {
		return;
	}
	RenderTexture* rt = pe->GetStillCaptureRT();
	if (!rt) {
		return;
	}
	constexpr const char* kCaptureName = "StageClearCapture";
	TextureManager::GetInstance()->RegisterExternalTexture(kCaptureName, rt->GetResource(), rt->GetSRVIndex());
	GetGameSession()->GetStageClearRecord()->SetCapture(kCaptureName, rt->GetSRVIndex(), rt->GetWidth(), rt->GetHeight());
}

void StagePlayScene::DrawBossHpBarUI() {
	if (!bossHpBarVisible_ || phase_ != Phase::kBoss) {
		return;
	}
	bossHpBarBack_->Draw();
	bossHpBarDelay_->Draw();
	bossHpBarFill_->Draw();
	bossHpBarRageMark_->Draw();

	// ラベルは下のスコア表示と同じ Flush でまとめて描く
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}
	const float left = (static_cast<float>(WindowsApplication::kUIWidth) - bossHpBarWidth_) * 0.5f;
	tr->DrawText("BOSS", { left, bossHpBarPosY_ - kBossLabelOffsetY }, kBossLabelScale, { 1.0f, 1.0f, 1.0f, 1.0f }, kTextOutline, { 0.0f, 0.0f, 0.0f, 1.0f });
}

void StagePlayScene::OpenPauseMenu() {
	CompleteDeferredInit();   // ポーズメニューの暗幕・レティクルなどを使う
	paused_ = true;
	SetPauseView(PauseView::kMain);
	if (pauseDimSprite_) {
		pauseDimSprite_->Update();
	}
}

void StagePlayScene::ClosePauseMenu() {
	paused_ = false;
	pauseView_ = PauseView::kMain;
	controlGuide_.Close();
}

void StagePlayScene::SetPauseView(PauseView view) {
	pauseView_ = view;
	if (view == PauseView::kMain) {
		pauseMenu_.SetItems({ "再開", "操作ガイド", "リトライ", "ステージセレクトに戻る", "タイトルに戻る" });
	} else {
		// 誤操作で戻ってしまわないよう「いいえ」を既定にする
		pauseMenu_.SetItems({ "いいえ", "はい" });
	}
}

void StagePlayScene::UpdatePauseMenu(InputActionMap* actions) {
	pauseMenu_.SetPosition({ static_cast<float>(GetDxCore()->GetUIWidth()) * 0.5f,
		static_cast<float>(GetDxCore()->GetUIHeight()) * kPauseMenuHeightRatio });
	const UIPointer pointer = UIPointer::FromInput(GetInput());
	// 操作ガイドを開いている間はガイドだけが入力を読む（閉じたらカーソルは「操作ガイド」のまま）
	if (controlGuide_.IsOpen()) {
		controlGuide_.Update(actions, &pointer);
		return;
	}
	const VerticalMenu::Result result = pauseMenu_.Update(actions, &pointer);
	const int index = pauseMenu_.GetSelectedIndex();

	if (pauseView_ == PauseView::kMain) {
		if (result == VerticalMenu::Result::kCanceled) {
			ClosePauseMenu();
			return;
		}
		if (result != VerticalMenu::Result::kConfirmed) {
			return;
		}
		switch (index) {
		case 0: // 再開
			ClosePauseMenu();
			break;
		case 1: // 操作ガイド
			controlGuide_.Open();
			break;
		case kPauseItemRetry: // リトライ
			SceneManager::GetInstance()->ChangeScene("STAGEPLAY");
			break;
		case kPauseItemStageSelect: // ステージセレクトに戻る（確認を挟む。開く側はステージ選択の起動＝18 番 ①の IN）
			SetPauseView(PauseView::kConfirmStageSelect);
			break;
		case kPauseItemTitle: // タイトルに戻る（確認を挟む）
			SetPauseView(PauseView::kConfirmTitle);
			break;
		}
		return;
	}

	// ConfirmStageSelect / ConfirmTitle
	const bool toTitle = (pauseView_ == PauseView::kConfirmTitle);
	if (result == VerticalMenu::Result::kCanceled
		|| (result == VerticalMenu::Result::kConfirmed && index == 0)) {
		SetPauseView(PauseView::kMain);
		pauseMenu_.SetSelectedIndex(toTitle ? kPauseItemTitle : kPauseItemStageSelect);
		return;
	}
	if (result == VerticalMenu::Result::kConfirmed && index == 1) {
		SceneManager::GetInstance()->ChangeScene(toTitle ? "TITLE" : "STAGESELECT");
	}
}

bool StagePlayScene::UpdateAttract() {
	AttractMode* attract = AttractMode::GetInstance();
	if (!attract->IsEnabled()) {
		attractPausing_ = false;
		return false;
	}
	if (SceneManager::GetInstance()->IsTransitioning() || gameOverTriggered_) {
		return false;
	}

	const float dt = GetDxCore()->GetDeltaTime();
	if (!attractActed_) {
		if (paused_) { // 人が開いたポーズの間は数えない
			return false;
		}
		// スタート演出の間は数えない（機体確認は StageStartPart が自動で進める。数えるとカタパルトの上で HP 0・ポーズになる）
		// 雲の上の回り込み（操作を受け付ける前）も数えない
		if (phase_ == Phase::kStageStart || IsCloudTopIntroActive()) {
			return false;
		}
		attractTime_ += dt;
		if (attractTime_ < attract->GetSettings().stageActionTime) {
			return false;
		}
		attractActed_ = true;
		if (attract->GetSettings().dieInStage && player_) {
			// 少し遊んだら死ぬ（残りの HP 分を被弾と同じ処理で受ける）→ 死亡演出 → ゲームオーバー（19 番 §4.7 のデモ。2026-10-27 ユーザー）
			OnPlayerTakeDamage((std::max)(Gameplay::Of(player_).GetHP().currentHP, 1));
			return false;
		}
		// 少し遊んだらポーズ →「ステージセレクトに戻る」→「はい」で一周の終わり（dieInStage が false のとき）
		OpenPauseMenu();
		attractPausing_ = true;
		attractMenu_.Reset();
		return true;
	}

	// デモモードが開いたポーズ：「ステージセレクトに戻る」→「はい」をカーソルが動くのを見せながら選ぶ
	if (!attractPausing_ || !paused_) {
		return false;
	}
	const bool confirmView = (pauseView_ == PauseView::kConfirmStageSelect);
	const int target = confirmView ? 1 : kPauseItemStageSelect;   // 確認は「はい」、メインは「ステージセレクトに戻る」
	switch (attractMenu_.Advance(dt, attract->GetSettings().menuWait, attract->GetSettings().menuConfirmDelay)) {
	case AttractMenuTimer::Step::kMoveCursor:
		if (pauseMenu_.GetSelectedIndex() != target) {
			pauseMenu_.SetSelectedIndex(target);
			SoundManager::GetInstance()->Play2DSound("se_ui_cursor");
		}
		return true;
	case AttractMenuTimer::Step::kConfirm:
		pauseMenu_.SetSelectedIndex(target);
		SoundManager::GetInstance()->Play2DSound("se_ui_decide");
		attractMenu_.Reset();
		if (confirmView) {
			attractPausing_ = false;
			// 次の周は視点を入れ替える（一人称 ↔ 三人称）
			attract->ToggleThirdPersonLap();
			SceneManager::GetInstance()->ChangeScene("STAGESELECT");
		} else {
			SetPauseView(PauseView::kConfirmStageSelect);
		}
		return true;
	default:
		return false;   // 待っている間は人の入力も読む
	}
}

void StagePlayScene::DrawPauseMenu() {
	if (pauseDimSprite_) {
		pauseDimSprite_->Draw();
	}

	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}

	const float screenW = static_cast<float>(GetDxCore()->GetUIWidth());
	const float screenH = static_cast<float>(GetDxCore()->GetUIHeight());

	if (controlGuide_.IsOpen()) {
		controlGuide_.Draw(screenW, screenH);
		return;
	}
	constexpr Vector4 kWhite{ 1.0f, 1.0f, 1.0f, 1.0f };
	constexpr Vector4 kBlack{ 0.0f, 0.0f, 0.0f, 1.0f };

	const char* heading = "PAUSE";
	if (pauseView_ == PauseView::kConfirmStageSelect) {
		heading = "ステージセレクトに戻りますか？";
	}
	if (pauseView_ == PauseView::kConfirmTitle) {
		heading = "タイトルに戻りますか？";
	}
	const float headingScale = (pauseView_ == PauseView::kMain) ? kPauseHeadingScale : kConfirmHeadingScale;
	const float headingW = tr->MeasureWidth(heading, headingScale);
	tr->DrawText(heading, { (screenW - headingW) * 0.5f, screenH * kPauseHeadingHeightRatio }, headingScale, kWhite, kPauseHeadingOutline, kBlack);

	if (pauseView_ != PauseView::kMain) {
		const char* note = "現在の進行状況は失われます";
		const float noteW = tr->MeasureWidth(note, kConfirmNoteScale);
		tr->DrawText(note, { (screenW - noteW) * 0.5f, screenH * kPauseHeadingHeightRatio + kConfirmNoteOffsetY }, kConfirmNoteScale,
			{ kConfirmNoteGray, kConfirmNoteGray, kConfirmNoteGray, 1.0f }, kTextOutline, kBlack);
	}

	pauseMenu_.SetPosition({ screenW * 0.5f, screenH * kPauseMenuHeightRatio });
	pauseMenu_.Draw();
}

void StagePlayScene::Update() {
	// 画面が覆われている間は止める（開いている間は見えているので動かす）。ただし最初の1回だけは通す。
	// Initialize の時点ではレールカメラ・カメラ行列・Skybox・物体の行列が一度も書かれておらず、
	// 開いていく画面に初期値の絵が映るため
	if (SceneManager::GetInstance()->IsTransitionCovering() && firstUpdateDone_) {
		return;
	}
	firstUpdateDone_ = true;
	// ヒットストップの残りを実時間で減らす（このフレームの経過時間を取る所より前）
	UpdateHitStop();

	auto* actions = GetInput()->GetActionMap();
	if (!actions) {
		return;
	}

	// デモモード（展示用の自動進行）
	if (UpdateAttract()) {
		return;
	}

	// ポーズ（開閉したフレームとポーズ中はゲームを進めない）
	if (HandlePauseInput(actions)) {
#ifdef _DEBUG
		// ポーズメニュー中も、ImGui で変えた部品の形をその場で見せる（時間は進めない）
		RefreshRigPosesWhileFrozen();
#endif
		return;
	}

#ifdef _DEBUG
	if (HandleDebugShortcuts()) {
		return;
	}
#endif

	// 後回しにした初期化：③IN の降下の間だけ少しずつ進め、それ以外の段階へ進んだら残りを全部済ませる
	AdvanceDeferredInit();

	// ----- スタート演出（③IN〜雲の上）。演出中はレール・自機の操作・HUD を動かさない -----
	// 終わったフレームはそのまま下のレールへ進む（1 フレームでもカタパルトのカメラのまま描かないように）
	// スキップの白フェードは演出が終わった後（レール）まで続くので、段階に関係なく進める
	if (stageStart_) {
		stageStart_->UpdateOverlay((std::min)(GetScaledDeltaTime(TimeGroup::kUI), 1.0f / kMinDeltaTimeFps));
	}
	if (phase_ == Phase::kStageStart && UpdateStageStart()) {
		return;
	}
	// クリアタイム（23 番 §2.1）：レールに出てからボス撃破まで。実時間（スローで伸ばさない）。
	// ポーズ中とスタート演出中は上で return するので足されない。撃破で MarkCleared した後は足さない
	GetGameSession()->GetStageClearRecord()->AddPlayTime(GetScaledDeltaTime(TimeGroup::kUI));
	// ボスの登場ムービー。スキップの長押しは下で入力を止める前の本物の入力で読む（終わったフレームから操作できる）
	UpdateBossIntro(actions);
	actions = FilterInputForCutscenes(actions);
	UpdateStagePhase(actions);

	// フェーズ遷移エッジ検出（自動遷移・F4 手動の両方をここで一元処理）
	if (phase_ != prevPhase_) {
		OnStagePhaseChanged();
	}

	UpdateBossBattle();

	// 拾った物の表示（実時間。スローでも普通の速さで出入りする）
	lootLog_.Update(GetScaledDeltaTime(TimeGroup::kUI), *GetGameSession()->GetLootLedger());

	UpdateBossArenaWater();
	UpdateWorldAndEntities(actions);
	UpdatePlayerActionsAndEnemies(actions);
	WriteFrameStateLog();
}

InputActionMap* StagePlayScene::FilterInputForCutscenes(InputActionMap* actions) {
	// 雲の上の回り込みの間は操作を受け付けない（16 番 §1。レールは t=0 から進める）。バインドの無い入力マップ＝何も押されていない
	static InputActionMap sNoInput;
	// 着陸（谷の出口 → 闘技場）と、ボスの登場ムービー・撃破 → STAGE CLEAR の間も同じ
	if (IsCloudTopIntroActive() || IsPlayerDying() || phase_ == Phase::kLanding
		|| (phase_ == Phase::kBoss && (clearSeq_.IsActive() || bossIntro_.IsActive() || bossFinisher_.IsActive()))) {
		return &sNoInput;
	}
	return actions;
}

void StagePlayScene::UpdateBossArenaWater() {
	// 闘技場の水（足場の床・海）。World 時間で進める（スロー中は波も遅い）
	if (bossWater_ && bossStage_ && IsBossArenaVisible()) {
		bossWater_->SetArena(bossStage_->GetArenaCenter(), bossStage_->GetGroundY(),
			bossStage_->GetWaterRadius(), bossStage_->GetSeaY());
		bossWater_->Update(GetScaledDeltaTime(TimeGroup::kWorld));
	}
}

void StagePlayScene::UpdateWorldAndEntities(InputActionMap* actions) {
	UpdateBaseCamera(actions);
	// 盾の構えは移動の速さ・射撃・近接・被弾の判定より先に決める
	UpdateShieldGuard(actions);
	UpdatePlayerMovement(actions);

	UpdateStageEnvironment();

	// Skybox は Update 時点のカメラ VP を定数バッファに焼き込むので、必殺技/精密/ジャスト回避カメラの
	// 回り込み（UpdatePlayerMovement の中）が済んだ後で更新する（前に焼くと背景だけ回り込み前の VP で固定される）
	UpdateSkyboxAfterCamera();

	// Scene の動的エンティティ群（プレハブ生成物含む）の Update
	UpdateDynamicObjects();
	UpdateDynamicAnimated(GetScaledDeltaTime());
	// 判定の姿勢は、このフレームに描く自機の行列と同じ translate / rotate で作る（照準で回すのはこの後＝次のフレームの描画）
	UpdatePlayerColliderPose();
	UpdateDynamicPrimitives();
	UpdateDynamicSprites();

	UpdatePlayerAttachments();

#ifdef _DEBUG

	DrawDynamicSplinesDebug();

#endif // _DEBUG

	// 全シーン共通の EffectManager + GPUParticle を更新。
	// 実 delta（unscaled）を渡す。各エフェクト成分は EffectDef の TimeGroup（既定 World）で内部スケールされる。
	// 必殺技の全停止中でも進めたい演出は TimeGroup=Effect にしておけば動く（Effect グループ既定 1.0）。
	{ ARC_PROFILE_SCOPE("StagePlay::UpdateGlobalEffects"); UpdateGlobalEffects(camera_.get(), GetDxCore()->GetDeltaTime()); }
}

void StagePlayScene::UpdatePlayerActionsAndEnemies(InputActionMap* actions) {
	// ジャスト回避演出のタイマ更新。受付期間/フェードは実時間（UI グループ）で計測する
	// （World をスローにしても受付 3 秒は実時間で一定にしたいため）。
	UpdateJustDodgeEffect(GetScaledDeltaTime(TimeGroup::kUI));

	// HP 回復（ジャスト回避ストックを消費）
	UpdateHeal(actions);

	UpdateReticle();

	UpdateAimTarget();
	// カメラが決まった後で写す（1 フレーム遅れて付いてこないように）。ボス戦の外でも回して、離れた時に黙って消しておく
	UpdateBossLockOnMarker(GetScaledDeltaTime(TimeGroup::kUI));
	UpdateBossStunUI(GetScaledDeltaTime(TimeGroup::kUI));
	// ジャスト回避の UI（ひし形・残り時間の輪・電気の線）。同じくカメラが決まった後で写す
	UpdateJustDodgeMenu(actions, GetScaledDeltaTime(TimeGroup::kUI));

	// ゲーム時間が止まっている時はゲームロジック（射撃／弾の進行）をスキップ。
	// TimeScale=0（"Pause" ボタン等）でシーンに敵を配置するときに弾が湧き続けないようにする。
	const float worldDt = GetScaledDeltaTime(TimeGroup::kWorld);
	const bool gameFrozen = worldDt <= kFrozenDeltaTime;

	UpdateShooting(actions, gameFrozen);

	UpdateCombatAndSpecial(actions, worldDt, gameFrozen);

	// 自機のアニメ：このフレームの行動（射撃・回避・被弾・必殺技…）を受けて鳴らすクリップを決める。
	// アニメの時間は自機のアニメと同じ自機の時間（Player）で進める（1 回きりの長さを合わせる）
	SyncPlayerAnim(GetScaledDeltaTime(TimeGroup::kPlayer));

	// Wave発火・敵コントローラ/移動更新・キル記録（STG専用。Landing/Boss突入後は発火しない）。
	if (phase_ == Phase::kRail && railStage_) {
		// 雲の上の回り込みの間も、敵の出現位置はレールのカメラで決める
		if (cloudTopIntro_) {
			cloudTopIntro_->UseRailPose(camera_.get());
		}
		railStage_->UpdateWaveAndEnemies(worldDt);
		if (cloudTopIntro_) {
			cloudTopIntro_->UseIntroPose(camera_.get());
		}
	}
	// 道中の緊張度（33 番）：撃破は上の Wave の更新の中（SweepDeadEntities の前）で知らせ済み
	UpdatePacing();

	// LightningRuntime テスト：Active なら毎フレ Update。始終点はテストパネル側で更新済み
	if (lightningTest_ && lightningTest_->IsActive()) {
		lightningTest_->Update(camera_.get(), GetDxCore()->GetDeltaTime());
	}
}

// Pause アクションでポーズを開閉する。開閉したフレームとポーズ中は true（ゲームを進めない）
bool StagePlayScene::HandlePauseInput(InputActionMap* actions) {
	// Pause アクションでポーズトグル。トグルしたフレームはメニュー入力を読まない
	// （同じキーが MenuCancel 等に割り当てられていても二重に反応させないため）
	if (actions->IsTriggered(static_cast<int>(Action::kPause))) {
		if (paused_ && controlGuide_.IsOpen()) {
			// 操作ガイドからはポーズの項目へ戻る（ゲームには戻さない）
			controlGuide_.Close();
			SoundManager::GetInstance()->Play2DSound("se_ui_cancel");
		}
		else if (paused_) {
			ClosePauseMenu();
		} else {
			OpenPauseMenu();
		}
		return true;
	}
	if (paused_) {
		UpdatePauseMenu(actions);
		return true;
	}
	return false;
}

// 後回しにした初期化：③IN の降下の間だけ 1 フレーム数 ms ずつ進め、それ以外の段階へ進んだら残りを全部済ませる
void StagePlayScene::AdvanceDeferredInit() {
	if (!HasDeferredInit()) {
		return;
	}
	constexpr double kDeferredInitBudgetMs = 4.0;
	if (deferredInitSkipFrame_) {
		// 差し替えのフレームは Initialize の分だけで重いので、段は次のフレームから
		deferredInitSkipFrame_ = false;
	} else if (phase_ == Phase::kStageStart && stageStart_ && stageStart_->GetState() == StageStartPart::State::kDescent) {
		UpdateDeferredInit(kDeferredInitBudgetMs);
	} else {
		CompleteDeferredInit();
	}
}

#ifdef _DEBUG
// DEBUG 専用ショートカット（F2=リザルト / F3=HUB / F4=段階送り）。シーンを切り替えたら true
bool StagePlayScene::HandleDebugShortcuts() {
	// DEBUG専用ショートカット（StagePlayScene完成時に削除）
	auto* kb = GetInput()->GetKeyboard();
	if (kb->TriggerKey(DIK_F2)) {
		SceneManager::GetInstance()->ChangeScene("RESULT");
		return true;
	}
	if (kb->TriggerKey(DIK_F3)) {
		SceneManager::GetInstance()->ChangeScene("HUB");
		return true;
	}
	if (kb->TriggerKey(DIK_F4)) {
		switch (phase_) {
		case Phase::kRail:    phase_ = Phase::kLanding; break;
		case Phase::kLanding: phase_ = Phase::kBoss;    break;
		case Phase::kBoss:    phase_ = Phase::kRail;    break;
		case Phase::kStageStart:
			if (stageStart_) {
				stageStart_->Skip();
			}
			phase_ = Phase::kRail;
			prevPhase_ = Phase::kRail;
			break;
		}
	}
	return false;
}
#endif

// ステージ進行ステートマシン（Rail → Landing → Boss）。遷移の条件だけを見る（入った時の処理は OnStagePhaseChanged）
void StagePlayScene::UpdateStagePhase(InputActionMap* actions) {
	// ----- ステージ進行ステートマシン（Rail → Landing → Boss）-----
	if (phase_ == Phase::kRail && railStage_) {
		// SeekMax 到達で Landing へ自動遷移（このフレームはレール位置を直前ポーズで凍結）
		// --bench-hold 中はレールを進めない（dt=0 なら位置も時刻も止まる）。
		// 死亡演出の間も止める（19 番 G2。次のウェーブも来ない。ワールドに残る粒が後ろへ流れて見えない）
		const float railDt = (benchHoldSec_ >= 0.0f || IsPlayerDying()) ? 0.0f : GetScaledDeltaTime();
		if (railStage_->UpdateCamera(actions, railDt, seekMaxSec_)) {
			phase_ = Phase::kLanding;
			landingTimer_ = 0.0f;
		} else {
			// レールカメラが毎フレーム姿勢を上書きした直後に揺れを足す（積算しない）
			ApplyCameraIdleSway(GetScaledDeltaTime(TimeGroup::kWorld));
		}
	} else if (phase_ == Phase::kLanding) {
		// 着陸：谷の出口から海の上の闘技場へ飛んで降りる（カメラと自機の位置は BossStagePart が書く）。
		// 降り終わったら Boss へ。BossStagePart が無ければ従来どおり滞在秒で進める
		landingTimer_ += GetScaledDeltaTime();
		bool landed = landingTimer_ >= landingDuration_;
		if (bossStage_) {
			if (!bossStage_->IsLandingActive() && !bossStage_->HasLandingTouchedDown()) {
				bossStage_->BeginLanding();
			}
			landed = bossStage_->UpdateLanding(GetScaledDeltaTime());
			if (bossStage_->ConsumeLandingTouchdown()) {
				// 足場に着いた：羽根をしまって立つ・足元の水に波
				if (playerWings_) {
					playerWings_->Stow();
				}
				ApplyPlayerPose();
				playerAnim_.Trigger(PlayerAnimState::kLandingTouchdown);
				if (bossWater_) {
					bossWater_->EmitSplash(bossStage_->GetPlayerStartPos());
				}
			}
		}
		if (bossPreloadReady_ && landed) {
			phase_ = Phase::kBoss;
		}
	} else if (phase_ == Phase::kBoss) {
		// ボス戦本体の tick は下のフェーズ遷移検出の後で行う（Enter を先に走らせるため）。
	}
}

// ボス戦の必殺技の間は浮く：割合を進めて、地上の移動が床に戻した高さに足す
void StagePlayScene::ApplySpecialBossLift(float dt) {
	// 必殺技の間は浮き、終わったら降りる。割合はなめらかに（両端で速さ 0）
	const float duration = specialActive_ ? specialBossLiftRiseTime_ : specialBossLiftFallTime_;
	const float target = specialActive_ ? 1.0f : 0.0f;
	if (duration <= kTinyEpsilon) {
		specialBossLiftT_ = target;
	} else if (specialActive_) {
		specialBossLiftT_ = (std::min)(specialBossLiftT_ + dt / duration, target);
	} else {
		specialBossLiftT_ = (std::max)(specialBossLiftT_ - dt / duration, target);
	}
	const float t = specialBossLiftT_;
	const float lift = specialBossLiftHeight_ * Easing::SmoothStep01(t);
	// 地上の移動（UpdatePlayerGroundMovement）が毎フレーム高さを床に戻すので、浮く分を足すだけでよい
	Vector3 pos = player_->GetTranslate();
	pos.y += lift;
	player_->SetTranslate(pos);
}

// 段階が変わったフレームに 1 回：前の段階の片付けと、次の段階に入る処理
void StagePlayScene::OnStagePhaseChanged() {
	// 必殺技で浮いた高さはフェーズをまたがない
	specialBossLiftT_ = 0.0f;
	// 飛行ユニットの技はフェーズをまたがない（スローは戻し、ファンネル・バリアは消す。クールタイムも 0）
	if (flightUnit_) {
		flightUnit_->Reset();
	}
	StopAllPlayerBeams();
	ClearEnemyRigs();
	// レールを抜けたら、まだ飛んでいる落とし物は拾ったことにする（以降は動かさないため）
	if (prevPhase_ == Phase::kRail && railStage_) {
		railStage_->CollectAllLoot();
	}
	// 着陸の始まり：谷に残った敵を片付ける（降りている間に撃たれない・敵の参照を残さない。Boss 突入と同じ）
	if (phase_ == Phase::kLanding) {
		ClearBossRuntimeState();
		nearestEnemy_    = nullptr;
		lockedEnemy_     = nullptr;
		jdCounterTarget_ = nullptr;
	}
	if (phase_ == Phase::kBoss) {
		bossBattleActive_ = true;            // 既存スカイボックスクロスフェードを自動発火
		bossFacingInit_   = false;           // ボス戦開始時に向きを取り直す（初回フレームで再サンプル）
		// Rail側の残留敵を掃除してからボスへ突入する。SeekMax到達/F4/Seek直後の自動遷移では
		// Rail の Enemy が生き残ったまま（enemyControllers_ も含め）Boss へ持ち越されており、
		// ①EnemyControllerがボス戦中も動き続ける、②nearestEnemy_/lockedEnemy_ がその残留敵を
		// 指したままジャスト回避対象(jdCounterTarget_)に渡り、変な位置を向いて回転→敵が破棄
		// された時にダングリング参照でクラッシュ、という不具合の根本原因だった。
		ClearBossRuntimeState();
		// 上の掃除で破棄される実体を指している可能性がある生ポインタも合わせてクリア
		// （Enemy タグはボス戦中一度も再更新されないため、放置すると即ダングリングのまま残り続ける）。
		nearestEnemy_    = nullptr;
		lockedEnemy_     = nullptr;
		jdCounterTarget_ = nullptr;
		if (gravityOrb_) { // リトライで入り直したとき、前の必殺技の岩・暗さを残さない
			gravityOrb_->Abort();
		}
		if (bossStage_) { // 地面・ボス・AI をスポーン（1回）
			bossStage_->Enter();
		}
		// 地上のボス戦は直立・羽根は収納（先から消える）
		ApplyPlayerPose();
		if (playerWings_) {
			playerWings_->Stow();
		}
		// 登場ムービー（着陸の後もボス戦からのリトライも、ここから始まる。終わるまでボスの AI と操作は止める）
		if (bossStage_) {
			bossIntro_.Begin(bossStage_->GetBossStartPos(), bossStage_->GetPlayerStartPos(), bossStage_->GetGroundY());
		}
		SoundManager::GetInstance()->Stop2DSound("bgm_stage");
		SoundManager::GetInstance()->Play2DSoundLooped("bgm_boss", kBgmVolume);
		bossHpRatio_ = 1.0f;
		bossHpDelayRatio_ = 1.0f;
		// ボス戦開始時点のHP・必殺技ゲージをスナップショット（「ボス戦からリトライ」用）。
		// F4デバッグショートカットでの手動突入やリトライ再突入時も同様に保存し直される。
		if (player_) {
			GetGameSession()->GetBossRetryState()->SaveCheckpoint(
				Gameplay::Of(player_).GetHP().currentHP, specialGauge_);
		}
	} else if (prevPhase_ == Phase::kBoss) {
		bossBattleActive_ = false;           // 空を平常時へ戻す
		if (gravityOrb_) { // 必殺技の岩・暗さ・閃光を消す（ボスと一緒にステートも消える）
			gravityOrb_->Abort();
		}
		if (bossStage_) { // ボス・地面・コントローラを破棄
			bossStage_->Reset();
		}
		if (clearSeq_.IsActive()) {
			SetTimeScale(TimeGroup::kWorld, 1.0f);
		}
		clearSeq_.Reset();
		bossIntro_.Reset();
		AbortBossFinisher();
		ApplyPlayerPose();
	}
	prevPhase_ = phase_;
}

// ボス戦の毎フレーム（ボス AI・HP バー・撃破 → STAGE CLEAR の段取り）
void StagePlayScene::UpdateBossBattle() {
	// ボス戦 tick（ボスAI更新＋撃破掃除）。Enter 済みのこのフレームから駆動される。
	if (phase_ != Phase::kBoss || !bossStage_) {
		return;
	}
	// 自機の死亡演出の間、ボスは今の攻撃を終えたら次の行動を選ばない（19 番 G3。プレビューが終われば戻る）
	// 登場ムービーの間も同じく何もしない（最初の行動は終わってから選ぶ）
	bossStage_->SetBossStandDown(IsPlayerDying() || bossIntro_.IsActive());
	bossStage_->Update(GetScaledDeltaTime(TimeGroup::kWorld));
	UpdateBossFinisher();
	// ボスの弾は闘技場から出たら消す（遠くまで残ると Storm Lock の雷がそちらへ吸われていた。2026-11-30 ユーザー）
	{
		std::vector<const IImGuiEditable*> outside;
		ForEachEnemyBullet([&](PrimitiveInstance* bullet) {
			const Vector3* p = bullet ? bullet->GetEditableTranslate() : nullptr;
			if (p && bossStage_->IsOutsideArena(*p)) {
				outside.push_back(bullet);
			}
		});
		for (const IImGuiEditable* bullet : outside) {
			KillBullet(bullet);
		}
	}
	// 必殺技 GravityOrb（段取りはボスの攻撃ステートが始める。終わった後も消えていく破片と閃光のために回す）
	if (gravityOrb_) {
		gravityOrb_->Update(GetScaledDeltaTime(TimeGroup::kWorld));
	}
	UpdateBossHpBarUI(GetScaledDeltaTime(TimeGroup::kUI));

	// 撃破の後の段取り（23 番 §4 B）。時間は実時間。撃破のフレームの Begin より前に進める（撮るフレームは時刻 0 のまま）
	UpdateStageClearCapture();
	if (clearSeq_.IsActive()) {
		clearSeq_.Update(GetScaledDeltaTime(TimeGroup::kUI));
		if (clearSeq_.ConsumeCollapse()) { // 手足が落ち、本体の大きな爆発
			bossStage_->CollapseDefeatedBoss();
		}
		Vector3 burstPos;
		std::string burstFx;
		while (clearSeq_.PopBurst(burstPos, burstFx)) {
			if (auto* em = EffectManager::GetInstance()) {
				em->Play(burstFx, burstPos);
			}
			SoundManager::GetInstance()->Play2DSound("se_explode", kExplodeSeVolume);
		}
		SetTimeScale(TimeGroup::kWorld, clearSeq_.GetWorldTimeScale());
		if (clearSeq_.ConsumeFinished()) {
			SetTimeScale(TimeGroup::kWorld, 1.0f);
			SceneManager::GetInstance()->ChangeScene("RESULT");
		}
	}

	// ボス撃破検出：スコア加点・撃破数カウント → 撃破の段取り（ヒットストップ → … → STAGE CLEAR → リザルト）。
	// 残った敵の弾は消す（クリアの間は被弾もしない）
	if (bossStage_->ConsumeBossDefeated()) {
		AbortBossFinisher();   // 致命の一撃で倒した時は、ここから撃破の段取りがカメラと時間を持つ
		GetGameSession()->GetStageClearRecord()->MarkCleared();   // クリアタイムを止める（23 番 §2）
		GetGameSession()->GetScoreManager()->AddScore(bossStage_->GetLastBossScoreValue());
		GetGameSession()->GetScoreManager()->AddKill();
		GetGameSession()->GetLootLedger()->AddBossReward();   // ボスの報酬（右下に出て、リザルトの合計に入る）
		KillAllEnemyBullets();
		// 飛行ユニットのスロー・揺れは持ち越さない（世界の時間はこの段取りが持つ）
		if (flightUnit_) {
			flightUnit_->Reset();
		}
		StopAllPlayerBeams();
		ClearEnemyRigs();
		if (camera_) {
			camera_->StopShake();
		}
		Vector3 bossCenter = bossStage_->GetBossStartPos();
		bossStage_->GetDefeatedBossCenter(bossCenter);
		clearSeq_.Begin(bossCenter, bossStage_->GetGroundY(), *camera_, GetGameSession()->GetStageClearRecord()->GetClearTime());
		playerAnim_.Trigger(PlayerAnimState::kVictory);
		SetTimeScale(TimeGroup::kWorld, clearSeq_.GetWorldTimeScale());   // ヒットストップ
		// このフレームは HUD を描かないので、ポストエフェクトの後の絵をそのまま撮る（リザルトの背景）
		if (clearSeq_.ConsumeCaptureRequest()) {
			if (auto* pe = Game::GetPostEffect()) {
				pe->RequestStillCapture();
			}
		}
	}
}

bool StagePlayScene::CanBeginBossFinisher() const {
	if (phase_ != Phase::kBoss || !bossStage_ || !player_ || bossFinisher_.IsActive() || !bossStage_->CanTakeFinisher()) {
		return false;
	}
	// 時間やカメラを持つほかの演出の途中・回避中・盾の構え・溜めの間は始めない
	if (IsPlayerDying() || clearSeq_.IsActive() || bossIntro_.IsActive() || specialActive_ || justDodgeActive_ || jdSelecting_
		|| justDodgeCounterActive_ || jdMeleeCameraActive_ || dodgeActive_ || shieldGuarding_ || meleeCombo_.IsCharging()) {
		return false;
	}
	const Vector3* bossPos = bossStage_->GetBossEntity()->GetEditableTranslate();
	return bossPos && bossFinisher_.IsInReach(player_->GetTranslate(), *bossPos);
}

void StagePlayScene::TryBeginBossFinisher(const InputActionMap* actions) {
	if (!actions || !actions->IsTriggered(static_cast<int>(Action::kMeleeStrong))
		|| actions->IsPressed(static_cast<int>(Action::kMeleeWeak)) || !CanBeginBossFinisher()) {
		return;
	}
	// 出している技は打ち切る。Reset は Y+B の強化も消すので、強化中は打ち切らずに残りを後で続ける
	if (meleeCombo_.IsLocked() && meleeCombo_.GetBuffLevel() == 0) {
		meleeCombo_.Reset();
	}
	bossStage_->MarkFinisherUsed();
	bossStage_->StopGroundVelocity();
	bossFinisher_.Begin(player_->GetTranslate(), *bossStage_->GetBossEntity()->GetEditableTranslate());
	playerAnim_.PlayMelee(bossFinisher_.GetClip(), bossFinisher_.GetClipSpeed(), bossFinisher_.GetClipFade(), false);
	if (camera_) {
		camera_->StopShake(); // 世界が止まると揺れが固まるため
	}
	SetTimeScale(TimeGroup::kWorld, bossFinisher_.GetWorldTimeScale());
	RefreshPlayerHpInvincibility();
}

void StagePlayScene::UpdateBossFinisher() {
	if (!bossFinisher_.IsActive()) {
		return;
	}
	// 段取りの途中でボスが別の理由で倒れたら止める（撃破の段取りへ渡す）
	if (!bossStage_->GetBossEntity() || !player_) {
		AbortBossFinisher();
		return;
	}
	bossFinisher_.Update(GetScaledDeltaTime(TimeGroup::kUI));
	player_->SetTranslate(bossFinisher_.GetPlayerPos());
	bossFacingYaw_ = bossFinisher_.GetPlayerYaw();
	bossFacingInit_ = true;
	if (bossFinisher_.ConsumeHit()) {
		const float damage = static_cast<float>(ScaledPlayerAttack()) * bossFinisher_.GetDamageScale();
		bossStage_->ApplyFinisherDamage(static_cast<int>(std::lround(damage)));
		bossFinisher_.PlayHitEffect();
	}
	if (bossFinisher_.ConsumeRelease() && bossFinisher_.EndsDown()) {
		bossStage_->EndBossDown();
	}
	SetTimeScale(TimeGroup::kWorld, bossFinisher_.GetWorldTimeScale());
	if (bossFinisher_.ConsumeFinished()) {
		playerAnim_.EndMelee();
		RefreshPlayerHpInvincibility();
	}
}

void StagePlayScene::AbortBossFinisher() {
	if (!bossFinisher_.IsActive()) {
		return;
	}
	bossFinisher_.Reset();
	SetTimeScale(TimeGroup::kWorld, 1.0f);
	playerAnim_.EndMelee();
	RefreshPlayerHpInvincibility();
}

// ボスの登場ムービー（実時間）。咆哮の音を鳴らす。入力・カメラ・HUD・ボスの AI を止めるのは IsActive を見ている所
void StagePlayScene::UpdateBossIntro(InputActionMap* actions) {
	if (!bossIntro_.IsActive()) {
		return;
	}
	bossIntro_.Update(GetScaledDeltaTime(TimeGroup::kUI), actions);
	if (bossIntro_.ConsumeRoar()) {
		SoundManager::GetInstance()->Play2DSound("se_shockwave");
	}
	if (bossIntro_.ConsumeFinished() && bossStage_) {
		// 戦闘開始：カメラの向きは登場ムービーの戻り先（操作カメラ）のまま続ける
		bossStage_->StopGroundVelocity();
	}
}

// 自機を置く前の基準カメラ（精密射撃の FOV・カメラ行列・デバッグカメラ）
void StagePlayScene::UpdateBaseCamera(InputActionMap* actions) {
	// 精密射撃モード（FOV ズーム・感度・演出）。FOV を camera_->Update() の前に反映する
	UpdatePrecisionAim(actions, GetScaledDeltaTime());

	// FovY を基準値に戻してから Update する。プレイヤー移動のクリップ判定は基準カメラの
	// VP で行う必要があるため（前フレームのズーム済み FovY が残ると画面端で投影が拡大し、移動が固まる）。
	// 実際のズーム描画は後段の ApplyPrecisionCamera() が改めて反映する。
	camera_->SetFovY(baseFovY_);
	camera_->Update();
	UpdateDebugCameraIfActive();
}

// 自機の移動（ボス戦は地上、それ以外はカメラ空間のオフセット）と、自機を置いた後で上書きするカメラ
void StagePlayScene::UpdatePlayerMovement(InputActionMap* actions) {
	if (!player_) {
		return;
	}
	// プレイヤーの移動・入力は Player グループ（既定 1.0）で動かす＝ジャスト回避のワールドスロー中も等倍。
	const float dt = GetScaledDeltaTime(TimeGroup::kPlayer);

	Vector2 moveDelta = ReadMoveInput();
	// 必殺技発動中・雲の上の回り込み・死亡演出の間は入力ロック（移動・慣性をゼロ化）
	if (specialActive_ || IsCloudTopIntroActive() || IsPlayerDying()
		|| (phase_ == Phase::kBoss && (bossIntro_.IsActive() || bossFinisher_.IsActive()))) {
		moveDelta = { 0.0f, 0.0f };
		playerVelocity_ = { 0.0f, 0.0f };
	}
	playerMoveInput_ = moveDelta;   // スラスターの強弱（ボス戦も同じ。2026-10-20 ユーザー：ボス戦を作るときに合わせて直す）

	if (phase_ == Phase::kBoss && bossStage_) {
		// ボス戦：地上ワールド移動＋フリールック/ロックオン/ターゲットの3モードカメラ
		UpdateBossPlayerMovement(actions, moveDelta, dt);
	} else if (phase_ == Phase::kLanding && bossStage_) {
		// 着陸中は自機の位置を BossStagePart::UpdateLanding が書く（カメラ基準の配置はしない）
	} else {
		UpdateRailPlayerMovement(actions, moveDelta, dt);
	}
}

// 移動入力（WASD / 左スティック）を -1..1 で
Vector2 StagePlayScene::ReadMoveInput() const {
	Vector2 moveDelta{ 0.0f, 0.0f };
	auto* kb = GetInput()->GetKeyboard();
	if (kb->PushKey(DIK_A)) {
		moveDelta.x -= 1.0f;
	}
	if (kb->PushKey(DIK_D)) {
		moveDelta.x += 1.0f;
	}
	if (kb->PushKey(DIK_W)) {
		moveDelta.y += 1.0f;
	}
	if (kb->PushKey(DIK_S)) {
		moveDelta.y -= 1.0f;
	}
	if (auto* pad = GetInput()->GetController(); pad && pad->IsConnected()) {
		const auto& ls = pad->GetLeftStick();
		moveDelta.x += ls.x * ls.magnitude;
		moveDelta.y += ls.y * ls.magnitude;
	}
	moveDelta.x = std::clamp(moveDelta.x, -1.0f, 1.0f);
	moveDelta.y = std::clamp(moveDelta.y, -1.0f, 1.0f);
	return moveDelta;
}

// ----- ボス戦の自機（地上） -----

// 地上の移動・回避・分身カウンター → 向き → カメラ
void StagePlayScene::UpdateBossPlayerMovement(InputActionMap* actions, Vector2 moveDelta, float dt) {
	// ジャスト回避のタイミング窓/無敵は UpdateDodge に委ねる（弾に対するジャスト回避検証のため）。
	// ※追加回避（Down派生）のダッシュは bossStage_->ApplyDashImpulse 経由で groundVelocity_ に入る
	//   （TriggerCloneCounterAction 側で呼ぶ。通常回避 Dodge の playerVelocity_ とは別経路）。
	UpdateDodge(actions, moveDelta, GetScaledDeltaTime(TimeGroup::kWorld));
	// ジャスト回避スロー受付中は地上の自由移動を禁止（残存速度は慣性で減速し停止）。
	// STG と同方針。近接派生中（jdMeleeCameraActive_）はワープ/攻撃で位置を直接管理するため
	// 地上移動そのものを止める（UpdatePlayerGroundMovement を呼ばない）。
	// 近接の技の攻撃中の移動（24 番 §8）：free＝攻撃中でも遅くしない（倍率は技の speed）／
	// forward・back＝スティックに関係なく、向いている方へ技の速さで進む・下がる（向きも変えない）。
	// 近接の発生〜スキ・溜めの間で、技に移動の区間が無い所は止まる（スティックで滑らない）
	const MeleeMotion meleeMotion = meleeCombo_.GetCurrentMotion();
	const bool meleeFree = meleeMotion.mode == MeleeMotionMode::kFree;
	const bool meleeForced = meleeMotion.mode == MeleeMotionMode::kForward || meleeMotion.mode == MeleeMotionMode::kBack;
	const bool meleeRooted = meleeCombo_.IsLocked() && !meleeFree && !meleeForced;
	const float attackScale = meleeFree ? meleeMotion.speed : (IsPlayerAttacking(actions) ? attackMoveSpeedScale_ : 1.0f);
	const float moveScale = attackScale
		* (flightUnit_ ? flightUnit_->GetMoveSpeedScale() : 1.0f)
		* ShieldMoveSpeedScale()
		* meleeCombo_.GetBuffMoveScale();
	Vector2 groundMove = (justDodgeActive_ || meleeRooted) ? Vector2{ 0.0f, 0.0f } : Vector2{ moveDelta.x * moveScale, moveDelta.y * moveScale };
	if (meleeForced && !justDodgeActive_ && bossStage_->GetPlayerMoveSpeed() > kTinyEpsilon) {
		// 向いている方（後ろへ下がる時は反対）を、地上の移動の入力（カメラから見た右・奥）に直す。
		// 入力の大きさ＝技の速さ ÷ いつもの最大の速さ
		const float sign = (meleeMotion.mode == MeleeMotionMode::kBack) ? -1.0f : 1.0f;
		const float dirX = std::sin(bossFacingYaw_) * sign;
		const float dirZ = std::cos(bossFacingYaw_) * sign;
		Vector3 gfwd, gright;
		bossStage_->ComputeGroundBasis(gfwd, gright);
		const float amount = meleeMotion.speed / bossStage_->GetPlayerMoveSpeed();
		groundMove = { (dirX * gright.x + dirZ * gright.z) * amount, (dirX * gfwd.x + dirZ * gfwd.z) * amount };
	}
	if (!jdMeleeCameraActive_) {
		bossStage_->UpdatePlayerGroundMovement(player_, dt, groundMove);
	} else {
		// 近接派生のワープが位置を直接書く間は浮かせない
		specialBossLiftT_ = 0.0f;
	}
	// 自機のアニメの走りの向き（PlayerAnimPart が待機・走り 4 方向を選ぶ）
	playerAnimGroundMove_ = jdMeleeCameraActive_ ? Vector2{ 0.0f, 0.0f } : GroundMoveToPlayerLocal(groundMove);
	// 分身カウンター派生の進行（近接のワープ/攻撃発生、地上文脈向け）。ワープで player_ の
	// ワールド座標を直接書き換えるので、以降のカメラ・向き計算より前に呼ぶ。
	UpdateJustDodgeCounterAction(GetScaledDeltaTime(TimeGroup::kUI));
	// 必殺技 GravityOrb の岩（浮き上がり・落下中も含む）に重ならないよう横へ押し出す。移動・ワープの後に 1 回
	if (gravityOrb_) {
		Vector3 pushed = player_->GetTranslate();
		gravityOrb_->ResolvePlayerCollision(pushed);
		player_->SetTranslate(pushed);
	}
	// 大技のスーパーアーマー中は吹き飛ばないので、ボスの体にめり込まないよう水平に押し出す
	if (meleeCombo_.HasSuperArmor()) {
		PushPlayerOutOfBoss();
	}
	if (!jdMeleeCameraActive_) {
		ApplySpecialBossLift(dt);
	}
	const Vector3 bWorldPos = player_->GetTranslate();

	// 近接の技の間は始まった時の向きのまま（自動で進む・下がる間も、スティックで向きが回ると進む向きがずれる）。
	// 向きを変えられるのは free の区間（Y2・Y4 の回転）だけ
	const bool meleeFacingLocked = meleeCombo_.IsLocked() && !meleeFree;
	// 撃ってから moveStateDelay_ 秒以内と精密射撃の間は、弾の飛ぶ向き（カメラの向き）を向く（2026-11-28 ユーザー：
	// カメラ側を向いたまま撃つと弾だけ前へ出ていた）。近接の技で向きを固定している間はそちらが先
	const bool aimFacing = !meleeFacingLocked && !bossFinisher_.IsActive() && (precisionHeld_ || timeSinceShot_ < moveStateDelay_);
	UpdateBossPlayerFacing(meleeFacingLocked ? Vector2{ 0.0f, 0.0f } : moveDelta, bWorldPos, dt, aimFacing);

	// 分身プレビュー等の本体追従（ジャスト回避演出用）。
	UpdateJustDodgeClones(actions, moveDelta, GetScaledDeltaTime(TimeGroup::kUI));

	UpdateBossCamera(actions, bWorldPos, dt);
}

// 自機の向き（yaw のみ）を更新。実際の SetRotate は後段の照準（UpdateAimTarget）で適用する。
void StagePlayScene::UpdateBossPlayerFacing(Vector2 moveDelta, const Vector3& playerPos, float dt, bool aimFacing) {
	// ・ジャスト回避スロー中：攻撃元（ボス）方向へ向く。
	// ・射撃中・精密射撃中（aimFacing）：カメラの向き（地面に沿った前＝弾の飛ぶ向き）を向く。
	// ・通常時：移動入力方向を向く（入力が無ければ直前の向きを保持）。
	// ・必殺技の間：浮く割合に合わせて、始めた時の向きからカメラの向き（地面に沿った前）へゆっくり回る。上下は変えない
	//   （必殺技はカメラの向きへ撃つ。2026-11-30 ユーザー）
	if (specialActive_ && bossStage_) {
		Vector3 gfwd, gright;
		bossStage_->ComputeGroundBasis(gfwd, gright);
		float d = std::atan2(gfwd.x, gfwd.z) - specialBossFacingStartYaw_;
		d = WrapAngle(d);
		const float t = specialBossLiftT_;
		bossFacingYaw_ = specialBossFacingStartYaw_ + d * Easing::SmoothStep01(t);
		bossFacingInit_ = true;
		return;
	}
	float targetYaw = bossFacingYaw_;
	bool  hasTarget  = false;
	if (justDodgeCounterActive_) {
		// ジャスト回避の派生中：ボスの方へすぐ向く（技を出す時にも向き直る＝OnComboAttackStarted）
		if (CounterTargetYaw(targetYaw)) { bossFacingYaw_ = targetYaw; bossFacingInit_ = true; }
		return;
	}
	// 向く先はボスの本体（回避した攻撃の持ち主＝腕・拳などではなく、分身・派生中と同じ CounterFocusEntity）
	IImGuiEditable* counterFocus = justDodgeActive_ ? CounterFocusEntity() : nullptr;
	if (counterFocus) {
		if (Vector3* tp = counterFocus->GetEditableTranslate()) {
			const float dx = tp->x - playerPos.x;
			const float dz = tp->z - playerPos.z;
			if (dx * dx + dz * dz > kSquaredEpsilon) { targetYaw = std::atan2(dx, dz); hasTarget = true; }
		}
	} else if (aimFacing && bossStage_) {
		Vector3 gfwd, gright;
		bossStage_->ComputeGroundBasis(gfwd, gright);
		targetYaw = std::atan2(gfwd.x, gfwd.z);
		hasTarget = true;
	} else {
		hasTarget = MoveInputToBossYaw(moveDelta, targetYaw);
	}
	if (!bossFacingInit_) { bossFacingYaw_ = targetYaw; bossFacingInit_ = true; }
	else if (hasTarget) {
		float d = targetYaw - bossFacingYaw_;
		d = WrapAngle(d);
		const float a = (bossFacingTurnSmoothTime_ > kTinyEpsilon)
			? (1.0f - std::exp(-dt / bossFacingTurnSmoothTime_)) : 1.0f;
		bossFacingYaw_ += d * a;
	}
}

void StagePlayScene::PushPlayerOutOfBoss() {
	if (!player_ || !bossStage_) {
		return;
	}
	IImGuiEditable* boss = bossStage_->GetBossEntity();
	const Vector3* bp = boss ? boss->GetEditableTranslate() : nullptr;
	if (!bp) {
		return;
	}
	// ボスの体（球の判定）と自機の判定の半径を足した円の外へ、水平だけで押し出す
	const Collider& bc = Gameplay::Of(boss).GetCollider();
	const float minDist = bc.radius + Gameplay::Of(player_).GetCollider().radius;
	Vector3 pos = player_->GetTranslate();
	const float dx = pos.x - (bp->x + bc.offset.x);
	const float dz = pos.z - (bp->z + bc.offset.z);
	const float d2 = dx * dx + dz * dz;
	if (d2 >= minDist * minDist) {
		return;
	}
	float nx = 0.0f, nz = 0.0f;
	if (d2 > kSquaredEpsilon) {
		const float d = std::sqrt(d2);
		nx = dx / d;
		nz = dz / d;
	} else {
		// 真ん中に重なった時は自機の後ろへ
		nx = -std::sin(bossFacingYaw_);
		nz = -std::cos(bossFacingYaw_);
	}
	pos.x = bp->x + bc.offset.x + nx * minDist;
	pos.z = bp->z + bc.offset.z + nz * minDist;
	player_->SetTranslate(pos);
}

IImGuiEditable* StagePlayScene::CounterFocusEntity() const {
	// ボス戦はボスの本体（回避した攻撃の持ち主は腕・拳・突進の判定などで、本体と位置がずれる）
	if (phase_ == Phase::kBoss && bossStage_ && bossStage_->GetBossEntity()) {
		return bossStage_->GetBossEntity();
	}
	return jdCounterTarget_;
}

bool StagePlayScene::CounterTargetYaw(float& outYaw) const {
	if (!player_) {
		return false;
	}
	IImGuiEditable* target = CounterFocusEntity();
	const Vector3* tp = target ? target->GetEditableTranslate() : nullptr;
	if (!tp) {
		return false;
	}
	const Vector3 pp = player_->GetTranslate();
	const float dx = tp->x - pp.x;
	const float dz = tp->z - pp.z;
	if (dx * dx + dz * dz <= kSquaredEpsilon) {
		return false;
	}
	outYaw = std::atan2(dx, dz);
	return true;
}

bool StagePlayScene::MoveInputToBossYaw(Vector2 moveDelta, float& outYaw) const {
	if (!bossStage_) {
		return false;
	}
	const float mlen = std::sqrt(moveDelta.x * moveDelta.x + moveDelta.y * moveDelta.y);
	if (mlen <= kNearZero) {
		return false;
	}
	Vector3 gfwd, gright;
	bossStage_->ComputeGroundBasis(gfwd, gright);
	const float wx = gright.x * moveDelta.x + gfwd.x * moveDelta.y;
	const float wz = gright.z * moveDelta.x + gfwd.z * moveDelta.y;
	if (wx * wx + wz * wz <= kSquaredEpsilon) {
		return false;
	}
	outYaw = std::atan2(wx, wz);
	return true;
}

// ボス戦のカメラ（右スティック・マウスの look、L1 の短押し/長押し）と、その上に重ねる演出カメラ
void StagePlayScene::UpdateBossCamera(InputActionMap* actions, const Vector3& playerPos, float dt) {
	// --- カメラ look 入力（右スティック + マウス相対）。reticle は中央固定なので発射＝カメラ前方 ---
	float camStickX = 0.0f, camStickY = 0.0f;
	// Shatterline で狙っている間は、右スティックを線の角度（レティクル）に使うので、
	// 移動が止まっていて空いている左スティックでカメラを回す（線を決めたら下で固定する）
	const bool shatterlineAiming = IsShatterlineActive() && shatterline_.IsAiming();
	if (auto* pad = GetInput()->GetController(); pad && pad->IsConnected()) {
		const auto& stick = shatterlineAiming ? pad->GetLeftStick() : pad->GetRightStick();
		camStickX = stick.x * stick.magnitude;
		camStickY = stick.y * stick.magnitude;
	}
	float camMouseDx = 0.0f, camMouseDy = 0.0f;
	int   camMouseWheel = 0;
	bool  mouseActive = false;
#ifdef _DEBUG
	if (auto* vp = ImGuiManager::GetInstance()->GetViewportWindow(); vp && vp->IsHovered()) {
		mouseActive = true;
	}
#else
	mouseActive = true; // Release はスワップチェーン直描画＝常にゲーム画面
#endif
	if (mouseActive && !GetUseDebugCamera()) {
		if (auto* m = GetInput()->GetMouse()) {
			camMouseDx = static_cast<float>(m->GetDeltaX());
			camMouseDy = static_cast<float>(m->GetDeltaY());
			camMouseWheel = static_cast<int>(m->GetDeltaWheel());
		}
	}

	// --- L1 / マウス中ボタン：短押し=ターゲットスナップ / 長押し=Free⇔LockOn トグル ---
	bool camBtn = actions->IsPressed(static_cast<int>(Action::kLockCamButton));
	if (auto* m = GetInput()->GetMouse(); m && m->IsButtonPressed(MouseInput::Button::kMiddle)) {
		camBtn = true;
	}
	// 死亡演出の間はカメラを動かさない（右スティック・マウス・ボタンは actions を通らないのでここで切る。19 番 G3）。
	// Shatterline の発動中も固定する（右スティック・マウスはレティクルで線を選ぶのに使う。UpdateReticle）。
	// ただし狙っている間だけは、上で読んだ左スティックでカメラを回せる
	if (IsPlayerDying() || clearSeq_.IsActive() || bossIntro_.IsActive() || bossFinisher_.IsActive() || (IsShatterlineActive() && !shatterlineAiming)) {
		camStickX = camStickY = camMouseDx = camMouseDy = 0.0f;
		camMouseWheel = 0;
		camBtn = false;
	}
	if (shatterlineAiming) {
		camMouseDx = camMouseDy = 0.0f;
		camMouseWheel = 0;
		camBtn = false;
	}
	const float uiDt = GetScaledDeltaTime(TimeGroup::kUI);
	if (camBtn) {
		if (bossCamBtnHold_ < 0.0f) { bossCamBtnHold_ = 0.0f; bossCamBtnLongFired_ = false; }
		else                        { bossCamBtnHold_ += uiDt; }
		if (!bossCamBtnLongFired_ && bossCamBtnHold_ >= bossCamLongPressSec_) {
			bossStage_->ToggleCamMode();     // 長押し確定
			bossCamBtnLongFired_ = true;
		}
	} else {
		if (bossCamBtnHold_ >= 0.0f && !bossCamBtnLongFired_) {
			bossStage_->RequestTargetSnap(); // 短押し確定（離した瞬間）
		}
		bossCamBtnHold_ = -1.0f;
		bossCamBtnLongFired_ = false;
	}

	if (!GetUseDebugCamera()) {
		// 部位ロック中の右スティック・マウスは部位の切り替えと狙いの調整へ（Shatterline の間は今までどおりカメラ。30 番 §3.1.2）
		const bool routeLookToPartLock = !IsShatterlineActive();
		bossStage_->UpdateCamera(dt, camStickX, camStickY, camMouseDx, camMouseDy, routeLookToPartLock, camMouseWheel); // ベースカメラ
		ApplyPrecisionCamera(playerPos);  // 以降は各 state が立っている時だけ上書き
		ApplyJustDodgeCamera(playerPos);
		ApplyJustDodgeMeleeCamera(playerPos);
		ApplyJustDodgeCameraB(playerPos);
		ApplySpecialCamera(playerPos);
		// 死亡演出（19 番 G3）：ボスのカメラの位置から自機の斜め前・低めへ回り込み、ほどけ始めから見上げる
		if (IsPlayerDying()) {
			playerDeath_->ApplyCamera(*camera_);
			camera_->Update();
		}
		// 致命の一撃：横から寄る → 操作カメラへ戻る
		if (bossFinisher_.IsActive()) {
			bossFinisher_.ApplyCamera(*camera_);
		}
		// 撃破の段取り：その場 → ボスの斜め前へ寄る → 崩壊で少し引く（いちばん最後に上書きする）
		if (clearSeq_.IsActive()) {
			clearSeq_.ApplyCamera(*camera_);
		}
		// 登場ムービー：ボスの足元から見上げる → 終わりに上で決まった操作カメラへ戻る（いちばん最後に上書きする）
		if (bossIntro_.IsActive()) {
			bossIntro_.ApplyCamera(*camera_);
		}
	}
}

// ----- シューティングの自機（カメラ空間のオフセット） -----

// 慣性付きの移動 → 回避 → 画面端・床で止める → ワールドに置く → 演出カメラ
void StagePlayScene::UpdateRailPlayerMovement(InputActionMap* actions, Vector2 moveDelta, float dt) {
	// 分身選択中も WASD/スティックは通常移動として有効（方向選択はアクションボタン側で受ける）。
	// 下=追加回避を選んだ瞬間の WASD を回避方向に使うため、ここでは zero 化しない。

	// 目標速度（入力 × 最大速度）に対して指数減衰で接近させる＝慣性
	// 飛行ユニットの常時の効果（機動系は移動が速くなる）。
	// 近接の技の自由移動（24 番 §8）の間は攻撃中でも遅くしない。前後の自動移動は STG では使わない（奥へ進めないので振りだけ）。
	// それ以外の近接の発生〜スキ・溜めの間は止まる（スティックで滑らない）
	const MeleeMotion meleeMotion = meleeCombo_.GetCurrentMotion();
	const bool meleeFree = meleeMotion.mode == MeleeMotionMode::kFree;
	const bool meleeRooted = meleeCombo_.IsLocked() && !meleeFree;
	const float moveScale = (meleeFree ? meleeMotion.speed
		: (IsPlayerAttacking(actions) ? attackMoveSpeedScale_ : 1.0f))
		* (flightUnit_ ? flightUnit_->GetMoveSpeedScale() : 1.0f)
		* ShieldMoveSpeedScale()
		* meleeCombo_.GetBuffMoveScale();
	Vector2 targetVel = meleeRooted ? Vector2{ 0.0f, 0.0f } : Vector2{
		moveDelta.x * playerMoveSpeed_.x * moveScale,
		moveDelta.y * playerMoveSpeed_.y * moveScale,
	};
	// ジャスト回避スローの受付中は自由移動を禁止する（残存速度は慣性で減速し停止）。
	// 追加回避（下派生）のダッシュは playerVelocity_ へのインパルス、近接派生（上/右）は
	// worldPos 直接上書きで別経路のため、ここでの targetVel ゼロ化は影響しない。
	if (justDodgeActive_) {
		targetVel = { 0.0f, 0.0f };
	}
	float alpha = (playerSmoothTime_ > kTinyEpsilon)
		? (1.0f - std::exp(-dt / playerSmoothTime_))
		: 1.0f;
	playerVelocity_.x += (targetVel.x - playerVelocity_.x) * alpha;
	playerVelocity_.y += (targetVel.y - playerVelocity_.y) * alpha;

	// 回避（ダッシュ＋無敵窓）。playerVelocity_ にインパルスを足すので、以降のクリップ判定で
	// 画面外には出ない。iframe や CD は World dt（スロー中は遅く減る＝iframe が体感で延びる）。
	// 追加回避（Down派生）でジャスト回避スロー中に発動した場合、無敵がそのままスロー分延びる挙動。
	UpdateDodge(actions, moveDelta, GetScaledDeltaTime(TimeGroup::kWorld));

	// 分身カウンター派生のアクション進行（近接の詰め寄り/戻り、追加回避の戻し管理など）。
	// playerInputOffset_ を直接書き換えるので、クリップ判定の手前で呼ぶ。
	UpdateJustDodgeCounterAction(GetScaledDeltaTime(TimeGroup::kUI));

	MoveRailPlayerInsideScreen(dt);
	PushRailPlayerBackAfterDodge(dt);

	const Vector3 worldPos = ComputeRailPlayerWorldPos();
	player_->SetTranslate(worldPos);
	// 回転は照準ロジックで後段にてセット（camera 同期は廃止）

	// 分身の本体追従＋分裂アニメ＋方向選択（ジャスト回避中のみ動作）。
	// actions を渡すとアクションボタン (Melee*/Dodge/Heal) で方向確定する。
	UpdateJustDodgeClones(actions, moveDelta, GetScaledDeltaTime(TimeGroup::kUI));

	ApplyRailOverrideCameras(worldPos);
}

// 速度で動かした候補のオフセットを、コライダーが画面端（+ マージン）と水面の床を越えない軸だけ採用する。
// 拒否した軸は速度もゼロに（壁にぶつかった扱い）
void StagePlayScene::MoveRailPlayerInsideScreen(float dt) {
	const Vector2 candidate = {
		playerInputOffset_.x + playerVelocity_.x * dt,
		playerInputOffset_.y + playerVelocity_.y * dt,
	};
	const Matrix4x4& camWorld = camera_->GetWorldMatrix();
	const Matrix4x4& vp = camera_->GetViewProjectionMatrix();
	// プレイヤーの回転＝カメラ回転前提でコライダーの軸を構築
	const Matrix4x4 camRot = MakeCameraRotateMatrix(camera_->GetRotate());
	const Vector3 axes[kAxisCount] = {
		{ camRot.m[0][0], camRot.m[0][1], camRot.m[0][2] },
		{ camRot.m[1][0], camRot.m[1][1], camRot.m[1][2] },
		{ camRot.m[2][0], camRot.m[2][1], camRot.m[2][2] },
	};
	const Collider& col = Gameplay::Of(player_).GetCollider();
	const Vector3 he = ColliderHalfExtents(col);
	auto placeAt = [&](float ox, float oy) {
		return TransformCoordinate({ playerLocalOffset_.x + ox, playerLocalOffset_.y + oy, playerLocalOffset_.z }, camWorld);
	};

	// 許容枠。追加回避（Down）派生中は一時拡張し、戻し中(jdDodgeReturning_)は時間で線形に縮める。
	// ただし「プレイヤー現在位置を含む最小マージン」を下回らないようにする（戻し中に範囲外で固まる事故を防ぐ）。
	Vector2 effMargin = playerClipMargin_;
	if (jdMeleeCameraActive_) {
		// 近接派生中はクリップ制限を実質無効化（Approach で対象敵手前まで自由に移動できるように）
		effMargin = { kMeleeClipMarginFree, kMeleeClipMarginFree };
	} else if (jdDodgeMarginActive_) {
		if (jdDodgeReturning_ && jdDodgeReturnDuration_ > kTinyEpsilon) {
			const float t = (std::min)(jdDodgeMarginTimer_ / jdDodgeReturnDuration_, 1.0f);
			effMargin.x = jdDodgeExpandedMargin_.x + (playerClipMargin_.x - jdDodgeExpandedMargin_.x) * t;
			effMargin.y = jdDodgeExpandedMargin_.y + (playerClipMargin_.y - jdDodgeExpandedMargin_.y) * t;
		} else {
			effMargin = jdDodgeExpandedMargin_;
		}
		const Vector3 curWorld = placeAt(playerInputOffset_.x, playerInputOffset_.y);
		const float cwx = curWorld.x * vp.m[0][0] + curWorld.y * vp.m[1][0] + curWorld.z * vp.m[2][0] + vp.m[3][0];
		const float cwy = curWorld.x * vp.m[0][1] + curWorld.y * vp.m[1][1] + curWorld.z * vp.m[2][1] + vp.m[3][1];
		const float cww = curWorld.x * vp.m[0][3] + curWorld.y * vp.m[1][3] + curWorld.z * vp.m[2][3] + vp.m[3][3];
		if (cww > kTinyEpsilon) {
			const float needX = (std::max)(0.0f, std::fabs(cwx / cww) - 1.0f) + kClipMarginSlack;
			const float needY = (std::max)(0.0f, std::fabs(cwy / cww) - 1.0f) + kClipMarginSlack;
			effMargin.x = (std::max)(effMargin.x, needX);
			effMargin.y = (std::max)(effMargin.y, needY);
		}
	}

	// コライダーの中心のずれはカメラの向きで回す（自機の回転＝カメラの回転の前提）。
	// ワールドの上向きのまま足すと、カメラが真下を向いた時にずれが画面の下・手前へ移り、
	// 画面の端にいた自機の判定が枠の外へはみ出して動けなくなっていた（雲の上からの降下。2026-12-09）
	const Vector3 colOffset{
		axes[0].x * col.offset.x + axes[1].x * col.offset.y + axes[2].x * col.offset.z,
		axes[0].y * col.offset.x + axes[1].y * col.offset.y + axes[2].y * col.offset.z,
		axes[0].z * col.offset.x + axes[1].z * col.offset.y + axes[2].z * col.offset.z,
	};
	// 候補位置でコライダーの 8 つの角が画面のどこまで届くか（NDC の絶対値の最大）
	auto colliderNdcAt = [&](float ox, float oy, float& outMaxX, float& outMaxY) {
		const Vector3 p = placeAt(ox, oy);
		const Vector3 center = Add(p, colOffset);
		return ColliderMaxAbsNdc(center, axes, he, vp, outMaxX, outMaxY);
	};
	// from から to へ動いてよいか。許容枠に収まるか、枠の外にいても「はみ出しが今より増えない」なら通す
	// （FOV やシェイク等で枠の外に出ても、内側へ戻る向きなら動ける。動かない軸は計算の誤差だけ見逃す）
	auto acceptsMove = [&](float fromX, float fromY, float toX, float toY) {
		float toNdcX = 0.0f, toNdcY = 0.0f;
		if (!colliderNdcAt(toX, toY, toNdcX, toNdcY)) {
			return false;
		}
		float limitX = 1.0f + effMargin.x;
		float limitY = 1.0f + effMargin.y;
		float fromNdcX = 0.0f, fromNdcY = 0.0f;
		if (colliderNdcAt(fromX, fromY, fromNdcX, fromNdcY)) {
			limitX = (std::max)(limitX, fromNdcX + (toX == fromX ? kClipNdcTolerance : 0.0f));
			limitY = (std::max)(limitY, fromNdcY + (toY == fromY ? kClipNdcTolerance : 0.0f));
		}
		return toNdcX <= limitX && toNdcY <= limitY;
	};

	// 水面の床（大河の上だけ。窓の外は -FLT_MAX）。コライダーのワールド Y 方向の下端で比べる。
	const float playerFloorY = railStage_ ? railStage_->GetPlayerFloorY() : -FLT_MAX;
	auto colliderBottomY = [&](float ox, float oy) {
		const Vector3 p = placeAt(ox, oy);
		const float extentY = std::fabs(camRot.m[0][1]) * he.x
		                    + std::fabs(camRot.m[1][1]) * he.y
		                    + std::fabs(camRot.m[2][1]) * he.z;
		return p.y + colOffset.y - extentY;
	};

	// 軸ごとに採否判定（X 単独・Y 単独で押し戻し）
	Vector2 next = playerInputOffset_;
	bool blockedX = false;
	bool blockedY = false;
	if (acceptsMove(playerInputOffset_.x, playerInputOffset_.y, candidate.x, playerInputOffset_.y)) {
		next.x = candidate.x;
	} else {
		playerVelocity_.x = 0.0f;
		blockedX = true;
	}
	// 床より下へ動く候補は不可（上へ動くのは常に可＝床の下に入っても抜け出せる）
	const bool sinksBelowFloor = candidate.y < playerInputOffset_.y
		&& colliderBottomY(next.x, candidate.y) < playerFloorY;
	if (acceptsMove(next.x, playerInputOffset_.y, next.x, candidate.y) && !sinksBelowFloor) {
		next.y = candidate.y;
	} else {
		playerVelocity_.y = 0.0f;
		blockedY = true;
	}
	playerInputOffset_ = next;

	// カメラが降りて自機が床の下に入ったら、床まで持ち上げる（カメラの上方向で戻す）
	if (playerFloorY > -FLT_MAX) {
		const float deficit = playerFloorY - colliderBottomY(playerInputOffset_.x, playerInputOffset_.y);
		const float upY = camRot.m[1][1];
		if (deficit > 0.0f && upY > kMinCameraUpY) {
			playerInputOffset_.y += deficit / upY;
			if (playerVelocity_.y < 0.0f) {
				playerVelocity_.y = 0.0f;
			}
		}
	}

	// MOVE_BLOCKED: 非ブロック→ブロックの立ち上がりエッジでのみ出力（ArcanaAutoPlayer のスタック判定材料）
	if (blockedX && !prevMoveBlockedX_) {
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kEvent, SessionLogger::Level::kInfo,
			"MOVE_BLOCKED axis=X x=" + std::to_string(playerInputOffset_.x) + " y=" + std::to_string(playerInputOffset_.y));
	}
	if (blockedY && !prevMoveBlockedY_) {
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kEvent, SessionLogger::Level::kInfo,
			"MOVE_BLOCKED axis=Y x=" + std::to_string(playerInputOffset_.x) + " y=" + std::to_string(playerInputOffset_.y));
	}
	prevMoveBlockedX_ = blockedX;
	prevMoveBlockedY_ = blockedY;
}

// 追加回避の戻り：コライダー 8 角の最大 NDC で軸ごとに判定し、通常マージンを超えている軸だけ内側へ押し戻す
// （ダッシュで取った別軸位置は維持）。全体が枠内に戻ったら派生を終える
void StagePlayScene::PushRailPlayerBackAfterDodge(float dt) {
	if (!jdDodgeMarginActive_ || !jdDodgeReturning_) {
		return;
	}
	const Matrix4x4& vp = camera_->GetViewProjectionMatrix();
	const Vector3 worldPos = TransformCoordinate(
		{ playerLocalOffset_.x + playerInputOffset_.x,
		  playerLocalOffset_.y + playerInputOffset_.y, playerLocalOffset_.z }, camera_->GetWorldMatrix());
	const Matrix4x4 rot = MakeCameraRotateMatrix(camera_->GetRotate());
	const Vector3 axes[kAxisCount] = {
		{ rot.m[0][0], rot.m[0][1], rot.m[0][2] },
		{ rot.m[1][0], rot.m[1][1], rot.m[1][2] },
		{ rot.m[2][0], rot.m[2][1], rot.m[2][2] },
	};
	const Collider& col = Gameplay::Of(player_).GetCollider();
	// 中心のずれは MoveRailPlayerInsideScreen と同じくカメラの向きで回す（判定の食い違いで押し戻しが終わらなくならないように）
	const Vector3 center{
		worldPos.x + axes[0].x * col.offset.x + axes[1].x * col.offset.y + axes[2].x * col.offset.z,
		worldPos.y + axes[0].y * col.offset.x + axes[1].y * col.offset.y + axes[2].y * col.offset.z,
		worldPos.z + axes[0].z * col.offset.x + axes[1].z * col.offset.y + axes[2].z * col.offset.z,
	};
	float maxAbsX = 0.0f, maxAbsY = 0.0f;
	if (!ColliderMaxAbsNdc(center, axes, ColliderHalfExtents(col), vp, maxAbsX, maxAbsY)) {
		return;
	}

	// 通常マージンより内側のセーフティ位置まで押し戻す（境界ピッタリで次フレ固定回避）
	const float xTgt = 1.0f + playerClipMargin_.x - kClipMarginSlack;
	const float yTgt = 1.0f + playerClipMargin_.y - kClipMarginSlack;
	const bool outX = maxAbsX > xTgt;
	const bool outY = maxAbsY > yTgt;
	if (outX || outY) {
		if (outX) {
			playerInputOffset_.x += ((playerInputOffset_.x > 0.0f) ? -1.0f : 1.0f) * kClipPushBackSpeed * dt;
		}
		if (outY) {
			playerInputOffset_.y += ((playerInputOffset_.y > 0.0f) ? -1.0f : 1.0f) * kClipPushBackSpeed * dt;
		}
		playerVelocity_ = { 0.0f, 0.0f };
	} else {
		// コライダー全体がセーフティ枠内 → 派生終了（次フレの通常クリップでも確実に内側）
		jdDodgeMarginActive_ = false;
		jdDodgeReturning_    = false;
		EndJustDodgeCounterAction();
	}
}

// オフセットからワールド位置を出す。近接派生中は敵の手前まで詰め寄る位置で上書きし、
// 体の中心まわりに回ったように足元の位置をずらす
Vector3 StagePlayScene::ComputeRailPlayerWorldPos() {
	const Matrix4x4& camWorld = camera_->GetWorldMatrix();

	Vector3 worldPos = TransformCoordinate(
		{ playerLocalOffset_.x + playerInputOffset_.x,
		  playerLocalOffset_.y + playerInputOffset_.y,
		  playerLocalOffset_.z },
		camWorld);

	// 近接派生中はワールド位置を直接上書き（Approach/Active/Return）。
	// camera-local 平面では z が固定で melee 判定が遠方の敵に届かないため、
	// ワールド空間で敵手前まで詰め寄って攻撃→元位置へ戻す。
	if (jdMeleeCameraActive_) {
		if (jdActionPhase_ == JdActionPhase::kApproach) {
			float t = (jdMeleeApproachDuration_ > kTinyEpsilon)
				? (jdActionPhaseTimer_ / jdMeleeApproachDuration_) : 1.0f;
			const float e = Easing::EaseOutCubic01(t);
			worldPos = Lerp(jdApproachWorldStart_, jdApproachWorldGoal_, e);
		} else if (jdActionPhase_ == JdActionPhase::kActive) {
			worldPos = jdApproachWorldGoal_;
		} else if (jdActionPhase_ == JdActionPhase::kReturn) {
			float t = (jdMeleeReturnDuration_ > kTinyEpsilon)
				? (jdActionPhaseTimer_ / jdMeleeReturnDuration_) : 1.0f;
			const float e = Easing::EaseOutCubic01(t);
			worldPos = Lerp(jdApproachWorldGoal_, jdReturnWorldPos_, e);
		}
		playerVelocity_ = { 0.0f, 0.0f };
	}

	// 原点（足元）まわりに回すと体が振れるので、体の中心まわりに回ったように位置をずらす。
	// 自機の行列は照準で回す前（UpdateDynamicAnimated）に作られるので、ずらしもその時点の回転で掛ける
	{
		const Vector3& off = Gameplay::Of(player_).GetCollider().offset;
		const Matrix4x4 m = MakeCameraRotateMatrix(player_->GetRotate());
		const Vector3 rotated{
			off.x * m.m[0][0] + off.y * m.m[1][0] + off.z * m.m[2][0],
			off.x * m.m[0][1] + off.y * m.m[1][1] + off.z * m.m[2][1],
			off.x * m.m[0][2] + off.y * m.m[1][2] + off.z * m.m[2][2] };
		worldPos = { worldPos.x + off.x - rotated.x, worldPos.y + off.y - rotated.y, worldPos.z + off.z - rotated.z };
	}
	return worldPos;
}

// 自機を置いた後に上書きするカメラ（精密射撃・ジャスト回避・必殺技・雲の上・死亡演出）
void StagePlayScene::ApplyRailOverrideCameras(const Vector3& worldPos) {
	// 精密射撃：プレイヤー配置（基準カメラ）後に表示カメラを肩越し位置へ寄せる。
	// プレイヤーは基準カメラのまま配置済みなので移動範囲はズーム前と同じ。
	if (!GetUseDebugCamera()) {
		ApplyPrecisionCamera(worldPos);
		// ジャスト回避の引き（精密カメラの後＝上書きして優先）
		ApplyJustDodgeCamera(worldPos);
		// 近接派生中はさらに上書き（プレイヤー左斜め後ろからのカメラに切替）
		ApplyJustDodgeMeleeCamera(worldPos);
		// 案 B：自機左／UI 中央／敵右の構図（出る時は近接派生のカメラ・通常のカメラへ補間して戻す）
		ApplyJustDodgeCameraB(worldPos);
		// 必殺技発動中の引き（最優先）
		ApplySpecialCamera(worldPos);
	}
	// 雲の上の場面：レールのカメラ（自機はこの前に置いた）を、自機の右上前方から回り込むカメラで上書きする（F6）
	if (cloudTopIntro_ && cloudTopIntro_->IsActive()) {
		cloudTopIntro_->Apply(camera_.get(), worldPos, (std::min)(GetScaledDeltaTime(), 1.0f / kMinDeltaTimeFps));
	}
	// 死亡演出（19 番 G2）：レールの姿勢から自機へ寄り、昇る糸を追って見上げる。自機はカメラ基準で置くので、置いた後で上書きする
	// （先に動かすと自機もカメラについて動き、寄れない）
	if (IsPlayerDying()) {
		playerDeath_->ApplyCamera(*camera_);
		camera_->Update();
	}
}

// 道中の環境（空・ライト・フォグのセクション、大河、画面の水滴、区間ごとのストリーミング）
void StagePlayScene::UpdateStageEnvironment() {
	// 道中の環境セクション（空/平行光源/フォグ）を経過秒で駆動する。
	// Skybox の演出トリガー（下）より前に呼ぶことで、必殺技の暗転がこのフレームの
	// セクション着色を上書きできる（暗転優先）。必殺技中は着色だけスキップする。
	if (stageEnv_ && phase_ == Phase::kRail && railStage_) {
		stageEnv_->Update(railStage_->GetStageSeconds(), !specialActive_);
	}
	// 大河の水面：時刻でロードを始め、波を進める（波は World 時間＝スロー中は流れも遅い）。
	// 自機が水面すれすれを飛ぶと後ろに航跡が立つ（13 番 §8）
	if (riverWater_ && phase_ == Phase::kRail && railStage_) {
		const Vector3 playerPosition = player_ ? player_->GetTranslate() : Vector3{};
		riverWater_->Update(railStage_->GetStageSeconds(), GetScaledDeltaTime(TimeGroup::kWorld),
			player_ ? &playerPosition : nullptr);
	}
	// 画面の水滴：川（水面すれすれ＝重力）と雲の縦穴（放射）の濡れ具合の大きい方を、1 か所でフィルタへ渡す。
	// 着陸・ボス戦は 0（乾いて消える）（13 番 §9.9）
	if (auto* pe = Game::GetPostEffect(); pe && pe->screenDroplet_) {
		const bool rail = phase_ == Phase::kRail && railStage_;
		const float river = (rail && riverWater_) ? riverWater_->GetDropletTarget() : 0.0f;
		const float cloud = (rail && stageEnv_ && camera_) ? stageEnv_->GetCloudDropletTarget(camera_->GetTranslate()) : 0.0f;
		pe->screenDroplet_->Update(GetScaledDeltaTime(TimeGroup::kWorld), (std::max)(river, cloud),
			cloud > river ? ScreenDropletEffect::Mode::kRadial : ScreenDropletEffect::Mode::kGravity);
	}
	// 区間ごとのストリーミング：時刻で裏で読み、決めた秒に作る。着陸・ボス戦（ボス戦からのリトライを含む）は全部作る
	if (streaming_) {
		if (phase_ == Phase::kRail && railStage_) {
			streaming_->Update(railStage_->GetStageSeconds());
		} else if (phase_ == Phase::kLanding || phase_ == Phase::kBoss) {
			streaming_->CreateAll();
		}
	}
}

// Skybox の演出（必殺技の暗転・ボス戦の空）と更新。カメラが確定した後に呼ぶ
void StagePlayScene::UpdateSkyboxAfterCamera() {
	// カメラが確定した後に Skybox を更新する（VP 焼き込みのため、回り込みを背景にも反映）。
	if (!skybox_) {
		return;
	}
	// --- Skybox 演出トリガー（フラグの立ち上がり/立ち下がりを見て呼ぶ）---
	// 必殺技中は空を暗転、終了で常時の着色へ戻す。
	if (specialActive_ && !prevSpecialActive_) {
		skybox_->FadeColor(specialSkyboxDarkColor_, specialSkyboxFadeIn_); // 暗転
	} else if (!specialActive_ && prevSpecialActive_) {
		// 復帰先はセクションが有効ならその着色。無ければ従来どおり常時着色。
		const Vector4& restore =
			(stageEnv_ && stageEnv_->HasSections()) ? stageEnv_->GetCurrentTint() : skyboxTint_;
		skybox_->FadeColor(restore, specialSkyboxFadeOut_);                // 復帰
	}
	prevSpecialActive_ = specialActive_;

	// ボス戦突入で空をクロスフェード（離脱で平常時の空へ戻す）。
	if (bossBattleActive_ && !prevBossBattleActive_) {
		skybox_->BlendTo(bossSkyboxPath_, bossSkyboxBlendDuration_);
	} else if (!bossBattleActive_ && prevBossBattleActive_) {
		skybox_->BlendTo(defaultSkyboxPath_, bossSkyboxBlendDuration_);
	}
	prevBossBattleActive_ = bossBattleActive_;

	// クロスフェード/着色補間はヒットストップの影響を受けない実時間で進める
	if (stageEnv_) {
		stageEnv_->UpdateClouds(GetScaledDeltaTime(TimeGroup::kUI), camera_->GetTranslate());
	}
	skybox_->Update(GetScaledDeltaTime(TimeGroup::kUI));
}

// 自機のスケルトンが更新された後に、骨に付ける物（武器・盾・飛行ユニット・羽根・スラスター）と死亡演出を進める
void StagePlayScene::UpdatePlayerAttachments() {
	hasWeaponMuzzle_ = false;
	// 武器をプレイヤーの手ボーンへ追従させる。
	// UpdateDynamicAnimated でプレイヤーのスケルトンが更新済みなのでここで行列を引く。
	// grip（握りの微調整）× hand（ボーンのワールド）が武器の最終ワールド行列。
	if (weapon_ && player_ && Gameplay::Of(player_).GetWeaponParams().enabled) {
		// ソケットの追従先/オフセットは player の WeaponParams（Inspector 編集）から毎フレ同期。
		const WeaponParams& wp = Gameplay::Of(player_).GetWeaponParams();
		const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
		const bool gripFromWeapon = mw && !mw->modelFile.empty();
		weaponSocket_.target           = player_;  // プレイヤー再生成（シーン再構築）に毎フレ追従
		weaponSocket_.jointName        = wp.bone;
		weaponSocket_.offset.translate = gripFromWeapon ? mw->gripTranslate : wp.offsetTranslate;
		weaponSocket_.offset.rotate    = gripFromWeapon ? mw->gripRotate : wp.offsetRotate;
		weaponSocket_.offset.scale     = gripFromWeapon ? mw->gripScale : wp.offsetScale;
		const Matrix4x4 world = weaponSocket_.World();
		weapon_->SetWorldMatrixOverride(world);
		// ギズモ/Inspector でも追従を確認できるよう、平行移動成分を transform_ にも反映する
		// （描画は override 側を使うので見た目には影響しない。デバッグ可視化用）
		weapon_->SetTranslate(weaponSocket_.Position());
		weapon_->Update();
		// 銃口（武器のモデルのローカル → ワールド）。撃つ処理はこの後のフレームで使う
		if (gripFromWeapon) {
			weaponMuzzle_ = TransformMatrix(mw->muzzleOffset, world);
			hasWeaponMuzzle_ = true;
#ifdef _DEBUG
			DebugDraw::Cross(weaponMuzzle_, kMuzzleDebugCrossSize, kMuzzleDebugColor);
#endif
		}
		// ビームの刃：近接の発生〜後隙とコンボの受付の間だけ伸びる（刃の位置・向きは武器のモデルのローカル）
		if (weaponBlade_ && mw && mw->blade && gripFromWeapon) {
			const Matrix4x4 local = MakeAffineMatrix(Transform{ mw->bladeScale, mw->bladeRotate, mw->bladeOffset });
			// Y+B の強化中は刃を赤く（形・透けは武器のまま、色だけ替える）
			BeamBladeAppearance look = mw->bladeLook;
			if (meleeCombo_.GetBuffLevel() > 0) {
				look.coreColor = meleeCombo_.GetBuffBladeCoreColor();
				look.edgeColor = meleeCombo_.GetBuffBladeEdgeColor();
			}
			weaponBlade_->SetAppearance(look);
			weaponBlade_->SetWorld(Multiply(local, world));
			weaponBlade_->SetActive(weaponBladePreview_ || meleeCombo_.IsEngaged() || bossFinisher_.IsActive());
			const float playerDt = GetScaledDeltaTime(TimeGroup::kPlayer);
			weaponBlade_->Update(playerDt);
			// 刃の軌跡：刃と同じ色で、刃が出ている間だけ根元と刃先を記録する（振った時だけ濃く出る）
			if (bladeTrail_) {
				bladeTrail_->SetAppearance(bladeTrailLook_);
				bladeTrail_->SetColors(look.edgeColor, look.coreColor);
				bladeTrail_->Update(playerDt);
				if (weaponBlade_->IsVisible()) {
					bladeTrail_->AddSample(weaponBlade_->GetRootWorld(), weaponBlade_->GetTipWorld(), playerDt);
				}
			}
		} else if (bladeTrail_) {
			bladeTrail_->Clear();
		}
	}
	// 盾を左手ボーンへ追従させる（20 番 §2。握りは付けている盾の grip）
	if (shield_ && player_) {
		if (const ShieldDef* sd = GetGameSession()->GetLoadoutState()->GetShield(); sd && !sd->modelFile.empty()) {
			shieldSocket_.target           = player_;
			shieldSocket_.jointName        = sd->bone;
			shieldSocket_.offset.translate = sd->gripTranslate;
			shieldSocket_.offset.rotate    = sd->gripRotate;
			shieldSocket_.offset.scale     = sd->gripScale;
			shield_->SetWorldMatrixOverride(shieldSocket_.World());
			shield_->SetTranslate(shieldSocket_.Position());
			shield_->Update();
			// ビームシールド：発生装置の位置（盾のローカル）を手の行列に重ねる
			if (beamShield_ && sd->beam) {
				Matrix4x4 emitter = MakeIdentity4x4();
				emitter.m[3][0] = sd->beamOffset.x;
				emitter.m[3][1] = sd->beamOffset.y;
				emitter.m[3][2] = sd->beamOffset.z;
				beamShield_->SetAppearance(sd->beamLook);
				beamShield_->SetWorld(Multiply(emitter, shieldSocket_.World()));
				beamShield_->Update(GetScaledDeltaTime(TimeGroup::kUI));
			}
		}
	}
	// 飛行ユニットのバックパック（Spine2）と、それに付ける物（攻撃系のファンネル。20 番 §3.1）
	if (flightUnit_ && flightUnit_->IsInitialized() && player_) {
		flightUnit_->UpdateModels(player_);
	}

	// 自機の照らし方（IBL を切って平行光源で）と点滅の発光
	ApplyPlayerLook();

	// 自機の羽根を Spine2 に付ける（スケルトンが更新された後）。デバッグで演出を飛ばしてレールへ来たとき（F4・シーク）は開いた形で付ける
	// （死亡演出で隠した羽根は出し直さない）
	// バックパックを背負う飛行ユニット（攻撃系など）を付けている間は羽根を出さない（展開・焼け落ちも含めて隠したまま）
	if (playerWings_ && flightUnit_ && flightUnit_->UsesBackpack()) {
		if (playerWings_->GetState() != PlayerWingUnit::State::kHidden) {
			playerWings_->Hide();
		}
	} else if (playerWings_) {
		if (phase_ == Phase::kRail && !IsCloudTopIntroActive() && !IsPlayerDying()
			&& playerWings_->GetState() == PlayerWingUnit::State::kHidden) {
			playerWings_->ShowDeployed();
		}
		playerWings_->SetBlinkGlow(playerBlinkGlow_);
		playerWings_->Update(player_, GetScaledDeltaTime());
	}

	// 自機のスラスター（スケルトンが更新された後）。自機を描かない間（スタート演出・ジャスト回避の分身）は止める
	// ボス戦の死亡演出の間は咳き込んで止まる（19 番 G3。PlayerDeathPart の予定表）
	if (player_ && player_->GetVisible()) {
		MechThrusters::Sizes deathSizes;
		if (playerDeath_ && playerDeath_->GetThrusterSizes(deathSizes)) {
			playerThrusters_.Update(player_, deathSizes);
		} else {
			playerThrusters_.Update(player_, playerThrusters_.FromMoveAxis(playerMoveInput_.x, playerMoveInput_.y));
		}
	} else {
		playerThrusters_.StopAll();
	}

	// 死亡演出（スケルトンが更新された後。関節の位置からほどける高さと糸の根元を決める）。
	// ジャスト回避のワールドスローに引きずられないよう Player グループで進める
	if (playerDeath_) {
		playerDeath_->Update(GetScaledDeltaTime(TimeGroup::kPlayer));
	}
}

// レティクルの位置（ボス戦・雲の上は中央固定、それ以外はマウス/スティック）
void StagePlayScene::UpdateReticle() {
	// ボス戦は reticle を画面中央固定（右スティック/マウスはカメラ操作へ回している）。
	// これで発射方向＝カメラ forward になり、狙いはカメラを向けて中央に捉える方式になる。
	// ResetToCenter で位置を中央にした上で Update(入力なし) を呼ぶ＝スプライトの描画位置/サイズ/色を反映。
	// （Update を呼ばないと position_ は中央でもスプライト側が STG 最終位置のまま残る）
	// ただし Shatterline の発動中は、ボス戦でもレティクルを動かして線の角度を選ぶ（カメラは UpdateBossCamera で固定）。
	if (reticle_ && ((phase_ == Phase::kBoss && !IsShatterlineActive()) || IsCloudTopIntroActive())) {
		// 雲の上の回り込みの間も中央（操作を受け付けない。終わったら中央から動かせる）
		reticle_->ResetToCenter();
		// ボス戦の部位ロック中は、ロックした部位へ遅れて寄る位置に置く（カメラは胴を追うだけ。30 番 §3.1.2・§3.1.3）
		if (phase_ == Phase::kBoss && bossStage_ && bossStage_->IsPartLockActive()) {
			bossStage_->UpdatePartLock(GetScaledDeltaTime(TimeGroup::kPlayer));
			reticle_->SetPosition(bossStage_->GetPartLockReticlePos());
		}
		reticle_->Update(false, Vector2{ 0.0f, 0.0f }, false, nullptr, GetScaledDeltaTime(TimeGroup::kPlayer));
	} else
	// レティクル：Viewport 内でマウスが動いたときだけワープ（ImGui 操作と衝突させない）
	if (reticle_) {
		bool mouseHovered = false;
		bool mouseMoved   = false;
		Vector2 mouseClient{ 0.0f, 0.0f };
#ifdef _DEBUG
		auto* vp = ImGuiManager::GetInstance()->GetViewportWindow();
		if (vp && vp->IsHovered()) {
			ImVec2 ip = vp->GetImageScreenPos();
			ImVec2 is = vp->GetImageScreenSize();
			ImVec2 ms = ImGui::GetMousePos();
			if (is.x > 0.0f && is.y > 0.0f) {
				mouseHovered = true;
				mouseClient.x = (ms.x - ip.x) * (static_cast<float>(WindowsApplication::kUIWidth) / is.x);
				mouseClient.y = (ms.y - ip.y) * (static_cast<float>(WindowsApplication::kUIHeight) / is.y);
				ImVec2 d = ImGui::GetIO().MouseDelta;
				mouseMoved = (d.x != 0.0f) || (d.y != 0.0f);
			}
		}
#else
		// Release ビルド：クライアント座標から黒帯を引いて内部解像度へ換算（枠の外でもレティクル側で端に止まる）
		auto* m = GetInput()->GetMouse();
		if (m) {
			m->GetUIPosition(mouseClient.x, mouseClient.y);
			mouseHovered = true;
			mouseMoved = (m->GetDeltaX() != 0) || (m->GetDeltaY() != 0);
		}
#endif
		// レティクルはプレイヤー操作なので Player グループ dt で更新する。
		// World スロー（ジャスト回避／Shatterline のチャージ等）の影響を受けず一定速度で動かすため。
		reticle_->Update(mouseHovered, mouseClient, mouseMoved,
			GetInput()->GetController(), GetScaledDeltaTime(TimeGroup::kPlayer));
	}
}

// 照準（狙う敵・発射先・自機の向き・ロックオン表示）
namespace {
	/// <summary>ワールドの点を UI の仮想解像度の画面 pixel へ投影する（画面外でも返す）</summary>
	/// <param name="vp">ViewProjection 行列</param>
	/// <param name="w">ワールドの点</param>
	/// <param name="outPx">画面 pixel</param>
	/// <param name="outClipW">クリップ w（＝前方距離）</param>
	/// <returns>カメラの前方なら true</returns>
	bool ProjectToUiPixel(const Matrix4x4& vp, const Vector3& w, Vector2& outPx, float& outClipW) {
		const float wx = w.x * vp.m[0][0] + w.y * vp.m[1][0] + w.z * vp.m[2][0] + vp.m[3][0];
		const float wy = w.x * vp.m[0][1] + w.y * vp.m[1][1] + w.z * vp.m[2][1] + vp.m[3][1];
		const float ww = w.x * vp.m[0][3] + w.y * vp.m[1][3] + w.z * vp.m[2][3] + vp.m[3][3];
		if (ww <= kTinyEpsilon) { // カメラ後方
			return false;
		}
		const float ndcX = wx / ww;
		const float ndcY = wy / ww;
		outPx.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(WindowsApplication::kUIWidth);
		outPx.y = (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(WindowsApplication::kUIHeight);
		outClipW = ww;
		return true;
	}
}

void StagePlayScene::UpdateAimTarget() {
	// ----- 照準ターゲット計算（プレイヤー回転 + 発射方向の元） -----
	if (!player_ || !reticle_ || !camera_) {
		return;
	}
	const Vector2 rp = reticle_->GetPosition();
	const float ndcX = (rp.x / float(WindowsApplication::kUIWidth)) * 2.0f - 1.0f;
	const float ndcY = 1.0f - (rp.y / float(WindowsApplication::kUIHeight)) * 2.0f;
	const Matrix4x4 invVP = Inverse(camera_->GetViewProjectionMatrix());
	const Vector3 farWorld = TransformCoordinate(Vector3{ ndcX, ndcY, 1.0f }, invVP);
	const Vector3 camPos = camera_->GetTranslate();
	Vector3 rayDir = Subtract(farWorld, camPos);
	const float rayLen = Length(rayDir);
	if (rayLen > kSquaredEpsilon) {
		rayDir.x /= rayLen;
		rayDir.y /= rayLen;
		rayDir.z /= rayLen;
	}

	// 敵レイヒット判定（Enemy タグ、Sphere collider のみ）。何も無ければレティクルの ray の aim plane を狙う
	AimScan scan;
	scan.desiredTarget = {
		camPos.x + rayDir.x * aimPlaneDistance_,
		camPos.y + rayDir.y * aimPlaneDistance_,
		camPos.z + rayDir.z * aimPlaneDistance_,
	};
	for (auto& p : GetDynamicPrimitives()) {
		if (p) {
			ScanAimEnemy(p.get(), *p->GetEditableTranslate(), camPos, scan);
		}
	}
	for (auto& a : GetDynamicAnimated()) {
		if (a) {
			ScanAimEnemy(a.get(), a->GetTranslate(), camPos, scan);
		}
	}
	for (auto& o : GetDynamicObjects()) {
		if (o) {
			ScanAimEnemy(o.get(), *o->GetEditableTranslate(), camPos, scan);
		}
	}

	ResolveFiringTarget(scan, camPos, rayDir);

	UpdatePlayerFacing(scan.desiredTarget);
	UpdateReticleLockDisplay(scan.hitEnemy, scan.bestT, scan.hitEnemyRadius, scan.desiredTarget);

	// 弾発射時のホーミング選択用にメンバへ反映
	lockedEnemy_  = scan.lockedLocal;
	nearestEnemy_ = scan.nearestLocal;
}

void StagePlayScene::ScanAimEnemy(IImGuiEditable* e, const Vector3& pos, const Vector3& camPos, AimScan& scan) const {
	const Vector2 rp = reticle_->GetPosition();
	const Matrix4x4& vp = camera_->GetViewProjectionMatrix();
	const float invTanHalfFovY = camera_->GetProjectionMatrix().m[1][1];
	const float clientH = static_cast<float>(WindowsApplication::kUIHeight);

	if (!e) {
		return;
	}
	const EntityTag etag = Gameplay::Of(e).GetTag();
	const bool isEnemy = (etag == EntityTag::kEnemy);
	const bool isBoss  = (etag == EntityTag::kBoss);
	// ボスはレティクルの視覚フィードバック（色/サイズ/近接レンジ）だけ対象にする。
	// 照準吸着(desiredTarget)やホーミング(locked/nearest)は付けない＝手動狙いのまま。
	if (!isEnemy && !isBoss) {
		return;
	}
	const auto& col = Gameplay::Of(e).GetCollider();
	if (!col.enabled || col.shape != ColliderShape::kSphere) {
		return;
	}
	const Vector3 center = Add(pos, col.offset);

	// 敵中心をスクリーン投影
	Vector2 enemyPx{};
	float clipW = 0.0f;
	if (!ProjectToUiPixel(vp, center, enemyPx, clipW)) {
		return;
	}

	// カメラから敵中心までの距離
	const Vector3 toEnemy = Subtract(center, camPos);
	const float dist = Length(toEnemy);
	if (dist < kTinyEpsilon) {
		return;
	}

	// 敵の見かけ半径(px)
	const float pixelRadius = col.radius * clientH * invTanHalfFovY * 0.5f / dist;

	// レティクルとの pixel 距離
	const float dx = enemyPx.x - rp.x;
	const float dy = enemyPx.y - rp.y;
	const float dPx = std::sqrt(dx * dx + dy * dy);

	// 許容範囲：見かけ半径 × アシスト倍率 ＋ レティクル自身の半径 × 重なり率。
	// レティクル中心だけで判定すると、遠くの小さな敵は輪が重なっていてもロックされず、
	// 視差で弾が敵の横を抜けてしまうため、レティクルの大きさも許容に含める。
	const float reticleRadiusPx = reticle_->GetSize() * 0.5f * aimReticleOverlapRate_;
	const float assistThreshold = pixelRadius * aimAssistPixelScale_ + reticleRadiusPx;

	// 画面上最近の敵を更新（軽ホーミング先候補）。ボスは対象外（手動狙い）。
	if (isEnemy && dPx < scan.nearestPx) {
		scan.nearestPx = dPx;
		scan.nearestLocal = e;
		scan.nearestDist = dist;
	}

	if (dPx <= assistThreshold && dist < scan.bestT) {
		scan.bestT = dist;
		scan.hitEnemyRadius = col.radius;
		scan.hitEnemy = true;
		if (isEnemy) {
			// ロックオン時は敵中心へ吸い込み（パルテナ式）＋強ホーミング。ボスには付けない。
			scan.desiredTarget = center;
			scan.lockedLocal = e;
		} else {
			// ボス：近接レンジ判定用にターゲット中心だけ渡す（射撃方向は ResolveFiringTarget で camera-forward に戻す）。
			scan.desiredTarget = center;
		}
	}
}

void StagePlayScene::ResolveFiringTarget(const AimScan& scan, const Vector3& camPos, const Vector3& rayDir) {
	// 弾発射用は Lerp 前の即時 target（ロックオン直後でも遅れずに敵へ向かう）
	firingTarget_ = scan.desiredTarget;
	// 非ロック時は aim plane（遠方）へ撃つため、自機とカメラの位置差による視差で手前の敵の横を抜ける。
	// レティクル付近に敵がいれば、レティクルの ray 上でその敵と同じ深さの点を狙って収束させる。
	if (!scan.lockedLocal && scan.nearestLocal && scan.nearestPx <= aimConvergePx_ && scan.nearestDist > kNearZero) {
		firingTarget_ = {
			camPos.x + rayDir.x * scan.nearestDist,
			camPos.y + rayDir.y * scan.nearestDist,
			camPos.z + rayDir.z * scan.nearestDist,
		};
	}
	// ボス戦は照準吸着なし＝発射方向は常にカメラ前方（中央 reticle の ray）。
	// ScanAimEnemy がボス中心へ desiredTarget を寄せても、射撃は手動狙いのままにする。
	if (phase_ == Phase::kBoss) {
		// 部位ロック中は、レティクルの ray 上でロックした部位と同じ深さの点を狙う
		// （自機とカメラの位置の差で、腕の横を抜けないように。狙いの遅れでレティクルがずれていれば外れる）
		float depth = aimPlaneDistance_;
		if (bossStage_ && bossStage_->IsPartLockActive()) {
			const float partDepth = Dot(Subtract(bossStage_->GetLockedPartAimPoint(), camPos), rayDir);
			if (partDepth > kNearZero) {
				depth = partDepth;
			}
		}
		firingTarget_ = {
			camPos.x + rayDir.x * depth,
			camPos.y + rayDir.y * depth,
			camPos.z + rayDir.z * depth,
		};
	}
}

// 自機の向き：狙う点をなめらかに追い、段階・演出ごとの決まった向きを優先する
void StagePlayScene::UpdatePlayerFacing(const Vector3& desiredTarget) {
	// プレイヤー回転用は Lerp でぬるっと追従
	if (!aimInitialized_) {
		aimTarget_ = desiredTarget;
		aimInitialized_ = true;
	} else {
		const float dtP = GetScaledDeltaTime(TimeGroup::kPlayer);
		const float alpha = (aimSmoothTime_ > kTinyEpsilon)
			? (1.0f - std::exp(-dtP / aimSmoothTime_))
			: 1.0f;
		aimTarget_.x += (desiredTarget.x - aimTarget_.x) * alpha;
		aimTarget_.y += (desiredTarget.y - aimTarget_.y) * alpha;
		aimTarget_.z += (desiredTarget.z - aimTarget_.z) * alpha;
	}

	// プレイヤー回転を player → aimTarget 方向に。
	// ただし近接派生中（Up/Right）はレティクルではなく対象敵を直接向く。
	// 向きは足元でなく体の中心（判定の姿勢の中心＝このフレームに描く体の中心）から測る
	const Vector3 bodyPos = Gameplay::Of(player_).HasColliderPose()
		? Gameplay::Of(player_).GetColliderPoseCenter() : GameScene::GetShotAimPoint(player_);
	Vector3 aimTgt = aimTarget_;
	if (jdMeleeCameraActive_ && jdCounterTarget_) {
		if (Vector3* tp = jdCounterTarget_->GetEditableTranslate()) {
			aimTgt = *tp;
		}
	}
	const Vector3 toAim = Subtract(aimTgt, bodyPos);
	const float horiz = std::sqrt(toAim.x * toAim.x + toAim.z * toAim.z);
	if (GetSceneTimeScale() == 0.0f && !jdMeleeCameraActive_ && !bossFinisher_.IsActive()) {
		// シーン停止中（エディタ Pause）はレティクル追従を止めて固定アングルで構える。
		// ジャスト回避の近接派生も World を 0 にするので除く（固定の向きになり、ボスに背を向けていた）。
		// 武器ソケット等の確認・編集をしやすくする。位置（クリップ追従）はそのまま。
		player_->SetRotate(fixedPlayerFacing_);
	} else if (specialActive_) {
		// 必殺技中はレティクル追従を止め、正面（+Z）でどっしり構える。
		// （きょろきょろ防止＋発射時に向きが崩れるのを防ぐ。大技を構えて撃つ演出）
		// ボス戦はカメラの向きへ回っていく向き（UpdateBossPlayerFacing）
		player_->SetRotate(phase_ == Phase::kBoss ? Vector3{ 0.0f, bossFacingYaw_, 0.0f } : specialFirmFacing_);
	} else if (IsPlayerDying()) {
		// 死亡演出の間は向きを止める（カメラが寄って見上げると、画面基準のレティクルの向きがつられて動くため）
	} else if (IsCloudTopIntroActive()) {
		// 雲の上の回り込みの間はレールの前を向く（カメラが回り込むので、レティクルの向きは使わない）。
		// 照準の追従は回り込みが終わったフレームにレールのカメラから取り直す
		const Vector3& railRotate = cloudTopIntro_->GetRailRotate();
		player_->SetRotate({ railRotate.x, railRotate.y, 0.0f });
		aimInitialized_ = false;
	} else if (phase_ == Phase::kLanding && bossStage_) {
		// 着陸中は進む向き → 降りる前にボスの方へ（pitch は 0）
		player_->SetRotate({ 0.0f, bossStage_->GetLandingPlayerYaw(), 0.0f });
		aimInitialized_ = false;
	} else if (phase_ == Phase::kBoss) {
		// ボス戦：レティクル追従ではなく移動入力方向／ジャスト回避中は攻撃元方向を向く。
		// yaw は移動ブランチで bossFacingYaw_ に更新済み（pitch/roll は 0＝地上を走る通常キャラ）。
		player_->SetRotate({ 0.0f, bossFacingYaw_, 0.0f });
	} else if (horiz > kTinyEpsilon || std::abs(toAim.y) > kTinyEpsilon) {
		ApplyRailAimRotation(toAim);
	}
}

// ロックオン中の見た目：敵を囲む大きさと、弱近接 1 段目が届くか（届くなら近接用の絵）
void StagePlayScene::UpdateReticleLockDisplay(bool hitEnemy, float distToEnemy, float enemyRadius, const Vector3& enemyCenter) {
	// ロックオン時：敵の見かけサイズ（スクリーンpixel半径）を計算してレティクルへ
	if (hitEnemy) {
		// 敵中心までのカメラからの距離（ray の t をそのまま使える）
		// projection の m[1][1] = 1 / tan(fovY/2) なので、
		// pixelRadius = radius * clientHeight * m[1][1] / (2 * dist)
		const Matrix4x4& proj = camera_->GetProjectionMatrix();
		const float invTanHalfFovY = proj.m[1][1];
		const float pixelRadius = (distToEnemy > kTinyEpsilon)
			? (enemyRadius * static_cast<float>(WindowsApplication::kUIHeight)
				* invTanHalfFovY * 0.5f / distToEnemy)
			: 0.0f;
		// レティクルは外周マージン付きで少し大きめに（敵を囲む見た目に）
		constexpr float kReticleMargin = 1.25f;
		reticle_->SetLockOnTargetSize(pixelRadius * 2.0f * kReticleMargin);
	}
	// ----- 近接レンジ表示：弱近接1段目(melee_w1)の判定球が、ロック中の敵か投げられた球に届くか -----
	// 敵はレティクルが重なっている時(hitEnemy)だけ判定。球（CreateBall）は弾が効かず近接で打ち返すものなので、
	// 重なっていなくても届けば近接用テクスチャ＋ロックオン色にする。
	bool meleeInRange = false;
	bool lockOn = hitEnemy;
	if (hitEnemy || enemyBall_) {
		Vector3 hitCenter{ 0.0f, 0.0f, 0.0f };
		float meleeRadius = 0.0f;
		if (ComputeMeleeReachSphere(hitCenter, meleeRadius)) {
			if (hitEnemy) {
				// ロック中の敵の中心と半径
				const float ddx = hitCenter.x - enemyCenter.x;
				const float ddy = hitCenter.y - enemyCenter.y;
				const float ddz = hitCenter.z - enemyCenter.z;
				const float d = std::sqrt(ddx * ddx + ddy * ddy + ddz * ddz);
				meleeInRange = (d <= meleeRadius + enemyRadius);
			}
			// 投げられた球が届く：打ち返せる合図
			Vector3 ballPos{ 0.0f, 0.0f, 0.0f };
			float ballRadius = 0.0f;
			if (!meleeInRange && enemyBall_ && enemyBall_->FindThrownBallInReach(hitCenter, meleeRadius, &ballPos, &ballRadius)) {
				meleeInRange = true;
				if (!hitEnemy) {
					// レティクルの大きさは球の見かけの大きさに合わせる（敵のロックオンと同じ式）
					lockOn = true;
					const Vector3 camPos = camera_->GetTranslate();
					const float bdx = ballPos.x - camPos.x;
					const float bdy = ballPos.y - camPos.y;
					const float bdz = ballPos.z - camPos.z;
					const float ballDist = std::sqrt(bdx * bdx + bdy * bdy + bdz * bdz);
					const float invTanHalfFovY = camera_->GetProjectionMatrix().m[1][1];
					const float pixelRadius = (ballDist > kTinyEpsilon)
						? (ballRadius * static_cast<float>(WindowsApplication::kUIHeight) * invTanHalfFovY * 0.5f / ballDist)
						: 0.0f;
					constexpr float kBallReticleMargin = 1.25f;
					reticle_->SetLockOnTargetSize(pixelRadius * 2.0f * kBallReticleMargin);
				}
			}
		}
	}
	reticle_->SetMeleeInRange(meleeInRange);

	reticle_->SetLockOn(lockOn);
}

bool StagePlayScene::ComputeMeleeReachSphere(Vector3& outCenter, float& outRadius) const {
	if (!player_) {
		return false;
	}
	const PrefabDef* md = PrefabManager::GetInstance()->Find(meleeCombo_.GetReachPrefab());
	if (!md || md->colliderRadius <= 0.0f) {
		return false;
	}
	const float meleeRadius = md->colliderRadius;        // Sphere collider 前提
	const Vector3 meleeOff = md->hasMelee ? md->meleeOffset : Vector3{ 0.0f, 0.0f, 0.0f };
	// aim 基底（前/右/上）= SpawnPlayerMelee と共通
	Vector3 rgt, up, fwd;
	ComputeAimBasis(rgt, up, fwd);
	const Vector3 ppos = player_->GetTranslate();
	// 判定球中心 = 自機 + 基底×offset
	outCenter = {
		ppos.x + rgt.x * meleeOff.x + up.x * meleeOff.y + fwd.x * meleeOff.z,
		ppos.y + rgt.y * meleeOff.x + up.y * meleeOff.y + fwd.y * meleeOff.z,
		ppos.z + rgt.z * meleeOff.x + up.z * meleeOff.y + fwd.z * meleeOff.z,
	};
	outRadius = meleeRadius;
	return true;
}

// 射撃とチャージ
void StagePlayScene::UpdateShooting(InputActionMap* actions, bool gameFrozen) {
	// ----- 射撃・チャージシステム -----
	// 必殺技発動中は射撃・チャージを完全に止める（Shatterline のチャージ中は World がスロー＝
	// gameFrozen にならないため、specialActive_ を明示的に除外しないと点の決定 Fire で弾が出てしまう）。
	// 死亡演出の間も止める（入力なしでもチャージは「押していない時間」で進んでしまうため）
	if (gameFrozen || specialActive_ || IsPlayerDying()) {
		return;
	}
	const float dtP = GetScaledDeltaTime(TimeGroup::kPlayer);
	fireTimer_ -= dtP;
	if (fireTimer_ < 0.0f) {
		fireTimer_ = 0.0f;
	}
	timeSinceAttack_ += dtP;
	timeSinceShot_ += dtP;

	// チャージ時間：メイン武器（20 番 §1）→ 無ければプレイヤープレハブ（有効時のみ）
	if (const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon()) {
		chargeStage1Time_ = mw->chargeStage1Time;
		chargeStage2Time_ = mw->chargeStage2Time;
	} else if (player_) {
		const ChargeParams& chp = Gameplay::Of(player_).GetChargeParams();
		if (chp.enabled) {
			chargeStage1Time_ = chp.stage1Time;
			chargeStage2Time_ = chp.stage2Time;
		}
	}

	// charge_hold（保持ループ）エフェクトをプレイヤー位置に毎フレーム追従させる
	if (chargeHoldEffectHandle_ != kInvalidEffectHandle && player_) {
		EffectManager::GetInstance()->SetPosition(chargeHoldEffectHandle_, player_->GetTranslate());
	}

	bool firePressed = actions->IsPressed(static_cast<int>(Action::kFire));

	// Fire を押していない時間でチャージ進行
	if (!firePressed && player_) {
		UpdateChargeLevel(dtP);
	}
#ifdef _DEBUG
	// Debug ビルドでは、マウスが Viewport 上に無く、かつ別の ImGui ウィンドウ
	// （Save ボタン等）がマウスをキャプチャ中の時は Fire を抑制する。
	// Viewport ホバー中はそのまま通す（Viewport も ImGui ウィンドウだから WantCaptureMouse は常に true）
	{
		bool mouseOverViewport = false;
		if (auto* vp = ImGuiManager::GetInstance()->GetViewportWindow()) {
			mouseOverViewport = vp->IsHovered();
		}
		if (!mouseOverViewport && ImGui::GetIO().WantCaptureMouse) {
			firePressed = false;
		}
	}
#endif
	// RT+Y+B の大技の見分け：チャージが 1 段階以上ある時に RT を押したら、同時押しとみなす間だけ射撃を待つ。
	// その間に近接が大技の溜めに入ったら撃たない（ConsumeGunCharge で待ちを消す）。待ち切ったら、離していても 1 発撃つ
	bool fireAfterWait = false;
	if (fireChordTimer_ > 0.0f) {
		if (meleeCombo_.IsLocked()) {
			fireChordTimer_ = 0.0f;
		} else {
			fireChordTimer_ -= dtP;
			fireAfterWait = (fireChordTimer_ <= 0.0f);
		}
		firePressed = fireAfterWait;
	} else if (firePressed && actions->IsTriggered(static_cast<int>(Action::kFire)) && playerChargeLevel_ >= 1.0f
		&& fireTimer_ <= 0.0f && !meleeCombo_.IsLocked()) {
		fireChordTimer_ = meleeCombo_.GetChordWindow();
		firePressed = false;
	}
	if (fireAfterWait) {
		fireChordTimer_ = 0.0f;
	}

	// Fire 押下で発射（チャージ状態でも即発射、または連射）
	// 盾を構えている間は撃てない
	if (firePressed && fireTimer_ <= 0.0f && shootLockoutTimer_ <= 0.0f
		&& !meleeCombo_.IsLocked() && !shieldGuarding_ && player_) {
		FirePlayerShot();
	}
}

// 射撃ボタンを離している間にチャージを進める（1 段目＝外側のレティクルとエフェクト、2 段目＝差し替え）
void StagePlayScene::UpdateChargeLevel(float dtP) {
	if (playerChargeLevel_ < 0.0f) {
		// チャージ開始
		playerChargeLevel_ = 0.0f;
		chargeTimer_ = 0.0f;
		chargeStage1Triggered_ = false;
		chargeStage2Triggered_ = false;
	}
	chargeTimer_ += dtP;
	if (chargeTimer_ > chargeStage2Time_) {
		chargeTimer_ = chargeStage2Time_;
	}

	// 1段階目発動（3秒経過）→ 外側レティクル登場 + charge_start エフェクト
	if (!chargeStage1Triggered_ && chargeTimer_ >= chargeStage1Time_) {
		chargeStage1Triggered_ = true;
		playerChargeLevel_ = 1.0f;
		if (reticle_) {
			reticle_->StartChargeAnimation(outerChargeStartRadius_, outerChargeEndRadius_, outerChargeEasingDuration_);
			reticle_->SetOuterRotationSpeed(outerRotationSpeed_);
		}
		// プレイヤープレハブのエフェクトスロットから取得（charge_start=瞬間 / charge_hold=保持ループ）
		auto* effectMgr = EffectManager::GetInstance();
		if (effectMgr) {
			const std::string startEff = Gameplay::Of(player_).FindEffect("charge_start");
			const std::string holdEff  = Gameplay::Of(player_).FindEffect("charge_hold");
			if (!startEff.empty()) {
				chargeStartEffectHandle_ = effectMgr->Play(startEff, player_->GetTranslate());
			}
			if (!holdEff.empty()) {
				chargeHoldEffectHandle_  = effectMgr->Play(holdEff, player_->GetTranslate());
			}
		}
	}

	// 2段階目発動（6秒経過）→ 別エフェクト（charge_start2 / charge_hold2 スロット）
	if (!chargeStage2Triggered_ && chargeTimer_ >= chargeStage2Time_) {
		chargeStage2Triggered_ = true;
		playerChargeLevel_ = kChargeLevel2;
		// 外枠：もう一方の対角の 2 つが外から寄ってきて 4 つそろい、回る速さを上げる
		if (reticle_) {
			reticle_->BeginChargeStage2(outerRotationSpeedStage2_);
		}
		auto* effectMgr = EffectManager::GetInstance();
		if (effectMgr) {
			const std::string startEff2 = Gameplay::Of(player_).FindEffect("charge_start2");
			const std::string holdEff2  = Gameplay::Of(player_).FindEffect("charge_hold2");
			if (!startEff2.empty()) {
				effectMgr->Play(startEff2, player_->GetTranslate());
			}
			// charge_hold を charge_hold2 に差し替え
			if (chargeHoldEffectHandle_ != kInvalidEffectHandle) {
				effectMgr->Stop(chargeHoldEffectHandle_);
				chargeHoldEffectHandle_ = kInvalidEffectHandle;
			}
			if (!holdEff2.empty()) {
				chargeHoldEffectHandle_ = effectMgr->Play(holdEff2, player_->GetTranslate());
			}
		}
	}
}

// 1 発撃つ（チャージ段階で弾を選び、メイン武器・精密射撃の補正を掛ける）。撃ったらチャージを戻す
void StagePlayScene::FirePlayerShot() {
	const Vector3 origin = PlayerShotOrigin();
	// 発射方向は Lerp 前の即時 target を使う（ロックオン直後の弾が遅れて飛ぶのを防ぐ）
	Vector3 dir = Subtract(firingTarget_, origin);
	const float len = Length(dir);
	if (len > kSquaredEpsilon) {
		dir.x /= len; dir.y /= len; dir.z /= len;
		// ロックオン中の敵を優先、外なら画面上最近の敵に軽ホーミング
		IImGuiEditable* homeTarget = lockedEnemy_ ? lockedEnemy_ : nearestEnemy_;

		// チャージレベルで弾プレハブを選択（normal / charge1 / charge2）
		std::string bulletPrefab;
		if (playerChargeLevel_ >= kChargeLevel2) {
			bulletPrefab = Gameplay::Of(player_).FindBulletPrefab("charge2");
		} else if (playerChargeLevel_ >= 1.0f) {
			bulletPrefab = Gameplay::Of(player_).FindBulletPrefab("charge1");
		} else {
			bulletPrefab = Gameplay::Of(player_).FindBulletPrefab("normal");
		}
		if (bulletPrefab.empty()) { // フォールバック
			bulletPrefab = "TemporaryPlayerBullet";
		}

		// ロック中（レティクルが敵に重なっている）なら強ホーミング、最近敵のみなら軽ホーミング
		const bool isLocked = (lockedEnemy_ != nullptr);

		// 弾プレハブの BulletParams から速度・寿命・collider拡大・ホーミングを読む
		// bullet の指定が無ければ PrefabDef の既定値
		const PrefabDef* bdef = PrefabManager::GetInstance()->Find(bulletPrefab);
		const PrefabDef& bulletDef = (bdef && bdef->hasBullet) ? *bdef : PrefabDef::Defaults();
		float speed          = bulletDef.bulletSpeed;
		float lifetime       = bulletDef.bulletLifetime;
		float colliderGrowth = bulletDef.bulletColliderGrowth;
		float homing         = isLocked ? bulletDef.bulletStrongHomingStrength : bulletDef.bulletHomingStrength;

		// メイン武器の弾の倍率（通常弾／チャージ弾。精密射撃の加算より前に掛ける）
		const MainWeaponDef* mainWeapon = GetGameSession()->GetLoadoutState()->GetMainWeapon();
		float sizeScale = 1.0f;
		if (mainWeapon) {
			const MainWeaponShot& shot = mainWeapon->ShotFor(playerChargeLevel_);
			speed          *= shot.speedScale;
			homing         *= shot.homingScale;
			colliderGrowth *= shot.sizeScale;
			sizeScale       = shot.sizeScale;
		}

		// 精密射撃モードの加算（precisionBlend_ で補間）。
		// 弾速は全弾に加算、ホーミング加算はロック中（強ホーミング）の弾だけに効かせる。
		if (player_) {
			const PrecisionParams& pp = Gameplay::Of(player_).GetPrecisionParams();
			if (pp.enabled && precisionBlend_ > 0.0f) {
				speed += pp.speedAdd * precisionBlend_;
				if (isLocked) {
					homing += pp.homingAdd * precisionBlend_;
				}
			}
		}

		const float homeStrength = homeTarget ? homing : 0.0f;
		const int atk = ScaledPlayerAttack();
		if (playerChargeLevel_ >= 1.0f && playerBeam_) {
			// チャージ射撃はビーム：撃っている間はレティクルへ付いていき、通る所の敵すべてに当たり続ける。
			// 判定の太さはメイン武器の弾の大きさに合わせる（見た目の太さはエフェクト側）
			const PlayerBeamPart::Kind kind = (playerChargeLevel_ >= kChargeLevel2)
				? PlayerBeamPart::Kind::kCharge2 : PlayerBeamPart::Kind::kCharge1;
			if (chargeBeamId_ != PlayerBeamPart::kInvalidBeam) {
				playerBeam_->Stop(chargeBeamId_);
			}
			chargeBeamId_ = playerBeam_->Fire(kind, origin, dir, atk, sizeScale);
		} else {
			// 弾は aim plane に到達した時点で消滅させ、面より奥への乱射を防ぐ
			SpawnPlayerBullet(origin, dir, speed, lifetime,
				colliderGrowth, homeTarget, homeStrength,
				aimPlaneDistance_, bulletPrefab, atk, sizeScale);
		}
		SoundManager::GetInstance()->Play2DSound(playerChargeLevel_ >= 1.0f ? "se_player_beam" : "se_shot");
		playerAnim_.Trigger(playerChargeLevel_ >= 1.0f ? PlayerAnimState::kChargeRelease : PlayerAnimState::kShoot);
		// 攻撃系の飛行ユニットは、展開していない間は自機の射撃に合わせて支援射撃する
		if (flightUnit_) {
			flightUnit_->NotifyPlayerShot(true);
		}

		// 連射間隔はメイン武器 → 無ければプレイヤープレハブの ChargeParams.fireRate
		const float fr = mainWeapon ? mainWeapon->fireRate : Gameplay::Of(player_).GetChargeParams().fireRate;
		fireTimer_ = (fr > 0.0f) ? fr : kDefaultFireInterval;
		MarkPlayerAttack();
		timeSinceShot_ = 0.0f;

		// チャージ状態だった場合はリセット
		ResetGunCharge();
	}
}

void StagePlayScene::ResetGunCharge() {
	if (playerChargeLevel_ < 0.0f) {
		return;
	}
	playerChargeLevel_ = -1.0f;
	chargeTimer_ = 0.0f;
	chargeStage1Triggered_ = false;
	chargeStage2Triggered_ = false;
	if (reticle_) {
		reticle_->EndChargeAnimation();
	}
	auto* effectMgr = EffectManager::GetInstance();
	if (effectMgr && chargeHoldEffectHandle_ != kInvalidEffectHandle) {
		effectMgr->Stop(chargeHoldEffectHandle_);
		chargeHoldEffectHandle_ = kInvalidEffectHandle;
	}
}

int StagePlayScene::ConsumeGunCharge() {
	const int level = (playerChargeLevel_ >= kChargeLevel2) ? 2 : (playerChargeLevel_ >= 1.0f ? 1 : 0);
	ResetGunCharge();
	// 大技の溜めの間、RT の射撃を待っていた分は撃たない
	fireChordTimer_ = 0.0f;
	return level;
}

// 近接・弾・飛行ユニット・被弾・必殺技（射撃より後。弾はこのフレームに撃った物も進める）
void StagePlayScene::UpdateCombatAndSpecial(InputActionMap* actions, float worldDt, bool gameFrozen) {
	// 致命の一撃（ダウン中のボスの近くで Y）。始まったら終わるまで近接は進めない（同じ Y でコンボを出さない）
	TryBeginBossFinisher(actions);
	// ----- 近接攻撃（B/Y の 4 段コンボ / Y+B の溜め。MeleeComboPart）-----
	// 分身カウンターの近接派生中は World=0 のため上の gameFrozen ブロックに入れない。
	// MeleeComboPart は発生・スキ・溜めのタイマーと判定の出待ちを進めるので、
	// 派生中も Player dt で必ず呼ぶ必要がある。
	if ((!gameFrozen || jdMeleeCameraActive_) && !bossFinisher_.IsActive()) {
		const float dtP = GetScaledDeltaTime(TimeGroup::kPlayer);
		// 分身カウンターの選択中・派生中は通常の近接入力を受け付けない（派生が確定したフレームの二重発動を防ぐ）。
		// 盾を構えている間も近接は出せない
		meleeCombo_.Update(actions, dtP, !(justDodgeCounterActive_ || jdSelecting_ || shieldGuarding_));
	}

	// 弾の進行と寿命処理（World 時間軸で動かす）
	if (!gameFrozen) {
		// 機動系の RB のスロー中は、自機の弾だけ Player の時間で進める（ジャスト回避のスローは今までどおり World）
		const bool flightSlow = flightUnit_ && flightUnit_->IsTimeSlowActive();
		// 敵の部品（敵の動きに付ける）・ビーム・球。弾より先に進め、近接の当たりを同じフレームで見る
		UpdateEnemyRigs(worldDt);
		UpdateBullets(worldDt, flightSlow ? GetScaledDeltaTime(TimeGroup::kPlayer) : -1.0f);
		// 自機のビームも自機の弾と同じ時間で進める
		UpdatePlayerBeams(flightSlow ? GetScaledDeltaTime(TimeGroup::kPlayer) : worldDt);
	} else if (enemyRig_) {
		// 時間が止まっている間（ビューポートの Pause 等）も、部品をコアに付け直す（ImGui の調整がその場で見える）
		enemyRig_->Update(0.0f);
	}
	// 近接判定の追従・寿命処理。
	// 近接派生中はワールド完全停止だが、判定の寿命と当たり処理は進める必要があるので Player dt で動かす。
	{
		const float meleeDt = jdMeleeCameraActive_
			? GetScaledDeltaTime(TimeGroup::kPlayer) : worldDt;
		if (!gameFrozen || jdMeleeCameraActive_) {
			// 多段の判定（大技の回転斬り）のもう一度当たれるまでの時間は実時間で数える（ヒットストップでも進む）
			UpdateMelees(meleeDt, GetScaledDeltaTime(TimeGroup::kUI));
		}
	}
	// 飛行ユニット（RB の技・クールタイム。実時間で進む）
	// 致命の一撃の間は止めておく（機動系のスローが世界の時間を書き換えないように。終わったら続きから）
	if (!bossFinisher_.IsActive()) {
		UpdateFlightUnit(actions);
	}

	// 必殺技発動中は World が止まっていても必殺技自身の進行と UI 更新は走らせる
	if (!gameFrozen || specialActive_) {

		// プレイヤー被弾処理・UI更新
		UpdatePlayerDamageAndUI(worldDt);

		// 必殺技：発動入力検出 + 発動中タイマー進行
		UpdateSpecialMove(actions, worldDt);
		// ゲージ UI のスプライトサイズ更新
		UpdateSpecialGaugeUI();

#ifdef USE_IMGUI
		// Shatterline の割り方（Voronoiセル）と割れ順のプレビュー。発動中も Idle でも確認できる。
		shatterline_.DrawDebug();
#endif

		// 無敵フラグから HP.enabled を同期（CollisionManager の auto-damage を止める）
		// scene->Update 完了後に CollisionManager::Update が走るため、ここで反映すれば次の判定に間に合う
		RefreshPlayerHpInvincibility();

		// 必殺技の遅延削除キュー（GPU が使い終わるまで数フレーム持つ）とバリアの球の CB
		stormLock_.UpdateTrash(GetDxCore()->GetDeltaTime());
		shatterline_.UpdateTrash();

	}
}

// state.log：ArcanaAutoPlayer のハング検知・スタック判定の基準（フレーム末尾の位置・HP・シーン）
void StagePlayScene::WriteFrameStateLog() {
	// state.log: ArcanaAutoPlayer のハング検知（更新が止まる）・スタック判定（座標が動かない）の基準。
	// フレーム末尾でプレイヤーの最終位置・HP・シーンを毎フレーム記録する。
	if (!player_) {
		return;
	}
	const Vector3 p = player_->GetTranslate();
	const HP& hp = Gameplay::Of(player_).GetHP();
	SessionLogger::GetInstance()->Write(SessionLogger::Category::kState, SessionLogger::Level::kTrace,
		"frame=" + std::to_string(stateFrame_)
		+ " x=" + std::to_string(p.x) + " y=" + std::to_string(p.y) + " z=" + std::to_string(p.z)
		+ " hp=" + std::to_string(hp.currentHP) + "/" + std::to_string(hp.maxHP)
		+ " scene=" + SceneManager::GetInstance()->GetCurrentSceneName());
	++stateFrame_;
}

void StagePlayScene::Draw() {
	if (phase_ == Phase::kStageStart && stageStart_ && stageStart_->IsActive()) {
		DrawStageStart();
		return;
	}
	const bool drawBossWater = (bossWater_ && IsBossArenaVisible());
	// 波のシミュレーション（コンピュート）はシーン RT をバインドする前に回す
	if (drawBossWater) {
		bossWater_->DispatchSimulation();
	}
	// 大河の水面の反射 RT（映す物を鏡像で描く）。シーン RT を貼る前に描き、下で貼り直す
	if (riverWater_ && phase_ == Phase::kRail && camera_) {
		riverWater_->DispatchSimulation(); // 航跡の波（コンピュート）
		riverWater_->RenderReflection(*camera_, GetDynamicObjects(), GetDynamicAnimated());
	}

	// Skybox を最初に描画（深度書き込みなしの ReadOnly DSV）
	auto* commandList = GetDxCore()->GetCommandList();
	BindSceneTarget(true);
	DrawSkybox(skybox_.get());

	// 通常 DSV に戻し、3D オブジェクトの共通描画設定とライトを結ぶ
	BeginSceneObjects();

	// Scene の動的エンティティ描画
	DrawDynamicObjects();
	// 武器（ソケット追従）：静的モデルなので Object3D PSO のこの位置で描画する
	if (weapon_ && player_ && player_->GetVisible() && Gameplay::Of(player_).GetWeaponParams().enabled) {
		weapon_->Draw(GetDxCore());
	}
	if (shield_ && player_ && player_->GetVisible()) {
		if (const ShieldDef* sd = GetGameSession()->GetLoadoutState()->GetShield(); sd && !sd->modelFile.empty()) {
			shield_->Draw(GetDxCore());
		}
	}
	// 飛行ユニットのバックパックとファンネル（不透明）
	if (flightUnit_ && flightUnit_->IsInitialized() && player_ && player_->GetVisible()) {
		flightUnit_->DrawModels(GetDxCore());
	}
	DrawDynamicAnimated();
	// 自機の羽根（Spine2 に付けたスキニングのモデル）
	if (playerWings_) {
		playerWings_->Draw(GetDxCore());
	}

	// ボス戦の床（石畳＋水面）。不透明物の後・Primitive（半透明の弾など）の前。
	// 水面は深度を書くので、後から描く物は水面の上に出る。Primitive は自前でルートシグネチャを貼り直す
	if (drawBossWater && skybox_) {
		bossWater_->Draw(*camera_, skybox_->GetCubemapFilePath());
	}
	// ボスの必殺技 GravityOrb の岩と破片（不透明。地面の下から浮き上がる所は床の深度で隠れる）
	if (gravityOrb_ && phase_ == Phase::kBoss && camera_) {
		gravityOrb_->Draw(*camera_);
	}
	// 大河の水面。下の地形（川底）を乗算済み α で透かすので、地形を含む不透明物の後に描く
	if (riverWater_ && phase_ == Phase::kRail && skybox_) {
		riverWater_->Draw(*camera_, skybox_->GetCubemapFilePath());
	}

	// 雲海のレイマーチ。不透明物・水面の深度で止め、半透明（Primitive）の前に重ねる。水面には映さない
	if (stageEnv_ && phase_ == Phase::kRail && camera_) {
		stageEnv_->DrawRaymarchClouds(*camera_, Game::GetPostEffect()->GetSceneRenderTarget());
	}

	DrawDynamicPrimitives();

	// 死亡演出の昇る糸（加算・半透明。PrimitivePipeline に切り替える）
	if (playerDeath_ && camera_) {
		playerDeath_->Draw(camera_.get());
	}

	// 飛行ユニットのファンネル・バリア（加算・半透明）
	if (flightUnit_ && flightUnit_->IsInitialized()) {
		flightUnit_->Draw3D();
	}

	// LightningRuntime テスト描画
	if (lightningTest_ && lightningTest_->IsActive()) {
		lightningTest_->Draw();
	}

	// 必殺技 Storm Lock（バリアの球・ロックオン・電撃・雷）
	stormLock_.Draw();

	// 必殺技 Shatterline：崩壊の元絵のキャプチャと断裂線。飛び散る破片は PostEffect 後（DrawAfterPostEffect）に描く
	// ＝崩壊リビールの再反転による二重反転を回避する。
	shatterline_.DrawScene(commandList);

	// 盾のビーム（乗算済み α の半透明。20 番 §2。ルートシグネチャを替えるので、前の物の描画状態を壊さないようここで）
	if (IsShieldBeamVisible() && camera_) {
		beamShield_->Draw(*camera_);
	}
	// メイン武器のビームの刃（同じく乗算済み α の半透明）
	if (IsWeaponBladeVisible() && camera_) {
		weaponBlade_->Draw(*camera_);
	}
	// 刃の軌跡（刃をしまった後も消え切るまで描く）
	if (IsBladeTrailVisible() && camera_) {
		bladeTrail_->Draw(*camera_);
	}
	// 全シーン共通の GPUParticle + Effect Editor 描画
	DrawGlobalEffects();

	DrawSceneCameraGizmo();
	DrawDynamicAnimatedSkeletonDebug();

	// DebugDraw（スプライン可視化など）の出力
	LineRenderer::GetInstance()->SetCamera(camera_.get());
	LineRenderer::GetInstance()->Draw();

	// Effect Editor のプレビューは Game::Draw がシーンに関係なく描く
}

bool StagePlayScene::UpdateStageStart() {
	// 同期ロードの直後の 1 フレームは dt が大きい（ロードの間 HUB の最後の 1 枚が止まっていた）ので、降下が飛ばないよう切り詰める
	const float dt = (std::min)(GetScaledDeltaTime(TimeGroup::kUI), 1.0f / kMinDeltaTimeFps);
	stageStart_->Update(GetInput(), dt);
	if (!stageStart_->IsActive()) {
		// 終わった（RestoreStageEnvironment 済み）。このフレームからレール
		phase_ = Phase::kRail;
		prevPhase_ = Phase::kRail;
		return false;
	}
	camera_->UpdateShake(dt);
	camera_->Update();
	UpdateDebugCameraIfActive();
	// 施設・コクピット・機体などの行列は、このフレームのカメラができてから作る
	// コクピットの六角形のディゾルブはシェーダの SV_Position（描画解像度のピクセル）で並べるので、描画解像度を渡す
	stageStart_->LateUpdate(dt, { static_cast<float>(GetDxCore()->GetRenderWidth()), static_cast<float>(GetDxCore()->GetRenderHeight()) });
	// スラスターの噴射（EffectManager）。演出の間もエフェクトを進める
	UpdateGlobalEffects(camera_.get(), GetDxCore()->GetDeltaTime());
	if (skybox_) {
		skybox_->Update(dt);
	}
	// 射出口の向こうの雲（流れ・遠景の雲の視差）は雲の上の仮の目の位置で進める
	if (stageEnv_ && stageStart_->DrawsCloudsThroughExit()) {
		const Vector3 e = camera_->GetTranslate();
		const Vector3 o = stageStart_->GetSkyViewOffset();
		stageEnv_->UpdateClouds(dt, Add(e, o));
	}
	UpdateDynamicObjects();
	UpdateDynamicAnimated(dt);
	return true;
}

void StagePlayScene::DrawStageStart() {
	auto* commandList = GetDxCore()->GetCommandList();
	// 表示板の中身を RenderTexture へ（RTV とビューポートを切り替えるので、シーンの RT を描き始める前に）
	stageStart_->RenderBoardTexture(commandList);
	// シーン RT は描画解像度
	SetSceneViewport();
	BindSceneTarget(true);
	DrawSkybox(skybox_.get());
	BeginSceneObjects();
	// 施設とコクピット（一人称）／演出専用の機体（三人称）。ステージの物は離れた所にあり閉じた施設の中からは
	// 見えないので描かない。ゲームの自機は SetPlayerHidden で隠している
	stageStart_->Draw(GetDxCore());
	// 射出口の向こうの雲海：今のカメラを位置だけ雲の上へずらして描く。向き・画角は同じなので
	// トンネルの壁の深度で雲が隠れ、射出口の穴からだけ見える（レイマーチは不透明物の深度で止まる）
	if (stageEnv_ && camera_ && stageStart_->DrawsCloudsThroughExit()) {
		Camera skyCamera = *camera_;
		const Vector3 e = camera_->GetTranslate();
		const Vector3 o = stageStart_->GetSkyViewOffset();
		skyCamera.SetTranslate(Add(e, o));
		skyCamera.Update();
		stageEnv_->DrawRaymarchClouds(skyCamera, Game::GetPostEffect()->GetSceneRenderTarget());
	}
	DrawGlobalEffects();

	GetSpriteManager()->DrawSetting();
	// 一人称で射出口に近づくまぶしさ（ポーズメニューより下に）
	if (TextRenderer* tr = TextRenderer::GetInstance(); tr->IsInitialized()) {
		stageStart_->DrawScreenOverlay(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
		tr->Flush();
	}
	if (paused_) {
		DrawPauseMenu();
	}
	if (TextRenderer* tr = TextRenderer::GetInstance(); tr->IsInitialized()) {
		tr->Flush();
	}

	LineRenderer::GetInstance()->SetCamera(camera_.get());
	LineRenderer::GetInstance()->Draw();
}

bool StagePlayScene::HasBloomSources() const {
	return (phase_ == Phase::kStageStart && stageStart_ && stageStart_->HasBloom())
		|| (playerWings_ && playerWings_->HasBloom())
		|| (playerDeath_ && playerDeath_->HasBloom());
}

void StagePlayScene::DrawBloomSources() {
	if (stageStart_) {
		stageStart_->DrawBloom(GetDxCore());
	}
	// 羽根のディゾルブの縁（雲の上の展開・ボス戦の収納）
	if (playerWings_) {
		playerWings_->DrawBloom(GetDxCore());
	}
	// 死亡演出：自機がほどける縁・昇る糸
	if (playerDeath_) {
		playerDeath_->DrawBloom(GetDxCore());
	}
	// 盾のビーム
	if (IsShieldBeamVisible() && camera_) {
		beamShield_->DrawBloomPass(*camera_);
	}
	// メイン武器のビームの刃
	if (IsWeaponBladeVisible() && camera_) {
		weaponBlade_->DrawBloomPass(*camera_);
	}
	if (IsBladeTrailVisible() && camera_) {
		bladeTrail_->DrawBloomPass(*camera_);
	}
	// Shatterline で切断した敵の赤熱（溶接線・切り口）
	shatterline_.DrawBloom(GetDxCore());
}

void StagePlayScene::BurnPlayerWings(float seconds) {
	if (playerWings_) {
		playerWings_->Burn(seconds);
	}
}

void StagePlayScene::CollectWingBurnPoints(std::vector<Vector3>& out) {
	if (playerWings_) {
		playerWings_->CollectJointPositions(out);
	} else {
		out.clear();
	}
}

void StagePlayScene::FinishPlayerDeath() {
	SceneManager::GetInstance()->ChangeScene("GAMEOVER");
}

void StagePlayScene::RestorePlayerPose() {
	playerAnim_.SetSuspended(false);
	ApplyPlayerPose();
}

void StagePlayScene::BeginPlayerDeath(bool preview) {
	if (!player_ || !playerDeath_) {
		return;
	}
	StopAllPlayerBeams();
	// 敵のビーム・球・飛んでいる体は止める（死亡演出の間に当たらない・残らない）。部品は敵に付いたまま
	if (enemyBeam_) {
		enemyBeam_->Clear();
	}
	if (enemyBall_) {
		enemyBall_->Clear();
	}
	if (launchedEnemy_) {
		launchedEnemy_->Clear();
	}
	// 被弾・回避の点滅を止めて素の見た目から光らせる
	playerInvincibilityTimer_ = 0.0f;
	playerBlinkGlow_ = { 0.0f, 0.0f, 0.0f };
	player_->SetMaterialColor({ 1.0f, 1.0f, 1.0f, 1.0f });
	// 羽根があるのはレールの間だけ（着地の遷移で収納する）
	const PlayerDeathPart::Kind kind = phase_ == Phase::kRail ? PlayerDeathPart::Kind::kRail : PlayerDeathPart::Kind::kBoss;
	// 死亡演出の間は自機のアニメを PlayerDeathPart に任せる（ボス戦は Kneel を向こうが鳴らす。STG は railDeath を鳴らしてから）
	if (kind == PlayerDeathPart::Kind::kRail) {
		playerAnim_.PlayAndSuspend(PlayerAnimState::kRailDeath);
	} else {
		playerAnim_.SetSuspended(true);
	}
	playerDeath_->Begin(kind, player_, preview);
}

void StagePlayScene::SetPlayerHidden(bool hidden) {
	if (player_) {
		player_->SetVisible(!hidden);
	}
}

void StagePlayScene::RestoreStageEnvironment() {
	// 降下中に LSHIFT でスキップすると、後回しの初期化が残ったままここ（演出の終わり）へ来る
	CompleteDeferredInit();
	SetPlayerHidden(false);
	if (camera_) {
		camera_->SetNearClip(cameraNearClip_);
		camera_->SetFovY(baseFovY_);
	}
	// IBL は空の cubemap に、フォグ・平行光源・空は今のステージの時刻のセクションへ
	if (skybox_ && GetObject3DManager()) {
		GetObject3DManager()->SetEnvironmentTexture(skybox_->GetCubemapFilePath());
	}
	if (stageEnv_) {
		stageEnv_->Reset(railStage_ ? railStage_->GetStageSeconds() : 0.0f);
	}
}

void StagePlayScene::BeginCloudTop() {
	// 雲の上（S4、F6）：レールは t=0 から進める。自機は飛ぶ姿勢で、羽根はたたんだ形から付け根から現れて開く。
	// カメラは自機の右上前方からレールのカメラへ回り込み、その間は操作を受け付けない
	CompleteDeferredInit();   // 自機・羽根・レティクルを使う
	ApplyPlayerPose();
	if (cloudTopIntro_) {
		cloudTopIntro_->Begin();
		if (playerWings_) {
			playerWings_->Deploy(cloudTopIntro_->GetWingDeployDelay());
		}
	}
	aimInitialized_ = false;
	if (reticle_) {
		reticle_->ResetToCenter();
	}
}

void StagePlayScene::ApplyPlayerLook() {
	ARC_PROFILE_SCOPE("StagePlayScene::ApplyPlayerLook");
	if (!player_) {
		return;
	}
	player_->SetEnvironmentCoefficient(playerLook_.environmentCoefficient);
	if (playerLook_.overrideMaterial) {
		player_->SetMetallicRoughness(playerLook_.metallic, playerLook_.roughness);
	}
	const float g = playerLook_.baseGlow;
	// 死亡演出のエーテルの光も下地に足す
	const Vector3 death = playerDeath_ ? playerDeath_->GetBodyGlow() : Vector3{ 0.0f, 0.0f, 0.0f };
	player_->SetEmissive({ g + playerBlinkGlow_.x + death.x, g + playerBlinkGlow_.y + death.y, g + playerBlinkGlow_.z + death.z });
}

bool StagePlayScene::IsCloudTopIntroActive() const {
	return cloudTopIntro_ && cloudTopIntro_->IsActive();
}

bool StagePlayScene::IsBossArenaVisible() const {
	// 谷の出口（168 秒〜）で海が見え始める。闘技場のモデル（streamGroup "BossArena"）は 160 秒に作る
	constexpr float kShowSec = 150.0f;
	if (phase_ == Phase::kLanding || phase_ == Phase::kBoss) {
		return true;
	}
	return phase_ == Phase::kRail && railStage_ && railStage_->GetStageSeconds() >= kShowSec;
}

void StagePlayScene::ApplyPlayerPose() {
	if (!player_) {
		return;
	}
	// どのクリップを鳴らすかは PlayerAnimPart（Resources/Json/Tuning/PlayerAnim/*.json、25 番）。
	// STG は railStand（Launch の最後のコマで止める＝スタート演出の機体と同じ姿勢のまま渡す）、
	// ボス戦と着陸で足場に着いた後は bossIdle。フェーズが替わったので 1 回きり・押している間はやめる
	// 自機のアニメは自機の時間（Player）で進める：近接の派生でワールドを止めても技のアニメは動く
	player_->SetTimeGroup(TimeGroup::kPlayer);
	playerAnim_.SetPlayer(player_);
	playerAnim_.SetMode(CurrentPlayerAnimMode());
	playerAnim_.ClearActions();
	playerAnim_.Replay();
}

PlayerAnimMode StagePlayScene::CurrentPlayerAnimMode() const {
	const bool ground = phase_ == Phase::kBoss
		|| (phase_ == Phase::kLanding && bossStage_ && bossStage_->HasLandingTouchedDown());
	return ground ? PlayerAnimMode::kGround : PlayerAnimMode::kRail;
}

void StagePlayScene::SyncPlayerAnim(float dt) {
	if (!player_) {
		return;
	}
	const PlayerAnimMode mode = CurrentPlayerAnimMode();
	playerAnim_.SetMode(mode);
	// チャージ 1 段目が溜まった後：STG は滑空（8 番 §2.2.1）。地上のチャージの構え（chargeHold）は鳴らさない
	// （2026-11-28 ユーザー：チャージは撃たずにいると 3 秒で溜まるので、構えが移動のダッシュ・スキーを隠し続けていた）
	const bool charged = chargeStage1Triggered_;
	playerAnim_.SetRailGlide(mode == PlayerAnimMode::kRail && charged);
	playerAnim_.SetGroundMove(mode == PlayerAnimMode::kGround ? playerAnimGroundMove_ : Vector2{ 0.0f, 0.0f });
	playerAnim_.SetHeld(PlayerAnimState::kPrecisionAim, precisionHeld_);
	playerAnim_.SetHeld(PlayerAnimState::kShieldGuard, shieldGuarding_);
	// 必殺技：どちらも段ごと（Shatterline は構え → 一閃〈崩壊も〉 → 硬直。今はどの段も堂々とした立ち姿勢）
	// Storm Lock：バリアと終わりは立ち姿勢、ロックオン＋チャージは右手で払って溜める、一斉発射は両腕を広げる
	const StormLockPart::PoseStage lockStage = (specialActive_ && equippedSpecial_ == SpecialKind::kStormLock)
		? stormLock_.GetPoseStage() : StormLockPart::PoseStage::kNone;
	playerAnim_.SetHeld(PlayerAnimState::kStormLock,
		lockStage == StormLockPart::PoseStage::kBarrier || lockStage == StormLockPart::PoseStage::kEnd);
	playerAnim_.SetHeld(PlayerAnimState::kStormLockLock, lockStage == StormLockPart::PoseStage::kLock);
	playerAnim_.SetHeld(PlayerAnimState::kStormLockFire, lockStage == StormLockPart::PoseStage::kFire);
	const ShatterlinePart::PoseStage stage = (specialActive_ && equippedSpecial_ == SpecialKind::kShatterline)
		? shatterline_.GetPoseStage() : ShatterlinePart::PoseStage::kNone;
	playerAnim_.SetHeld(PlayerAnimState::kShatterlineCharge, stage == ShatterlinePart::PoseStage::kCharge);
	playerAnim_.SetHeld(PlayerAnimState::kShatterlineSlash, stage == ShatterlinePart::PoseStage::kSlash);
	playerAnim_.SetHeld(PlayerAnimState::kShatterlineRecover, stage == ShatterlinePart::PoseStage::kRecover);
	playerAnim_.Update(dt);
}

Vector2 StagePlayScene::GroundMoveToPlayerLocal(Vector2 moveDelta) const {
	if (!bossStage_) {
		return { 0.0f, 0.0f };
	}
	Vector3 gfwd, gright;
	bossStage_->ComputeGroundBasis(gfwd, gright);
	const float wx = gright.x * moveDelta.x + gfwd.x * moveDelta.y;
	const float wz = gright.z * moveDelta.x + gfwd.z * moveDelta.y;
	// 自機の向き（yaw = atan2(x, z)）の前 (sin, cos) と右 (cos, -sin) へ写す
	const float s = std::sin(bossFacingYaw_);
	const float c = std::cos(bossFacingYaw_);
	return { wx * c - wz * s, wx * s + wz * c };
}

void StagePlayScene::TriggerDodgeAnim(Vector2 moveDelta, float startClipTime) {
	const bool ground = CurrentPlayerAnimMode() == PlayerAnimMode::kGround;
	const Vector2 dir = ground ? GroundMoveToPlayerLocal(moveDelta) : moveDelta;
	PlayerAnimState state = ground ? PlayerAnimState::kGroundDodgeNeutral : PlayerAnimState::kRailDodgeNeutral;
	if (std::sqrt(dir.x * dir.x + dir.y * dir.y) > kNearZero) {
		if (std::fabs(dir.x) >= std::fabs(dir.y)) {
			if (ground) {
				state = dir.x < 0.0f ? PlayerAnimState::kGroundDodgeLeft : PlayerAnimState::kGroundDodgeRight;
			} else {
				state = dir.x < 0.0f ? PlayerAnimState::kRailDodgeLeft : PlayerAnimState::kRailDodgeRight;
			}
		} else {
			if (ground) {
				state = dir.y < 0.0f ? PlayerAnimState::kGroundDodgeBack : PlayerAnimState::kGroundDodgeForward;
			} else {
				state = dir.y < 0.0f ? PlayerAnimState::kRailDodgeDown : PlayerAnimState::kRailDodgeUp;
			}
		}
	}
	playerAnim_.Trigger(state, startClipTime);
}

void StagePlayScene::StopDodgeAnim() {
	// 回避の状態は RailDodgeNeutral〜GroundDodgeRight に並んでいる
	for (int s = static_cast<int>(PlayerAnimState::kRailDodgeNeutral); s <= static_cast<int>(PlayerAnimState::kGroundDodgeRight); ++s) {
		playerAnim_.Stop(static_cast<PlayerAnimState>(s));
	}
}

void StagePlayScene::Seek(float seconds) {
	CompleteDeferredInit();
	if (cloudTopIntro_) {
		cloudTopIntro_->Cancel();
	}
	if (playerDeath_) {
		playerDeath_->Cancel();
	}
	// Boss/Landing 中に Rail タイムラインを Seek したら Rail へ戻す（ボス・地面・コントローラを掃除）。
	if (phase_ != Phase::kRail) {
		if (stageStart_) {
			stageStart_->Skip();
		}
		if (bossStage_) {
			bossStage_->Reset();
		}
		bossBattleActive_ = false;
		phase_       = Phase::kRail;
		prevPhase_   = Phase::kRail;
		landingTimer_ = 0.0f;
	}
	Scene::Seek(seconds);
	if (railStage_) {
		railStage_->Seek(seconds);
	}
	pacing_.OnSeek(seconds);
	// 環境セクションはクロスフェードを挟まず即時適用する（巻き戻しで色を確認するため）。
	if (stageEnv_) {
		stageEnv_->Reset(seconds);
	}
	// 大河の水面のロード窓より後へ飛んだら、その場で読み終える
	if (riverWater_) {
		riverWater_->Seek(seconds);
	}
	// ストリーミング：作る時刻より後へ飛んだらその場で作る（前へ戻っても捨てない。破棄は L9 の後半）
	if (streaming_) {
		streaming_->Seek(seconds);
	}
}

// IRailStageHost::GetPlayer() の実装。AnimatedObject3DInstance の完全型が必要なため .cpp で定義。
IImGuiEditable* StagePlayScene::GetPlayer() const {
	return player_;
}

// IRailStageHost::RegisterEnemyController() の実装。unique_ptr<EnemyController> の値渡しには
// 完全型（デストラクタ）が必要なため .cpp で定義。
void StagePlayScene::RegisterEnemyController(std::unique_ptr<EnemyController> ctrl) {
	GameScene::RegisterEnemyController(std::move(ctrl));
}

void StagePlayScene::RebuildCloudShaft() {
	if (!railStage_ || !stageEnv_ || !stageEnv_->GetCloudRaymarcher()) {
		return;
	}
	// レールの降下区間を 16 点で拾う（レールを直せば穴も付いてくる）
	std::vector<Vector3> shaftPath;
	for (int i = 0; i < kCloudShaftSampleCount; ++i) {
		const float sec = kCloudShaftStartSec + (kCloudShaftEndSec - kCloudShaftStartSec) * static_cast<float>(i) / kCloudShaftSampleLastIndex;
		shaftPath.push_back(railStage_->SampleCameraPathAtSec(sec));
	}
	stageEnv_->GetCloudRaymarcher()->SetShaftPath(shaftPath);
	// 雲の流れの向き＝自機の最初の進行方向（レール t=0 から少し先への向き）。雲はこの逆へ流れる
	const Vector3 a = railStage_->SampleCameraPathAtSec(0.0f);
	const Vector3 b = railStage_->SampleCameraPathAtSec(kCloudFlowDirectionSampleSec);
	stageEnv_->SetCloudFlowDirection({ b.x - a.x, b.z - a.z });
}

// IRailStageHost::EnsureCameraPathSpline() の実装。
// レールカメラの走行スプラインをシーンの持ち物にすることで、シーン JSON に載せて
// エンジン内エディタ / Blender の両方から編集できるようにする。
SplineCurveActor* StagePlayScene::EnsureCameraPathSpline(const std::vector<Vector3>& defaultPoints) {
	// 既にシーンにあるならそれを使う（JSON からロードされたものが最優先）
	for (const auto& sp : GetDynamicSplineList()) {
		if (sp && Gameplay::Of(sp).GetTag() == EntityTag::kCameraPathSpline) {
			return sp.get();
		}
	}

	// 無ければ既定値を種にして作る。こうしておくと初回起動で Hierarchy に現れ、
	// Save Scene すれば JSON 化されて以後は完全にデータとして扱える（自動移行）。
	SplineCurveActor* added = AddDynamicSplineActor(EntityTag::kCameraPathSpline);
	added->SetName("CameraPath");
	added->MutablePoints() = defaultPoints;
	return added;
}

// IRailStageHost::ClearWaveRuntimeState() の実装。RailStagePart::Seek() から host_ 経由で呼ばれる。
// 現在生きている敵・弾・スプライン追従敵・敵コントローラをすべて掃除する
// （enemyControllers_ は持っている敵のポインタがダングリングになるので必ずクリアする）。
void StagePlayScene::ClearWaveRuntimeState() {
	ClearCombatRuntime();
	meleeCombo_.Reset();
	// 敵の部品・ビーム・球（部品は敵と一緒に下で消えるが、持っているポインタを先に捨てる）
	ClearEnemyRigs();
	// 敵・ボスと、自機/敵の弾・近接判定を遅延破棄する。
	// 非アニメ Object3D の敵（ScreenHover/Static 型プレハブ例: HoverEnemy=kind:Object3D）も含める。
	// これを漏らすと Seek のたびに固定敵が消えず、再スポーンで分身する。
	DestroyDynamicEntitiesIf([](IImGuiEditable* e) {
		const EntityTag t = Gameplay::Of(e).GetTag();
		return t == EntityTag::kEnemy || t == EntityTag::kBoss || t == EntityTag::kEnemyGuard
			|| t == EntityTag::kPlayerBullet || t == EntityTag::kEnemyAttack
			|| t == EntityTag::kPlayerMelee;
	});
}

// IBossStageHost::ClearBossRuntimeState() の実装。BossStagePart::Reset() から host_ 経由で呼ばれる。
// 敵/弾/敵コントローラ掃除は Wave 用と共通。加えてボス戦専用の Terrain（地面）Primitive も掃除する。
void StagePlayScene::ClearBossRuntimeState() {
	ClearWaveRuntimeState();
	// プリミティブに限る。シーン JSON の地形（CanyonTerrain など Object3D の Terrain）まで消すと、
	// Debug の自動保存で配置から消えてしまう（2026-11-24 に谷の地形が消えた）
	DestroyDynamicEntitiesIf([](IImGuiEditable* e) {
		return dynamic_cast<PrimitiveInstance*>(e) != nullptr && Gameplay::Of(e).GetTag() == EntityTag::kTerrain;
	});
}

// IRailStageHost::TriggerRetreatForWaveEntry() の実装。EnemyController の完全型が必要なため .cpp で定義。
void StagePlayScene::TriggerRetreatForWaveEntry(int waveEntryIndex) {
	if (EnemyController* ctrl = FindEnemyControllerByWave(waveEntryIndex)) {
		ctrl->TriggerRetreat();
	}
}

Camera* StagePlayScene::GetCamera() {
	return camera_.get();
}

bool StagePlayScene::OnViewportPrefabDrop(const std::string& prefabName, float relX, float relY) {
	return railStage_ ? railStage_->OnViewportPrefabDrop(prefabName, relX, relY) : false;
}

float StagePlayScene::GetCameraProgressT() const {
	return railStage_ ? railStage_->GetCameraProgressT() : -1.0f;
}

float StagePlayScene::GetSeekMaxSeconds() const {
	return seekMaxSec_;
}

// =====================================================================
// =====================================================================
// シーン保存 / 読込
//   本体は GameScene に集約済み（JSON の形は SceneSerializer が持つ）。
//   ここには StagePlay 固有の差分だけを置く。
// =====================================================================

std::string StagePlayScene::GetSceneJsonName() const {
	return "StagePlayScene";
}

bool StagePlayScene::ShouldSkipOnSave(const IImGuiEditable* entity, EntityTag tag) const {
	// プレイヤーは常にプレハブから復元する（collider 等のプレハブ属性を確実に反映するため）
	if (tag == EntityTag::kPlayer) {
		return true;
	}
	// 弾・攻撃判定は一時オブジェクト
	if (tag == EntityTag::kPlayerBullet || tag == EntityTag::kEnemyAttack) {
		return true;
	}
	// 敵・ボスは Wave JSON からスポーンするランタイム実体。**シーン JSON には絶対に保存しない**
	// （プレイ中に自動保存が走ると、湧いた敵がマップオブジェクトとして焼き込まれてしまうため）。
	if (tag == EntityTag::kEnemy || tag == EntityTag::kBoss) {
		return true;
	}
	// 敵の外殻（Rusher の頭骨）・部品・球もランタイム実体
	if (tag == EntityTag::kEnemyGuard) {
		return true;
	}
	if ((enemyRig_ && enemyRig_->IsRigEntity(entity)) || (enemyBall_ && enemyBall_->IsBallEntity(entity))) {
		return true;
	}
	// 吹っ飛ばしの身代わりもランタイム実体
	if (launchedEnemy_ && launchedEnemy_->IsLaunchedEntity(entity)) {
		return true;
	}
	// 谷の障害物が崩れた部品も同じくランタイム実体
	if (railStage_ && railStage_->IsObstacleDebris(entity)) {
		return true;
	}
	// 敵が落とした物も
	if (railStage_ && railStage_->IsLootDrop(entity)) {
		return true;
	}
	// ランタイム UI（HP バー / 必殺ゲージ）は毎回建て直すので保存しない
	if (entity == hpBarBackground_ || entity == hpBarForeground_ ||
		entity == gaugeBarBackground_ || entity == gaugeBarForeground_) {
		return true;
	}
	return false;
}

bool StagePlayScene::ShouldSkipOnLoad(const SceneEntityDesc& desc) const {
	// 過去の汚れた save 対策：一時オブジェクト・ランタイム敵が混ざっていても復元しない
	if (desc.tag == EntityTag::kPlayerBullet || desc.tag == EntityTag::kEnemyAttack) {
		return true;
	}
	if (desc.tag == EntityTag::kEnemy || desc.tag == EntityTag::kBoss) {
		return true;
	}
	if (desc.kind == SceneEntityDesc::Kind::kSprite &&
		std::ranges::find(kRuntimeSpriteNames, desc.name) != std::end(kRuntimeSpriteNames)) {
		return true;
	}
	return false;
}

bool StagePlayScene::ShouldStreamOnLoad(const SceneEntityDesc& desc) const {
	// 時刻表にあるグループだけ後で作る。知らないグループ（まだ時刻の決まっていない "Canyon" など）はすぐ作る
	return streaming_ && streaming_->HasGroup(desc.streamGroup);
}

void StagePlayScene::OnBeforeSceneLoad() {
	// 全エンティティが消えるので、それを指す参照とゲーム状態を落とす
	player_ = nullptr;
	// 敵のコントローラは持っている敵のポインタがダングリングになるので必ず捨てる（Seek リセットと同様）
	ClearCombatRuntime();
	ResetDodgeState();
}

void StagePlayScene::OnAfterSceneLoad() {
	RelinkPlayerAfterSceneLoad();
	RebindRailAfterSceneLoad();
	RebuildUiAfterSceneLoad();
}

void StagePlayScene::RelinkPlayerAfterSceneLoad() {
	// 復元されたエンティティから player_ を貼り直す
	for (const auto& a : GetDynamicAnimated()) {
		if (a && Gameplay::Of(a).GetTag() == EntityTag::kPlayer) {
			player_ = a.get();
			break;
		}
	}

	// Player はセーブに含めないため、存在しなければプレハブから再生成する
	if (!player_) {
		player_ = dynamic_cast<AnimatedObject3DInstance*>(InstantiatePrefab("player", { 0.0f, 0.0f, 0.0f }));
		if (player_) {
			player_->SetName("Player");
		}
	}
	// 新モデルはクリップが複数あり既定のアニメが付かない（T ポーズになる）ので姿勢を差す
	ApplyPlayerPose();
}

void StagePlayScene::RebindRailAfterSceneLoad() {
	// dynamicSplines_ を作り直したので、レールカメラの走行スプラインを取り直す。
	// これを忘れると解放済みのスプラインを指したまま走る（Auto Reload で毎回踏む）。
	if (railStage_) {
		railStage_->RebindCameraPath();
	}
	// 雲海の縦穴もレールから拾い直す（ここより前はレールが既定の仮の形で、穴が降下ルートとずれる）
	RebuildCloudShaft();
}

void StagePlayScene::RebuildUiAfterSceneLoad() {
	// シーンの動的スプライトを全削除したので UI スプライトを建て直す（生ポインタの dangling 回避）
	InitializeHPBarUI();
	InitializeSpecialGaugeUI();
	if (player_) {
		Gameplay::Of(player_).GetHP().enabled = true;
	}
}

void StagePlayScene::InitializeHPBarUI() {
	hpBarBackground_ = nullptr;
	hpBarForeground_ = nullptr;

	if (!GetSpriteManager()) {
		return;
	}

	const Vector2 hpBarPos{ hpBarPosX_, hpBarPosY_ };

	// 赤ゲージ背景（補間で遅延追従）
	auto bgSprite = std::make_unique<SpriteInstance>();
	bgSprite->Initialize(GetSpriteManager(), DefaultTextures::kWhite, "HPBarBackground");
	bgSprite->SetPosition(hpBarPos);
	bgSprite->SetSize({ hpBarMaxWidth_, hpBarHeight_ });
	bgSprite->SetColor({ 1.0f, 0.0f, 0.0f, 1.0f });
	hpBarBackground_ = AdoptDynamicSprite(std::move(bgSprite));

	// 緑ゲージ前景（現在HP に即時追従）
	auto fgSprite = std::make_unique<SpriteInstance>();
	fgSprite->Initialize(GetSpriteManager(), DefaultTextures::kWhite, "HPBarForeground");
	fgSprite->SetPosition(hpBarPos);
	fgSprite->SetSize({ hpBarMaxWidth_, hpBarHeight_ });
	fgSprite->SetColor({ 0.0f, 1.0f, 0.0f, 1.0f });
	hpBarForeground_ = AdoptDynamicSprite(std::move(fgSprite));

	hpBarCurrentRatio_ = 1.0f;
	hpBarTargetRatio_ = 1.0f;

	// プレイヤー HP を有効化（プレハブで enabled=false の場合に備えて）
	if (player_) {
		Gameplay::Of(player_).GetHP().enabled = true;
	}
}

namespace {
	/// <summary>ジャスト回避中にすり抜ける攻撃か（回避できる攻撃はジャスト回避の間は当たらない）</summary>
	/// <param name="justInv">ジャスト回避中か</param>
	/// <param name="dd">攻撃の性質</param>
	/// <returns>すり抜けるなら true</returns>
	bool PassesThroughJustDodge(bool justInv, const DamageDealer& dd) {
		return justInv && dd.dodgeable;
	}
}

void StagePlayScene::UpdatePlayerDamageAndUI(float deltaTime) {
	ARC_PROFILE_SCOPE("StagePlayScene::UpdatePlayerDamageAndUI");
	if (!player_) {
		return;
	}

	// シェイクオフセットの計算を進める。実時間で進める（近接のヒットストップ・ジャスト回避で世界の時間を止めている間も揺れが解けるように）
	if (camera_) {
		camera_->UpdateShake(GetScaledDeltaTime(TimeGroup::kUI));
	}

	// ----- 無敵状態の集約（無敵の発生源で点滅色を出し分ける）-----
	if (playerInvincibilityTimer_ > 0.0f) {
		playerInvincibilityTimer_ -= deltaTime;
	}
	if (shootLockoutTimer_ > 0.0f) {
		shootLockoutTimer_ -= deltaTime;
	}

	PlayerInvincibility inv;
	inv.just    = justDodgeActive_;                                    // ジャスト回避中：無敵・点滅なし
	inv.dodge   = dodgeActive_ && dodgeTimer_ <= dodgeIFrameDuration_; // 回避無敵：水色点滅
	inv.damage  = playerInvincibilityTimer_ > 0.0f;                    // 被弾無敵：赤/白点滅
	inv.special = (specialActive_ && specialInvincible_) || bossFinisher_.IsActive(); // 必殺技発動中（後隙除く）・致命の一撃の間：完全無敵
	ApplyInvincibilityBlink(inv);

	// ----- 敵攻撃との接触判定（敵弾＋突進）-----
	// ジャスト回避中は回避できる攻撃をスルー。それ以外は、回避ジャスト窓内の接触＝ジャスト回避成立、
	// 各種無敵中＝ダメージ無効、いずれでもなければ通常被弾。死亡演出の間は当たらない。
	// 回避できない攻撃（DamageDealer::dodgeable=false。ボスの必殺技）は無敵・バリア・ガードのどれも効かない。
	// ガード・ジャスト回避・バリア・被弾のどれかで処理した攻撃は ConsumeIncomingHit で消し、同じ攻撃が続けて当たらないようにする
	const bool stageClearing = (phase_ == Phase::kBoss && clearSeq_.IsActive());
	if (!IsPlayerDying() && !stageClearing) {
		IncomingHit hit;
		hit.sourcePos = player_->GetTranslate();
		FindEnemyProjectileHit(inv.just, hit);
		if (!hit.found) {
			FindEnemyContactHit(inv.just, hit);
		}
		if (!hit.found) {
			FindEnemyAttackVolumeHit(inv.just, hit);
		}

		// 防御系のバリア（RB）が張られている間は、バリアが受ける（ジャスト回避もダメージも起きない。20 番 §3.2）
		// 回避中でも先にバリアが受ける（バリアの間はジャスト回避が起きない）。被弾無敵・必殺技の無敵の間は減らさない
		// 回避できない攻撃（ボスの必殺技）はバリアも通る。ガード不能の攻撃は受けられる
		if (hit.found && hit.dodgeable && !inv.damage && !inv.special && flightUnit_ &&
			flightUnit_->TryAbsorbHit(DifficultyProfile::ScaleInt(hit.damage, GetGameSession()->GetDifficultyProfile()->GetDamageScale()))) {
			ConsumeIncomingHit(hit);
			hit.found = false;
		}
		if (hit.found && TryGuardIncomingHit(hit)) {
			hit.found = false;
		}
		if (hit.found) {
			ResolveIncomingHit(hit, inv);
		}
	}

	UpdateHPBarUI();

	// HP=0 で死亡演出（19_GameOverAndDifficulty.md §1）→ 終わったらゲームオーバー画面へ（FinishPlayerDeath。リトライ方法はGameOverSceneで選択）
	if (Gameplay::Of(player_).GetHP().IsDead() && !gameOverTriggered_) {
		gameOverTriggered_ = true;
		SessionLogger::GetInstance()->Write(SessionLogger::Category::kEvent, SessionLogger::Level::kInfo,
			"GAMEOVER reason=player_dead x=" + std::to_string(playerInputOffset_.x) + " y=" + std::to_string(playerInputOffset_.y));
		// 調整用の演出（preview）中に死んだら、本番の演出で始め直す
		if (playerDeath_) {
			BeginPlayerDeath(false);
		} else {
			SceneManager::GetInstance()->ChangeScene("GAMEOVER");
		}
	}
}

void StagePlayScene::ApplyInvincibilityBlink(PlayerInvincibility inv) {
	const bool invincible = inv.just || inv.dodge || inv.damage || inv.special;

	// 色のコマは発光を足して色を付ける（色を掛ける作りだと、青い自機の新モデルに赤を掛けてもほぼ黒になり、
	// 被弾が白のコマ＝自機の青だけに見えた。2026-10-19 実機）。半透明は今まで通り色の α
	const float blinkFreq = damageBlinkFrequency_;
	constexpr Vector3 kNoGlow = { 0.0f, 0.0f, 0.0f };
	if (IsPlayerDying()) {
		// 死亡演出の間は点滅させない（エーテルの光は ApplyPlayerLook が足す）
		playerBlinkGlow_ = kNoGlow;
	} else if (inv.just) {
		// ジャスト回避中は無敵だが点滅させない（ソリッド表示）
		player_->SetMaterialColor({ 1.0f, 1.0f, 1.0f, 1.0f });
		playerBlinkGlow_ = kNoGlow;
	} else if (inv.dodge) {
		// 回避（〜ジャスト窓〜回避無敵）：水色／素の点滅
		float phase = std::fmod(dodgeTimer_ * blinkFreq, 1.0f);
		player_->SetMaterialColor({ 1.0f, 1.0f, 1.0f, damageBlinkAlpha_ });
		playerBlinkGlow_ = phase < 0.5f ? kNoGlow : dodgeBlinkEmissive_;
	} else if (inv.damage) {
		// 被弾無敵：赤／素の点滅
		float phase = std::fmod(playerInvincibilityTimer_ * blinkFreq, 1.0f);
		player_->SetMaterialColor({ 1.0f, 1.0f, 1.0f, damageBlinkAlpha_ });
		playerBlinkGlow_ = phase < 0.5f ? kNoGlow : damageBlinkEmissive_;
	} else if (wasInvincible_) {
		// 無敵終了直後に通常色へ戻す（1度だけ）
		player_->SetMaterialColor({ 1.0f, 1.0f, 1.0f, 1.0f });
		playerBlinkGlow_ = kNoGlow;
	}
	wasInvincible_ = invincible;
}

void StagePlayScene::TakeAttackProps(IncomingHit& hit, const DamageDealer& dd) {
	hit.guardable = dd.guardable;
	hit.dodgeable = dd.dodgeable;
	hit.justDodgeable = dd.justDodgeable;
}

void StagePlayScene::FindEnemyProjectileHit(bool justInv, IncomingHit& hit) {
	// 敵弾の当たり判定はプレハブのカプセル。中心・軸は UpdatePlayerColliderPose が決めたもの（デバッグ描画と同じ）
	if (!Gameplay::Of(player_).HasColliderPose()) {
		UpdatePlayerColliderPose();
	}
	const Collider& playerCol = Gameplay::Of(player_).GetCollider();
	const Vector3 bodyCenter = Gameplay::Of(player_).GetColliderPoseCenter();
	const Vector3* capsuleAxes = Gameplay::Of(player_).GetColliderPoseAxes();

	// 敵弾（最初に当たった 1 発だけを見る）。ジャスト回避中は回避できる攻撃を探さない（回避できない攻撃だけ当たる）
	ForEachEnemyBullet([&](PrimitiveInstance* bullet) {
		if (hit.found) {
			return;
		}
		if (PassesThroughJustDodge(justInv, Gameplay::Of(bullet).GetDamageDealer())) {
			return;
		}
		const Vector3* bp = bullet->GetEditableTranslate();
		if (!bp) {
			return;
		}
		const float bulletR = Gameplay::Of(bullet).GetCollider().radius;
		if (CollisionGeometry::TestSphereCapsule(*bp, bulletR, bodyCenter, capsuleAxes,
			playerCol.capsuleHeight, playerCol.capsuleRadius)) {
			hit.damage = Gameplay::Of(bullet).GetDamageDealer().damage;
			if (hit.damage <= 0) {
				hit.damage = defaultContactDamage_;
			}
			hit.bullet = bullet;
			TakeAttackProps(hit, Gameplay::Of(bullet).GetDamageDealer());
			// 弾の発射元は不明なので画面上最近の敵を演出対象にする。ただしボスは Enemy タグ
			// ではないため nearestEnemy_ が更新されず、STG時代の破棄済みポインタが残ったまま
			// になりうる（ダングリング参照でクラッシュする）。ボス戦はボス本体を直接使う。
			hit.attacker = (phase_ == Phase::kBoss && bossStage_) ? bossStage_->GetBossEntity() : nearestEnemy_;
			hit.sourcePos = *bp;
			hit.found = true;
		}
	});

	// 敵のビーム（Turret）と CreateBall の球（27 番 §4.2・§6）。ジャスト回避中は回避できる物を見ない
	if (!hit.found && enemyBeam_) {
		EnemyBeamPart::PlayerHit bh;
		if (enemyBeam_->FindPlayerHit(bodyCenter, capsuleAxes, playerCol.capsuleHeight, playerCol.capsuleRadius, justInv, bh)) {
			hit.beam = bh.id;
			hit.damage = bh.damage > 0 ? bh.damage : defaultContactDamage_;
			hit.attacker = bh.attacker;
			hit.sourcePos = bh.sourcePos;
			hit.guardable = bh.guardable;
			hit.dodgeable = bh.dodgeable;
			hit.justDodgeable = bh.justDodgeable;
			hit.found = true;
		}
	}
	if (!hit.found && enemyBall_) {
		EnemyBallPart::PlayerHit bh;
		if (enemyBall_->FindPlayerHit(bodyCenter, capsuleAxes, playerCol.capsuleHeight, playerCol.capsuleRadius, justInv, bh)) {
			hit.ball = bh.id;
			hit.damage = bh.damage > 0 ? bh.damage : defaultContactDamage_;
			hit.attacker = bh.attacker;
			hit.sourcePos = bh.sourcePos;
			hit.found = true;
		}
	}
}

void StagePlayScene::FindEnemyContactHit(bool justInv, IncomingHit& hit) {
	// 突進など「攻撃接触中」の敵（弾が当たっていない場合のみ。ただの移動接触は IsContactDamageActive()=false で除外）
	// 形どおり（球・カプセル・OBB）に判定する。谷の障害物は細長いカプセル／梁なので球の距離では合わない
	const Collider& pc = Gameplay::Of(player_).GetCollider();
	CollisionGeometry::WorldData pw;
	const bool playerShape = pc.enabled && CollisionManager::GetWorldData(player_, pc, pw);
	ForEachEnemyController([&](const EnemyController& ctrl) {
		if (!playerShape || hit.found) {
			return;
		}
		if (!ctrl.IsContactDamageActive() || !ctrl.GetEntity()) {
			return;
		}
		if (PassesThroughJustDodge(justInv, Gameplay::Of(ctrl.GetEntity()).GetDamageDealer())) {
			return;
		}
		IImGuiEditable* e = ctrl.GetEntity();
		const Vector3* ep = e->GetEditableTranslate();
		if (!ep) {
			return;
		}
		const Collider& ec = Gameplay::Of(e).GetCollider();
		CollisionGeometry::WorldData ew;
		if (!CollisionGeometry::TryGetWorldData(e, ec, ew)) {
			return;
		}
		if (CollisionGeometry::TestPair(pc, pw, ec, ew)) {
			hit.damage = Gameplay::Of(e).GetDamageDealer().damage;
			if (hit.damage <= 0) {
				hit.damage = defaultContactDamage_;
			}
			hit.attacker = e;
			hit.sourcePos = *ep;
			// 敵の本体は消せないので消費はしない（同じ敵が続けて当たらないのは被弾無敵に任せる）
			TakeAttackProps(hit, Gameplay::Of(e).GetDamageDealer());
			hit.found = true;
		}
	});
}

void StagePlayScene::FindEnemyAttackVolumeHit(bool justInv, IncomingHit& hit) {
	// 弾以外の敵攻撃判定（ボスの近接/突進の BossMeleeHit 等）。OBB もあるので CollisionManager と同じ判定を使う。
	// 以前は CollisionManager の自動ダメージ（毎フレーム・無敵無視）だけで処理されていて即死の原因だった。
	const Collider& pc = Gameplay::Of(player_).GetCollider();
	CollisionGeometry::WorldData pw;
	if (!pc.enabled || !CollisionManager::GetWorldData(player_, pc, pw)) {
		return;
	}
	for (auto& p : GetDynamicPrimitives()) {
		if (!p || Gameplay::Of(p.get()).GetTag() != EntityTag::kEnemyAttack) {
			continue;
		}
		if (IsBullet(p.get())) {
			continue;
		}
		const Collider& vc = Gameplay::Of(p.get()).GetCollider();
		if (!vc.enabled) {
			continue;
		}
		if (PassesThroughJustDodge(justInv, Gameplay::Of(p.get()).GetDamageDealer())) {
			continue;
		}
		CollisionGeometry::WorldData vw;
		if (!CollisionGeometry::TryGetWorldData(p.get(), vc, vw)) {
			continue;
		}
		if (!CollisionGeometry::TestPair(pc, pw, vc, vw)) {
			continue;
		}

		hit.damage = Gameplay::Of(p.get()).GetDamageDealer().damage;
		if (hit.damage <= 0) {
			hit.damage = defaultContactDamage_;
		}
		// 判定ボリュームは攻撃後すぐ破棄されるので、演出対象・押し出し元はボス本体にする
		IImGuiEditable* boss = (phase_ == Phase::kBoss && bossStage_) ? bossStage_->GetBossEntity() : nullptr;
		hit.attacker = boss;
		const Vector3* src = boss ? boss->GetEditableTranslate() : p->GetEditableTranslate();
		if (src) {
			hit.sourcePos = *src;
		}
		hit.volume = p.get();
		TakeAttackProps(hit, Gameplay::Of(p.get()).GetDamageDealer());
		hit.heavy = true;
		hit.found = true;
		break;
	}
}

void StagePlayScene::ConsumeIncomingHit(const IncomingHit& hit) {
	ConsumeEnemyAttack(hit.bullet, hit.volume);
	if (hit.beam != EnemyBeamPart::kInvalidBeam && enemyBeam_) {
		enemyBeam_->ConsumeHit(hit.beam);
	}
	if (hit.ball != EnemyBallPart::kInvalidBall && enemyBall_) {
		enemyBall_->ConsumeHit(hit.ball);
	}
}

bool StagePlayScene::TryGuardIncomingHit(const IncomingHit& hit) {
	// 近接の技の前方ガード（24 番 §8。Y1 の盾を構えた突進）：正面から守る角度の内側で受けた攻撃は通さない（攻撃は消す）
	// ガード不能の攻撃（DamageDealer::guardable=false）は通す。
	// 盾の構え（LB / LShift）も同じ決まりで守る。両方の時は広い方の角度
	float guardAngleDeg = 0.0f;
	const bool meleeGuard = meleeCombo_.IsGuarding(guardAngleDeg);
	if (shieldGuarding_) {
		guardAngleDeg = meleeGuard ? (std::max)(guardAngleDeg, shieldGuardAngleDeg_) : shieldGuardAngleDeg_;
	}
	if (!hit.guardable || !(meleeGuard || shieldGuarding_)) {
		return false;
	}
	const Vector3 playerPos = player_->GetTranslate();
	Vector3 front{};
	if (phase_ == Phase::kBoss) {
		front = { std::sin(bossFacingYaw_), 0.0f, std::cos(bossFacingYaw_) };
	} else {
		Vector3 aimRight, aimUp;
		ComputeAimBasis(aimRight, aimUp, front);
	}
	Vector3 toSource = Subtract(hit.sourcePos, playerPos);
	// ボス戦は水平だけで見る（地上の攻撃は高さがまちまち）
	if (phase_ == Phase::kBoss) {
		toSource.y = 0.0f;
	}
	const float srcLen = Length(toSource);
	const float frontLen = Length(front);
	// 攻撃元が自機と重なっている（向きが出ない）時は正面から来たものとして守る
	const bool inFront = (srcLen <= kTinyEpsilon || frontLen <= kTinyEpsilon)
		|| ((Dot(toSource, front)) / (srcLen * frontLen)
			>= std::cos(DegToRad(guardAngleDeg)));
	if (!inFront) {
		return false;
	}
	ConsumeIncomingHit(hit);
	// ジャストガード：盾を構えてすぐに防いだら、ボスのスタンが溜まる（30 番 §3.1.5）
	if (phase_ == Phase::kBoss && bossStage_ && shieldGuarding_ && shieldGuardTime_ <= bossStage_->GetStunGauge().GetJustGuardWindow()) {
		bossStage_->AddBossStun(BossStunAction::kJustGuard);
	}
	// ボス戦の地上は攻撃元から離れる向きへ少し下がる（レールの間は位置をレールが決めるので下がらない）
	float pushDistance = 0.0f;
	float pushTime = 0.0f;
	if (phase_ == Phase::kBoss && bossStage_ && meleeCombo_.GetGuardPushback(pushDistance, pushTime)) {
		bossStage_->ApplyGuardPushback(hit.sourcePos, pushDistance, pushTime);
	}
	if (IsShieldBeamVisible()) {
		beamShield_->Flash(1.0f);
	}
	return true;
}

void StagePlayScene::ResolveIncomingHit(const IncomingHit& hit, PlayerInvincibility inv) {
	const float justWindow = dodgeJustWindow_ + (flightUnit_ ? flightUnit_->GetJustDodgeWindowBonus() : 0.0f)
		+ meleeCombo_.GetBuffJustWindowAdd();
	if (hit.dodgeable && hit.justDodgeable && dodgeActive_ && dodgeTimer_ <= justWindow) {
		// ジャスト回避成立（スロー＋演出＋回復ストック＋スコア）。演出が終わった後に同じ攻撃が当たらないよう攻撃は消す
		TriggerJustDodge(hit.attacker);
		dodgeActive_ = false; // 回避無敵を消費し、以降はジャスト無敵へ移行
		ConsumeIncomingHit(hit);
		return;
	}
	if (hit.dodgeable && (inv.dodge || inv.damage || inv.special)) {
		// 無敵中：ダメージ無効（弾はそのまま通過＝既存の被弾無敵と同様）。回避できない攻撃には無敵が効かない
		return;
	}
	// 通常被弾（敵の攻撃のダメージに純度の倍率。19 番 §5）。防御系の常時の軽減もここで掛ける
	int damage = DifficultyProfile::ScaleInt(hit.damage, GetGameSession()->GetDifficultyProfile()->GetDamageScale());
	if (flightUnit_) {
		damage = flightUnit_->ModifyIncomingDamage(damage);
	}
	if (const ShieldDef* shield = GetGameSession()->GetLoadoutState()->GetShield()) {
		damage = shield->ReduceDamage(damage);
	}
	// ビームシールドは受けた瞬間だけ強く光る
	if (IsShieldBeamVisible()) {
		beamShield_->Flash(1.0f);
	}
	OnPlayerTakeDamage(damage, !hit.dodgeable);
	// ボス戦：攻撃元から離れる向きへノックバック（弾=小 / 近接=大）。大技のスーパーアーマー中は吹き飛ばない
	if (phase_ == Phase::kBoss && bossStage_ && !meleeCombo_.HasSuperArmor()) {
		bossStage_->ApplyKnockback(hit.sourcePos, hit.heavy);
	}
	// 被弾エフェクト：攻撃側（敵弾）の "hit" ＋ プレイヤーの "hurt" を再生
	IImGuiEditable* atkPrefab = hit.bullet
		? static_cast<IImGuiEditable*>(hit.bullet)
		: hit.attacker;
	PlayHitEffects(atkPrefab, player_, player_->GetTranslate());
	// 1 つの攻撃が当たるのは 1 回だけ（回避できない攻撃は被弾無敵で止まらないので、ここで消さないと毎フレーム当たる）
	ConsumeIncomingHit(hit);
}

void StagePlayScene::ConsumeEnemyAttack(PrimitiveInstance* bullet, PrimitiveInstance* volume) {
	if (bullet) {
		KillBullet(bullet);
	}
	// 判定ボリュームの破棄はボスの行動が持っているので、ここでは判定だけ止める
	if (volume) {
		Gameplay::Of(volume).GetCollider().enabled = false;
	}
}

namespace {
	// 自機が敵の攻撃を受けた時に体の中心へ出すエフェクト（白＋橙の火花。青白い GuardSpark はガードできた時の物なので使わない）
	constexpr const char* kPlayerDamageEffect = "Hit_Small";
}

void StagePlayScene::OnPlayerTakeDamage(int damageAmount, bool ignoreInvincibility) {
	if (!player_) {
		return;
	}
	// 当たった所が分かるように、体の中心に火花を出す
	{
		const Vector3 bodyPos = Gameplay::Of(player_).HasColliderPose()
			? Gameplay::Of(player_).GetColliderPoseCenter() : GameScene::GetShotAimPoint(player_);
		EffectManager::GetInstance()->Play(kPlayerDamageEffect, bodyPos);
	}

	HP& hp = Gameplay::Of(player_).GetHP();
	// 無敵の間は RefreshPlayerHpInvincibility が HP.enabled を切っているので、回避できない攻撃はここで受けられるようにする。
	// 被弾無敵が始まるので、次のフレームの RefreshPlayerHpInvincibility でまた切れる
	if (ignoreInvincibility) {
		hp.enabled = true;
	}
	hp.TakeDamage(damageAmount);
	SoundManager::GetInstance()->Play2DSound("se_player_damage");
	// 大技のスーパーアーマー中はひるまない（被弾のアニメで技のクリップを止めない。ダメージはそのまま）
	if (!meleeCombo_.HasSuperArmor()) {
		playerAnim_.Trigger(CurrentPlayerAnimMode() == PlayerAnimMode::kGround ? PlayerAnimState::kGroundHit : PlayerAnimState::kRailHit);
	}

	playerInvincibilityTimer_ = playerInvincibilityDuration_;
	shootLockoutTimer_ = shootLockoutDuration_;

	if (camera_) {
		camera_->Shake(damageCameraShakeIntensity_, damageCameraShakeDuration_);
	}
}

// ----- ボスの必殺技 GravityOrb（IBossGravityOrbHost）-----

BossGravityOrb* StagePlayScene::GetBossGravityOrb() {
	return (phase_ == Phase::kBoss) ? gravityOrb_.get() : nullptr;
}

IImGuiEditable* StagePlayScene::GetGravityOrbPlayer() const {
	return player_;
}

float StagePlayScene::GetGravityOrbGroundY() const {
	return bossStage_ ? bossStage_->GetGroundY() : 0.0f;
}

void StagePlayScene::OnGravityOrbPlayerHit(float damageRatio) {
	// 死亡演出の間は追い打ちしない。ボスの必殺技なので、回避・被弾・自機の必殺技の無敵では避けられない（盾の岩に隠れる技）。
	// 無敵の間は HP.enabled が切られているので、enabled は見ずに無敵を無視して受ける
	if (!player_ || IsPlayerDying()) {
		return;
	}
	const HP& hp = Gameplay::Of(player_).GetHP();
	if (hp.maxHP <= 0) {
		return;
	}
	const int damage = (std::max)(1, static_cast<int>(std::ceil(static_cast<float>(hp.maxHP) * damageRatio)));
	OnPlayerTakeDamage(damage, true);
}

void StagePlayScene::ShakeGravityOrbCamera(float intensity, float duration) {
	if (camera_) {
		camera_->Shake(intensity, duration);
	}
}

void StagePlayScene::SetGravityOrbSkyDark(bool dark) {
	if (dark == gravityOrbSkyDark_) {
		return;
	}
	gravityOrbSkyDark_ = dark;
	if (!skybox_) {
		return;
	}
	if (dark) {
		skybox_->FadeColor(specialSkyboxDarkColor_, specialSkyboxFadeIn_);
	} else {
		const Vector4& restore = (stageEnv_ && stageEnv_->HasSections()) ? stageEnv_->GetCurrentTint() : skyboxTint_;
		skybox_->FadeColor(restore, specialSkyboxFadeOut_);
	}
}

void StagePlayScene::UpdateHPBarUI() {
	if (!player_ || !hpBarForeground_ || !hpBarBackground_) {
		return;
	}

	const HP& hp = Gameplay::Of(player_).GetHP();
	if (hp.maxHP <= 0) {
		return;
	}

	// 現在 HP の比率（緑ゲージはこれに即時追従、赤ゲージは追従目標）
	float currentRatio = static_cast<float>(hp.currentHP) / static_cast<float>(hp.maxHP);
	if (currentRatio < 0.0f) {
		currentRatio = 0.0f;
	}
	if (currentRatio > 1.0f) {
		currentRatio = 1.0f;
	}
	hpBarCurrentRatio_ = currentRatio;
	hpBarTargetRatio_ = currentRatio;
	hpBarForeground_->SetSize({ hpBarMaxWidth_ * currentRatio, hpBarHeight_ });

	// 赤ゲージは緑ゲージへ線形に追従（双方向、必ず追いつく）
	float dt = GetScaledDeltaTime();
	float currentRedRatio = hpBarBackground_->GetSize().x / hpBarMaxWidth_;
	float diff = hpBarTargetRatio_ - currentRedRatio;
	float step = hpBarLerpSpeed_ * dt;
	float absDiff = (diff < 0.0f) ? -diff : diff;
	if (absDiff <= step) {
		currentRedRatio = hpBarTargetRatio_;
	} else if (diff < 0.0f) {
		currentRedRatio -= step;
	} else {
		currentRedRatio += step;
	}
	if (currentRedRatio < 0.0f) {
		currentRedRatio = 0.0f;
	}
	if (currentRedRatio > 1.0f) {
		currentRedRatio = 1.0f;
	}
	hpBarBackground_->SetSize({ hpBarMaxWidth_ * currentRedRatio, hpBarHeight_ });
}

void StagePlayScene::InitializeSpecialGaugeUI() {
	gaugeBarBackground_ = nullptr;
	gaugeBarForeground_ = nullptr;
	if (!GetSpriteManager()) {
		return;
	}

	const Vector2 pos{ gaugeBarPosX_, gaugeBarPosY_ };

	// 背景（暗色フル幅）
	auto bg = std::make_unique<SpriteInstance>();
	bg->Initialize(GetSpriteManager(), DefaultTextures::kWhite, "SpecialGaugeBackground");
	bg->SetPosition(pos);
	bg->SetSize({ gaugeBarMaxWidth_, gaugeBarHeight_ });
	bg->SetColor(gaugeBarBgColor_);
	gaugeBarBackground_ = AdoptDynamicSprite(std::move(bg));

	// 前景（現在値）
	auto fg = std::make_unique<SpriteInstance>();
	fg->Initialize(GetSpriteManager(), DefaultTextures::kWhite, "SpecialGaugeForeground");
	fg->SetPosition(pos);
	fg->SetSize({ 0.0f, gaugeBarHeight_ });
	fg->SetColor(gaugeBarFgColor_);
	gaugeBarForeground_ = AdoptDynamicSprite(std::move(fg));
}

void StagePlayScene::OnPlayerMeleeHit(IImGuiEditable* target, const std::string& prefabName, bool clean, int hitIndex) {
	if (!player_ || !target) {
		return;
	}
	bool countered = false; // ボスの攻撃を相殺したか
	// 相殺できる技の当たりを知らせる（30 番の相殺が GetCounterHits で読む）と、強い技のとどめなら倒した雑魚を飛ばす（31 番 §3）
	{
		IImGuiEditable* root = Gameplay::DamageRootOf(target);
		const Vector3* tp = target->GetEditableTranslate();
		meleeCombo_.NotifyHit(root, tp ? *tp : Vector3{ 0.0f, 0.0f, 0.0f });
		// 相殺（30 番 §3.1.6）：ボスの攻撃の判定が消え、自機は技の終わりまでひるまない
		if (phase_ == Phase::kBoss && bossStage_ && root == bossStage_->GetBossEntity() && meleeCombo_.IsCounterActive()) {
			countered = bossStage_->TryCounter(tp ? *tp : player_->GetTranslate(), meleeCombo_.IsChargeMove());
			if (countered) {
				meleeCombo_.GrantSuperArmor();
			}
		}
		const float blowAway = meleeCombo_.GetCurrentBlowAway();
		if (launchedEnemy_) {
			launchedEnemy_->NotifyMeleeHit(root, blowAway);
		}
		if (launchedEnemy_ && blowAway > 0.0f) {
			const int damage = static_cast<int>(std::lround(static_cast<float>(ScaledPlayerAttack()) * meleeCombo_.GetCurrentDamageScale()));
			launchedEnemy_->RequestLaunch(root, blowAway, damage);
		}
	}
	if (specialActive_) {
		return;
	}
	(void)prefabName;
	// 手応え：ヒットストップ（自機は当てた姿勢で止まり、敵はほぼ止まる）とカメラの揺れ。
	// 長さは技の段階。多段の 2 回目以降は「中」（長いままだと止まっている間に次が当たり続ける）、
	// ジャスト回避の反撃は「長」以上
	float hitStop = (hitIndex > 1)
		? meleeCombo_.GetHitStopSeconds(MeleeHitStopTier::kMedium)
		: meleeCombo_.GetCurrentHitStop();
	if (justDodgeCounterActive_ && hitIndex <= 1) {
		hitStop = (std::max)(hitStop, meleeCombo_.GetHitStopSeconds(MeleeHitStopTier::kLong));
	}
	if (countered) {
		hitStop = (std::max)(hitStop, bossStage_->GetCounter().GetHitStopSeconds());
	}
	if (hitStop > 0.0f) {
		RequestHitStop(TimeGroup::kPlayer, hitStop, meleeHitStopPlayerScale_);
		RequestHitStop(TimeGroup::kWorld, hitStop, meleeHitStopWorldScale_);
		if (camera_) {
			camera_->Shake(hitStop * meleeHitShakePerSecond_, hitStop + meleeHitShakeTail_);
		}
	}
	float gain = meleeCombo_.GetCurrentGaugeGain();
	if (!clean) {
		gain *= meleeLateGaugeRate_;
	}
	specialGauge_ = (std::min)(specialGaugeMax_, specialGauge_ + gain);
}

void StagePlayScene::AddSpecialGauge(float amount) {
	specialGauge_ = (std::min)(specialGaugeMax_, specialGauge_ + amount);
}

void StagePlayScene::UpdateSpecialGaugeUI() {
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateSpecialGaugeUI");
	if (!gaugeBarBackground_ || !gaugeBarForeground_) {
		return;
	}

	// 位置（ImGuiでチューニングされた値を毎フレ反映）
	gaugeBarBackground_->SetPosition({ gaugeBarPosX_, gaugeBarPosY_ });
	gaugeBarForeground_->SetPosition({ gaugeBarPosX_, gaugeBarPosY_ });
	gaugeBarBackground_->SetSize({ gaugeBarMaxWidth_, gaugeBarHeight_ });
	gaugeBarBackground_->SetColor(gaugeBarBgColor_);

	// 比率
	float ratio = (specialGaugeMax_ > kGaugeMaxEpsilon) ? specialGauge_ / specialGaugeMax_ : 0.0f;
	if (ratio < 0.0f) {
		ratio = 0.0f;
	}
	if (ratio > 1.0f) {
		ratio = 1.0f;
	}
	gaugeBarForeground_->SetSize({ gaugeBarMaxWidth_ * ratio, gaugeBarHeight_ });

	// MAX のとき色を切替（発動可能サイン）。発動中は前景非表示（消費済み演出）
	if (specialActive_) {
		gaugeBarForeground_->SetSize({ 0.0f, gaugeBarHeight_ });
	} else if (specialGauge_ >= specialGaugeMax_) {
		gaugeBarForeground_->SetColor(gaugeBarFullColor_);
	} else {
		gaugeBarForeground_->SetColor(gaugeBarFgColor_);
	}
}

void StagePlayScene::UpdateSpecialMove(InputActionMap* actions, float dt) {
	ARC_PROFILE_SCOPE("StagePlayScene::UpdateSpecialMove");
	if (!actions) {
		return;
	}

	if (specialActive_) {
		// 発動中：総タイマーを進め、装備中の必殺技の段取りを進める（終わったら EndSpecialMove でクールタイムへ）
		specialTimer_ += dt;

		// Shatterline は World がスロー/停止するため実時間で進める
		if (equippedSpecial_ == SpecialKind::kShatterline) {
			const bool firePressed = actions->IsTriggered(static_cast<int>(Action::kFire));
			if (shatterline_.Update(firePressed, GetDxCore()->GetDeltaTime())) {
				EndSpecialMove();
			}
			return;
		}

		// Storm Lock：Barrier / Fire / End は World の dt、Lockon は実時間で進む
		if (stormLock_.Update(dt, GetDxCore()->GetDeltaTime())) {
			EndSpecialMove();
		}
		return;
	}

	// 非発動時：クールタイムを消化（両必殺技共通）
	if (specialCooldownTimer_ > 0.0f) {
		specialCooldownTimer_ = (std::max)(0.0f, specialCooldownTimer_ - dt);
	}

	// 全能モード（タイトルで F9）と Debug：ゲージは常に満タン・クールタイム無し
	const bool showcase = AttractMode::GetInstance()->IsShowcase();
	if (IsSpecialUnlimited()) {
		specialGauge_ = specialGaugeMax_;
		specialCooldownTimer_ = 0.0f;
	}

	// 発動待ち：行動可能チェック（ゲージ・クールタイムは TryTriggerSpecial 側で種別ごとに判定）
	if (IsActionLocked()) {
		return;
	}
	if (justDodgeActive_) {
		return;
	}

	// 種別ごとの専用キーで両方を別々に出せるよう分離する（本来は装備制で共通ボタン）。Debug と全能モードだけ。
	// Shatterline = G キー / 十字キー上。Storm Lock = 既存 Ultimate(F/L3)。
	// （2026-11-30 Ultimate を L3 へ移したので、Shatterline のパッド側を L3 から十字キー上へ）
#ifdef _DEBUG
	const bool separateKeys = true;
#else
	const bool separateKeys = showcase;
#endif
	if (separateKeys) {
		auto* kb  = GetInput()->GetKeyboard();
		auto* pad = GetInput()->GetController();
		const bool shatterlineKey =
			(kb && kb->TriggerKey(DIK_G)) ||
			(pad && pad->IsConnected() && pad->IsButtonTriggered(XINPUT_GAMEPAD_DPAD_UP));
		if (shatterlineKey) {
			TryTriggerSpecial(SpecialKind::kShatterline);
			return;
		}
	}

	// 通常：Ultimate(F/L3) で装備中の必殺技を発動。全能モードは G で Shatterline を撃つと装備が替わるので、F は Storm Lock に固定する
	if (actions->IsTriggered(static_cast<int>(Action::kUltimate))) {
		TryTriggerSpecial(showcase ? SpecialKind::kStormLock : equippedSpecial_);
	}
}

void StagePlayScene::SetEquippedSpecial(SpecialKind k) {
	equippedSpecial_ = k;
	specialGaugeMax_ = SpecialGaugeMaxFor(k);
	// 新上限を超えていたらクランプ（上限の低い種別へ切替えたとき）
	specialGauge_ = (std::min)(specialGauge_, specialGaugeMax_);
}

bool StagePlayScene::IsSpecialUnlimited() const {
#ifdef _DEBUG
	return true;
#else
	return AttractMode::GetInstance()->IsShowcase();
#endif
}

void StagePlayScene::TryTriggerSpecial(SpecialKind k) {
	// 全能モードと Debug はゲージ・クールタイムを見ない（装備中と違う種別は上限が違うので、満タンでも足りないことがある）
	if (!IsSpecialUnlimited()) {
		if (specialCooldownTimer_ > 0.0f) { // クールタイム中は発動不可
			return;
		}
		if (specialGauge_ < SpecialGaugeMaxFor(k)) { // 種別ごとの上限に満たない
			return;
		}
	}
	TriggerSpecialMove(k);
}

void StagePlayScene::TriggerSpecialMove() {
	// 装備中種別を発動（ImGui ボタン等からの無条件発動用）
	TriggerSpecialMove(equippedSpecial_);
}

void StagePlayScene::TriggerSpecialMove(SpecialKind k) {
	// 発動した種別を装備中に同期（デバッグキーで別種別を撃った場合に合わせる）
	SetEquippedSpecial(k);
	// ボス戦：ここからカメラの向きへ回り始める（UpdateBossPlayerFacing）
	specialBossFacingStartYaw_ = bossFacingYaw_;

	specialActive_      = true;
	SoundManager::GetInstance()->Play2DSound("se_player_special");
	specialTimer_       = 0.0f;
	specialGauge_       = 0.0f;
	specialInvincible_  = true;  // 既定で無敵ON（Shatterline の後隙でのみ OFF）
	// HP.enabled の同期は RefreshPlayerHpInvincibility に一元化

	// 被弾シェイク中に発動すると World 停止で UpdateShake が進まず揺れが固まるため、即クリア
	if (camera_) {
		camera_->StopShake();
	}

	// 両方の必殺技で共通：自機を画面中央へ寄せる。入力は specialActive_ で全フェーズロックされる
	// （今の入力オフセット・速度は EndSpecialMove で戻す用に取っておく）
	specialPlayerInputOffsetSaved_ = playerInputOffset_;
	specialPlayerVelocitySaved_    = playerVelocity_;
	playerInputOffset_ = { 0.0f, 0.0f };
	playerVelocity_    = { 0.0f, 0.0f };

	if (k == SpecialKind::kStormLock) {
		// Barrier へ
		stormLock_.Begin();
	} else {
		// Shatterline：Charge へ（専用の段取り）
		shatterline_.Begin();
	}
}

void StagePlayScene::DrawAfterPostEffect([[maybe_unused]] ID3D12GraphicsCommandList* commandList) {
	// PostEffect（崩壊リビールの色反転）適用後の最終 RT に重ねて描く。
	// シーン描画パス内（PostEffect 前）で描くと殻側に飛んだ破片が再反転で元色に戻る＝二重反転になるため。
	shatterline_.DrawShards();
}

// UI パス（PostEffect と破片の後）。白黒・ブラー・歪みなどのポストエフェクトが UI にかからない。
// 深度なしで描くので、描いた順に重なる（後に描いた物が手前）
void StagePlayScene::DrawUI() {
	// カタパルト発進の間は StageStartPart が自分の UI をシーンの絵に描く（ここでは何も描かない）
	if (phase_ == Phase::kStageStart && stageStart_ && stageStart_->IsActive()) {
		return;
	}
	// スプライト
	// HUD を描かない間：撃破の段取り（映画のような画面。最初のフレームはこのまま撮ってリザルトの背景にする）・
	// 自機の死亡演出・雲の上でレールのカメラへつながるまで（始まる前）
	const bool hideHud = clearSeq_.IsHudHidden() || bossIntro_.IsHudHidden() || bossFinisher_.IsActive() || IsPlayerDying() || IsCloudTopIntroActive();
	GetSpriteManager()->DrawSetting();
	if (!hideHud) {
		DrawDynamicSprites();
		// 飛行ユニットのクールタイムのバー（必殺技ゲージの下）
		if (flightUnit_ && flightUnit_->IsInitialized() && !IsCloudTopIntroActive()) {
			flightUnit_->DrawUI();
		}
		if (reticle_ && !IsCloudTopIntroActive() && phase_ != Phase::kLanding) {
			reticle_->Draw();
		}
		if (bossLockOnMarker_ && phase_ == Phase::kBoss) {
			bossLockOnMarker_->Draw();
		}
		if (bossCounterRing_ && phase_ == Phase::kBoss) {
			bossCounterRing_->Draw();
		}
		// ジャスト回避のひし形・輪・電気の線（文字と閃光は下のスコア表示と同じ Flush でまとめて描く）
		jdMenu_.DrawSprites();

		DrawBossHpBarUI();
		if (bossStunBar_ && bossHpBarVisible_ && phase_ == Phase::kBoss) {
			bossStunBar_->Draw();
		}
		// ダウン中のボスに届く時の、近接攻撃（強）のボタンのアイコン（ボタン名は下のスコア表示と同じ Flush でまとめて描く）
		if (const InputActionMap* actions = GetInput()->GetActionMap(); actions && CanBeginBossFinisher()) {
			bossFinisher_.DrawPrompt(actions->GetActionPrompt(static_cast<int>(Action::kMeleeStrong)),
				static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
		}
	}

	// 撃破の段取りの白いフラッシュと STAGE CLEAR（文字は下のスコア表示と同じ Flush でまとめて描く）
	if (clearSeq_.IsActive()) {
		clearSeq_.DrawOverlay(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
	}
	// ボスの登場ムービーの黒帯・白いフラッシュ・ボスの名前・スキップの案内（文字は下のスコア表示と同じ Flush でまとめて描く）
	if (bossIntro_.IsActive()) {
		bossIntro_.DrawOverlay(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
	}
	// ボスの必殺技 GravityOrb の閃光（放つ瞬間・着地・爆発で画面を白く覆う）
	if (gravityOrb_ && phase_ == Phase::kBoss) {
		gravityOrb_->DrawOverlay(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
	}

	// ポーズメニュー（文字は下のスコア表示と同じ Flush でまとめて描く）
	if (paused_) {
		DrawPauseMenu();
	}

	// スコア表示（右上、控えめサイズ）。拾った物の表示（右下）も同じ Flush で描く
	{
		TextRenderer* tr = TextRenderer::GetInstance();
		if (tr->IsInitialized()) {
			// 操作ガイドの下地（右下まで広い）に重ならないよう、ガイドを開いている間は出さない
			if (!hideHud && !paused_) {
				jdMenu_.DrawTexts();
			}
			if (!controlGuide_.IsOpen() && !hideHud) {
				lootLog_.Draw(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
			}
			// 上段「SCORE」ラベル + 下段に数値。ラベルと数値は独立に位置・サイズ・色を設定可。
			// 位置は画面右上 (screenW, 0) から (offsetX, offsetY) のオフセット（右端基準）。
			int rawScore = GetGameSession()->GetScoreManager()->GetScore();
			if (rawScore < 0) {
				rawScore = 0;
			}
			if (rawScore > kMaxDisplayScore) { // 5 桁で頭打ち
				rawScore = kMaxDisplayScore;
			}
			char numBuf[16];
			std::snprintf(numBuf, sizeof(numBuf), "%d", rawScore);

			const char* labelStr = "SCORE";
			const float screenW = static_cast<float>(GetDxCore()->GetUIWidth());

			const float labelW = tr->MeasureWidth(labelStr, scoreLabelScale_);
			const float numW   = tr->MeasureWidth(numBuf, scoreNumberScale_);

			if (!hideHud) {
				tr->DrawText(labelStr,
					{ screenW - scoreLabelOffsetX_ - labelW, scoreLabelOffsetY_ },
					scoreLabelScale_, scoreLabelColor_,
					scoreLabelOutlineThickness_, scoreLabelOutlineColor_);
				tr->DrawText(numBuf,
					{ screenW - scoreNumberOffsetX_ - numW, scoreNumberOffsetY_ },
					scoreNumberScale_, scoreNumberColor_,
					scoreNumberOutlineThickness_, scoreNumberOutlineColor_);
			}
			tr->Flush();
		}
	}

	// スタート演出をスキップした白フェードの開き（レールの最初の数フレーム）
	if (TextRenderer* tr = TextRenderer::GetInstance(); tr->IsInitialized() && stageStart_) {
		stageStart_->DrawScreenOverlay(static_cast<float>(GetDxCore()->GetUIWidth()), static_cast<float>(GetDxCore()->GetUIHeight()));
		tr->Flush();
	}
}

bool StagePlayScene::IsSpecialTargetAlive(IImGuiEditable* e) const {
	if (!e) {
		return false;
	}
	for (auto& up : GetDynamicPrimitives()) if (up.get() == e) return true;
	for (auto& up : GetDynamicObjects()) if (up.get() == e) return true;
	for (auto& up : GetDynamicAnimated())   if (up.get() == e) return true;
	return false;
}

// ----- ISpecialMoveHost 実装 -----

Vector2 StagePlayScene::GetReticleScreenPos() const {
	if (reticle_) {
		return reticle_->GetPosition();
	}
	return { static_cast<float>(WindowsApplication::kUIWidth) * 0.5f, static_cast<float>(WindowsApplication::kUIHeight) * 0.5f };
}

void StagePlayScene::CollectEnemyBullets(std::vector<IImGuiEditable*>& out) {
	ForEachEnemyBullet([&](PrimitiveInstance* bullet) { out.push_back(bullet); });
}

void StagePlayScene::CollectEnemies(std::vector<IImGuiEditable*>& out) {
	auto consider = [&](IImGuiEditable* e) {
		if (!e) {
			return;
		}
		const EntityTag tag = Gameplay::Of(e).GetTag();
		if (tag == EntityTag::kEnemy || tag == EntityTag::kBoss) {
			out.push_back(e);
		}
	};
	for (auto& up : GetDynamicPrimitives()) consider(up.get());
	for (auto& up : GetDynamicObjects()) consider(up.get());
	for (auto& up : GetDynamicAnimated())   consider(up.get());
}

void StagePlayScene::DestroyEnemyBullet(IImGuiEditable* bullet) {
	// 収集した後に消えた弾かもしれないが、KillBullet はポインタの比較だけなので安全
	KillBullet(bullet);
}

void StagePlayScene::DestroyEnemyWithScore(IImGuiEditable* e) {
	GetGameSession()->GetScoreManager()->AddScore(Gameplay::Of(e).GetScoreValue());
	GetGameSession()->GetScoreManager()->AddKill();
	DestroyDynamicEntity(e);
}

bool StagePlayScene::PredictBossShatterlineBreak(IImGuiEditable* e, int damage, const std::vector<IImGuiEditable*>& hits) const {
	if (!bossStage_) {
		return false;
	}
	return bossStage_->PredictShatterlineBreak(e, damage, hits);
}

void StagePlayScene::CollectScreenTargets(std::vector<std::pair<IImGuiEditable*, bool>>& out) {
	if (!camera_) {
		return;
	}
	const Matrix4x4& vp = camera_->GetViewProjectionMatrix();
	auto isVisibleInClip = [&](const Vector3& w) {
		Vector4 clip = {
			w.x * vp.m[0][0] + w.y * vp.m[1][0] + w.z * vp.m[2][0] + vp.m[3][0],
			w.x * vp.m[0][1] + w.y * vp.m[1][1] + w.z * vp.m[2][1] + vp.m[3][1],
			w.x * vp.m[0][2] + w.y * vp.m[1][2] + w.z * vp.m[2][2] + vp.m[3][2],
			w.x * vp.m[0][3] + w.y * vp.m[1][3] + w.z * vp.m[2][3] + vp.m[3][3],
		};
		if (clip.w <= 0.0f) {
			return false;
		}
		const float ndx = clip.x / clip.w;
		const float ndy = clip.y / clip.w;
		return std::abs(ndx) <= 1.0f && std::abs(ndy) <= 1.0f;
	};

	// 敵弾（EnemyAttack）
	ForEachEnemyBullet([&](PrimitiveInstance* bullet) {
		const Vector3* p = bullet->GetEditableTranslate();
		if (p && isVisibleInClip(*p)) {
			out.emplace_back(static_cast<IImGuiEditable*>(bullet), true);
		}
	});
	// 敵本体（Enemy / Boss）
	std::unordered_set<IImGuiEditable*> seen;
	auto pushEnemy = [&](IImGuiEditable* e) {
		if (!e || !seen.insert(e).second) {
			return;
		}
		const EntityTag tag = Gameplay::Of(e).GetTag();
		if (tag != EntityTag::kEnemy && tag != EntityTag::kBoss) {
			return;
		}
		const Vector3* p = e->GetEditableTranslate();
		if (!p || !isVisibleInClip(*p)) {
			return;
		}
		out.emplace_back(e, false);
	};
	for (auto& up : GetDynamicPrimitives()) pushEnemy(up.get());
	for (auto& up : GetDynamicObjects()) pushEnemy(up.get());
	for (auto& up : GetDynamicAnimated())   pushEnemy(up.get());
}

//====================
// 飛行ユニット（20_Loadout.md §3）
//====================

void StagePlayScene::UpdateFlightUnit(InputActionMap* actions) {
	if (!flightUnit_ || !flightUnit_->IsInitialized() || !player_) {
		return;
	}
	const bool inPlay = (phase_ == Phase::kRail || phase_ == Phase::kBoss);
	// ジャスト回避・必殺技・死亡演出が時間を握っている間は技を出せない（機動系のスローはそこで終わる）
	const bool timeTaken = justDodgeActive_ || specialActive_ || IsPlayerDying();
	const bool canAct = inPlay && !timeTaken && !IsActionLocked();
	const bool triggered = actions && actions->IsTriggered(static_cast<int>(Action::kFlightSkill));
	// World が止まっている間（エディタの一時停止・ヒットストップ・必殺技の止め）は技・支援射撃・クールタイムも止める。
	// 飛行ユニットは UI の時間で進むので、止めないと止まった World に支援射撃の弾が積もる
	// 全能モードと Debug はクールタイム無し
	flightUnit_->SetAlwaysReady(IsSpecialUnlimited());
	if (GetTimeScale(TimeGroup::kWorld) > 0.0f) {
		flightUnit_->Update(GetScaledDeltaTime(TimeGroup::kUI), triggered, canAct, timeTaken);
	}

	// 防御系の HP 上限の補正。付け替えても残り HP の割合は保つ
	HP& hp = Gameplay::Of(player_).GetHP();
	if (playerBaseMaxHP_ < 0) {
		playerBaseMaxHP_ = hp.maxHP;
	}
	// 盾の加算 → 防御系の倍率の順（20 番 §2）
	const ShieldDef* shield = GetGameSession()->GetLoadoutState()->GetShield();
	const int baseMax = playerBaseMaxHP_ + (shield ? shield->maxHpAdd : 0);
	const int wantMax = (std::max)(1, static_cast<int>(std::lround(static_cast<float>(baseMax) * flightUnit_->GetMaxHpScale())));
	if (hp.maxHP != wantMax && hp.maxHP > 0) {
		const float ratio = static_cast<float>(hp.currentHP) / static_cast<float>(hp.maxHP);
		hp.maxHP = wantMax;
		hp.currentHP = (std::min)(wantMax, static_cast<int>(std::lround(ratio * static_cast<float>(wantMax))));
	}
}

void StagePlayScene::UpdatePlayerColliderPose() {
	if (!player_) {
		return;
	}
	const Vector3 t = player_->GetTranslate();
	const Vector3& off = Gameplay::Of(player_).GetCollider().offset;
	// 自機の回転（Object3D と同じ Rx·Ry·Rz）。行が右・上・前
	const Matrix4x4 m = MakeCameraRotateMatrix(player_->GetRotate());
	const Vector3 right{ m.m[0][0], m.m[0][1], m.m[0][2] };
	const Vector3 up{ m.m[1][0], m.m[1][1], m.m[1][2] };
	const Vector3 fwd{ m.m[2][0], m.m[2][1], m.m[2][2] };
	const Vector3 center{
		t.x + off.x * right.x + off.y * up.x + off.z * fwd.x,
		t.y + off.x * right.y + off.y * up.y + off.z * fwd.y,
		t.z + off.x * right.z + off.y * up.z + off.z * fwd.z };

	// STG の滑空中（チャージ 1 段目が溜まった後。8 番 §2.2.1）は、カプセルの軸（上）を前へ moveStateLeanDeg_ だけ倒す
	// （頭が前・足が後ろ。滑空のクリップ RailGlide の体の角度と同じ）。立ち姿勢（RailStand）は起こしたまま。
	// 条件は SyncPlayerAnim の railGlide と同じ
	const bool leaning = (phase_ == Phase::kRail) && chargeStage1Triggered_;
	const float a = leaning ? DegToRad(moveStateLeanDeg_) : 0.0f;
	const float c = std::cos(a), s = std::sin(a);
	const Vector3 axes[kAxisCount] = {
		right,
		{ up.x * c + fwd.x * s, up.y * c + fwd.y * s, up.z * c + fwd.z * s },
		{ fwd.x * c - up.x * s, fwd.y * c - up.y * s, fwd.z * c - up.z * s } };
	Gameplay::Of(player_).SetColliderPose(center, axes);
}

void StagePlayScene::ApplyRailAimRotation(const Vector3& toAim) {
	// 上の基準を世界の上でなくカメラの上にする。雲の中の降下（ほぼ真下を向く）でも、照準が少し動いただけで
	// ヨーが大きく回ることがない。水平飛行ではカメラの上≒世界の上なので今までと同じ向きになる
	const float len = Length(toAim);
	if (len < kBasisEpsilon || !camera_) {
		return;
	}
	const Vector3 f{ toAim.x / len, toAim.y / len, toAim.z / len };
	const Matrix4x4 camRot = MakeCameraRotateMatrix(camera_->GetRotate());
	const Vector3 refUp{ camRot.m[1][0], camRot.m[1][1], camRot.m[1][2] };
	Vector3 r = Cross(refUp, f);
	float rl = Length(r);
	if (rl < kTinyEpsilon) {
		r = { camRot.m[0][0], camRot.m[0][1], camRot.m[0][2] };
		rl = 1.0f;
	}
	r = { r.x / rl, r.y / rl, r.z / rl };
	const Vector3 u = Cross(f, r);

	// 行（右・上・前）＝ Rx·Ry·Rz から角度を取り出す（Object3D の回転順。MakeRotateMatrix とは逆順なので自前で解く）
	const float sinYaw = (std::max)(-1.0f, (std::min)(1.0f, -r.z));
	const float yaw = std::asin(sinYaw);
	float pitch = 0.0f, roll = 0.0f;
	if (std::cos(yaw) > kTinyEpsilon) {
		pitch = std::atan2(u.z, f.z);
		roll  = std::atan2(r.y, r.x);
	} else {
		// ヨー ±90°（真横を向く）はピッチとロールが重なるので、ロールを 0 に固定して解く
		pitch = (sinYaw > 0.0f) ? std::atan2(u.x, u.y) : std::atan2(-u.x, u.y);
	}
	player_->SetRotate({ pitch, yaw, roll });
}

int StagePlayScene::ScaledPlayerAttack() const {
	if (!player_ || !Gameplay::Of(player_).HasAttackPower()) {
		return 0;
	}
	const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
	const int atk = Gameplay::Of(player_).GetAttackPower() + (mw ? mw->attackBonus : 0);
	// 飛行ユニットの倍率と、Y+B の強化の倍率（射撃・近接・支援とも）
	const float scale = (flightUnit_ ? flightUnit_->GetAttackScale() : 1.0f) * meleeCombo_.GetBuffAttackScale();
	return (atk > 0) ? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(atk) * scale))) : 0;
}

void StagePlayScene::RebuildMainWeaponModel() {
	if (!player_) {
		return;
	}
	const WeaponParams& wp = Gameplay::Of(player_).GetWeaponParams();
	const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
	const bool fromWeapon = mw && !mw->modelFile.empty();
	const std::string& dir = fromWeapon ? mw->modelDir : wp.modelDir;
	const std::string& file = fromWeapon ? mw->modelFile : wp.modelFile;
	if (!weapon_) {
		weapon_ = std::make_unique<Object3DInstance>();
		weapon_->Initialize(GetObject3DManager(), GetDxCore(), dir, file, "Weapon");
	} else {
		// 作り直すと前のフレームの定数バッファを GPU が使っている間に消してしまうので、モデルだけ差し替える
		ModelManager::GetInstance()->LoadModel(dir, file);
		weapon_->SetModel(file);
	}
	weapon_->SetCamera(camera_.get());
	if (fromWeapon && mw->blade && !weaponBlade_) {
		weaponBlade_ = std::make_unique<BeamBladeRenderer>();
		weaponBlade_->Initialize(GetDxCore());
	}
	if (fromWeapon && mw->blade && !bladeTrail_) {
		bladeTrail_ = std::make_unique<BladeTrailRenderer>();
		bladeTrail_->Initialize(GetDxCore());
	}
	// 付け替えたら前の武器の刃は出さない
	if (weaponBlade_) {
		weaponBlade_->SnapExtend(0.0f);
	}
	if (bladeTrail_) {
		bladeTrail_->Clear();
	}
}

bool StagePlayScene::IsBladeTrailVisible() const {
	if (!bladeTrail_ || !bladeTrail_->IsVisible() || !player_ || !player_->GetVisible()) {
		return false;
	}
	const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
	return mw && mw->blade;
}

bool StagePlayScene::IsWeaponBladeVisible() const {
	if (!weaponBlade_ || !weaponBlade_->IsVisible() || !weapon_ || !player_ || !player_->GetVisible()) {
		return false;
	}
	if (!Gameplay::Of(player_).GetWeaponParams().enabled) {
		return false;
	}
	const MainWeaponDef* mw = GetGameSession()->GetLoadoutState()->GetMainWeapon();
	return mw && mw->blade && !mw->modelFile.empty();
}

void StagePlayScene::RebuildShieldModel() {
	if (!player_) {
		return;
	}
	const ShieldDef* sd = GetGameSession()->GetLoadoutState()->GetShield();
	if (!sd || sd->modelFile.empty()) { // モデルの無い盾は描かない（shield_ は残して使い回す）
		return;
	}
	if (!shield_) {
		shield_ = std::make_unique<Object3DInstance>();
		shield_->Initialize(GetObject3DManager(), GetDxCore(), sd->modelDir, sd->modelFile, "Shield");
	} else {
		// 武器と同じく、作り直さずモデルだけ差し替える
		ModelManager::GetInstance()->LoadModel(sd->modelDir, sd->modelFile);
		shield_->SetModel(sd->modelFile);
	}
	shield_->SetCamera(camera_.get());
	if (sd->beam && !beamShield_) {
		beamShield_ = std::make_unique<BeamShieldRenderer>();
		beamShield_->Initialize(GetDxCore());
	}
}

bool StagePlayScene::IsShieldBeamVisible() const {
	if (!beamShield_ || !shield_ || !player_ || !player_->GetVisible()) {
		return false;
	}
	const ShieldDef* sd = GetGameSession()->GetLoadoutState()->GetShield();
	return sd && sd->beam && !sd->modelFile.empty();
}

float StagePlayScene::ShieldMoveSpeedScale() const {
	const ShieldDef* sd = GetGameSession()->GetLoadoutState()->GetShield();
	const float equipScale = sd ? sd->moveSpeedScale : 1.0f;
	return equipScale * (shieldGuarding_ ? shieldGuardMoveSpeedScale_ : 1.0f);
}

void StagePlayScene::UpdateShieldGuard(InputActionMap* actions) {
	// 構えられるのは STG とボス戦の操作中だけ。回避・近接・必殺技・ジャスト回避・死亡の間は構えない（押していても解く）
	const bool playable = (phase_ == Phase::kRail || phase_ == Phase::kBoss);
	const bool busy = IsActionLocked() || dodgeActive_ || justDodgeActive_ || gameOverTriggered_;
	const bool wasGuarding = shieldGuarding_;
	shieldGuarding_ = actions && player_ && playable && !busy
		&& actions->IsPressed(static_cast<int>(Action::kShieldGuard));
	shieldGuardTime_ = (shieldGuarding_ && wasGuarding) ? shieldGuardTime_ + GetScaledDeltaTime(TimeGroup::kPlayer) : 0.0f;
}

void StagePlayScene::CollectOnScreenEnemies(std::vector<IImGuiEditable*>& out) {
	std::vector<std::pair<IImGuiEditable*, bool>> targets;
	CollectScreenTargets(targets);
	for (const auto& [e, isBullet] : targets) {
		if (!isBullet) {
			out.push_back(e);
		}
	}
}

void StagePlayScene::FireSupportBullet(const Vector3& from, const Vector3& dir, IImGuiEditable* homingTarget, float damageScale) {
	if (!player_) {
		return;
	}
	// 自機の通常弾と同じプレハブ・同じ弾の値（攻撃力だけ倍率を掛ける）
	std::string bulletPrefab = Gameplay::Of(player_).FindBulletPrefab("normal");
	if (bulletPrefab.empty()) {
		bulletPrefab = "TemporaryPlayerBullet";
	}
	// bullet の指定が無ければ PrefabDef の既定値
	const PrefabDef* bdef = PrefabManager::GetInstance()->Find(bulletPrefab);
	const PrefabDef& bulletDef = (bdef && bdef->hasBullet) ? *bdef : PrefabDef::Defaults();
	const float speed          = bulletDef.bulletSpeed;
	const float lifetime       = bulletDef.bulletLifetime;
	const float colliderGrowth = bulletDef.bulletColliderGrowth;
	const float homing         = homingTarget ? bulletDef.bulletStrongHomingStrength : 0.0f;
	const int atk = ScaledPlayerAttack();
	const int scaledAtk = atk > 0 ? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(atk) * damageScale))) : 0;
	// 狙う敵がいれば狙いの面で消さない（ファンネルは面より奥の敵も撃つ）
	SpawnPlayerBullet(from, dir, speed, lifetime, colliderGrowth, homingTarget, homing,
		homingTarget ? 0.0f : aimPlaneDistance_, bulletPrefab, scaledAtk);
}

uint32_t StagePlayScene::FireSupportBeam(const Vector3& from, const Vector3& dir, float damageScale) {
	if (!player_ || !playerBeam_) {
		return PlayerBeamPart::kInvalidBeam;
	}
	const int atk = ScaledPlayerAttack();
	const int scaledAtk = atk > 0 ? (std::max)(1, static_cast<int>(std::lround(static_cast<float>(atk) * damageScale))) : 0;
	return playerBeam_->Fire(PlayerBeamPart::Kind::kFunnelLarge, from, dir, scaledAtk);
}

void StagePlayScene::SetSupportBeamPose(uint32_t id, const Vector3& from, const Vector3& dir) {
	if (playerBeam_) {
		playerBeam_->SetPose(id, from, dir);
	}
}

bool StagePlayScene::IsSupportBeamActive(uint32_t id) const {
	return playerBeam_ && playerBeam_->IsActive(id);
}

void StagePlayScene::UpdatePlayerBeams(float dt) {
	if (!playerBeam_) {
		return;
	}
	// チャージビームは自機からレティクルへ付いていく
	if (chargeBeamId_ != PlayerBeamPart::kInvalidBeam) {
		if (!player_ || !playerBeam_->IsActive(chargeBeamId_)) {
			chargeBeamId_ = PlayerBeamPart::kInvalidBeam;
		} else {
			const Vector3 origin = PlayerShotOrigin();
			Vector3 dir = Subtract(firingTarget_, origin);
			const float len = Length(dir);
			if (len > kSquaredEpsilon) {
				dir = { dir.x / len, dir.y / len, dir.z / len };
				playerBeam_->SetPose(chargeBeamId_, origin, dir);
			}
		}
	}
	UpdateMeleeLaunches(dt);
	UpdatePendingBladeWaves(dt);
	playerBeam_->Update(dt);
}

Vector3 StagePlayScene::PlayerShotOrigin() const {
	if (hasWeaponMuzzle_) {
		return weaponMuzzle_;
	}
	return player_ ? player_->GetTranslate() : Vector3{ 0.0f, 0.0f, 0.0f };
}

void StagePlayScene::StopAllPlayerBeams() {
	if (playerBeam_) {
		playerBeam_->StopAll();
	}
	chargeBeamId_ = PlayerBeamPart::kInvalidBeam;
	meleeLaunches_.clear();
	pendingBladeWaves_.clear();
	for (auto& [bullet, wave] : bladeWaves_) {
		if (wave.effectHandle != 0) {
			EffectManager::GetInstance()->Stop(wave.effectHandle);
		}
	}
	bladeWaves_.clear();
}

//====================
// 敵の部品・ビーム・球（27_EnemyModels.md）
//====================

uint32_t StagePlayScene::StartEnemyBeam(IImGuiEditable* owner) {
	return enemyBeam_ ? enemyBeam_->Start(owner) : EnemyBeamPart::kInvalidBeam;
}

bool StagePlayScene::IsEnemyBeamActive(uint32_t id) const {
	return enemyBeam_ && enemyBeam_->IsActive(id);
}

bool StagePlayScene::ThrowEnemyBall(IImGuiEditable* owner) {
	return enemyBall_ && enemyBall_->Throw(owner);
}

bool StagePlayScene::IsEnemyBallEntity(const IImGuiEditable* e) const {
	return enemyBall_ && enemyBall_->IsBallEntity(e);
}

void StagePlayScene::CollectBeamHits(const Vector3& from, const Vector3& to, float radius, std::vector<PlayerBeamHit>& out) {
	CollectEnemiesOnSegment(from, to, radius, out);
	// CreateBall の球にはビームが効かない：重なった所に効かない火花だけ出す（球は消えない）
	if (enemyBall_) {
		enemyBall_->SparkOnSegment(from, to, radius);
		// 撃てる爆弾はビームでも壊せる
		enemyBall_->ShootAllOnSegment(from, to, radius, ScaledPlayerAttack());
	}
	// ビーム（貫通射撃）はバリアを通るが、少しだけ削る
	if (enemyBarrier_) {
		enemyBarrier_->HitByBeam(from, to, radius);
	}
}

void StagePlayScene::UpdateEnemyRigs(float dt) {
	if (enemyRig_) {
		enemyRig_->Update(dt);
	}
	if (enemyBeam_) {
		enemyBeam_->Update(dt);
	}
	if (enemyBarrier_) {
		// 近接がバリアに当たった時のダメージの元
		enemyBarrier_->SetMeleeDamage(static_cast<int>(std::lround(static_cast<float>(ScaledPlayerAttack()) * meleeCombo_.GetCurrentDamageScale())));
		enemyBarrier_->Update(dt);
	}
	if (enemyBall_) {
		// kPlayerFacing の打ち返しは、いま出している技の向きへ飛ぶ
		enemyBall_->SetPlayerFacing(meleeBasisForward_);
		// 川の区間では、下へ飛び出した爆弾を水面より下へ潜らせない
		enemyBall_->SetFloorY((phase_ == Phase::kRail && railStage_) ? railStage_->GetPlayerFloorY() : -FLT_MAX);
		// 外側へ飛び出した爆弾を画面の外へ出さない（投影行列の対角は 1 / tan(画角の半分)）
		if (camera_) {
			const Matrix4x4& projection = camera_->GetProjectionMatrix();
			enemyBall_->SetViewExtent(1.0f / projection.m[0][0], 1.0f / projection.m[1][1]);
		}
		enemyBall_->Update(dt);
	}
	if (launchedEnemy_) {
		// 飛ぶ向き＝技の向き＋移動入力（STG は画面の右・上へ。ボス戦は技の向きがもうスティックの向きなので足さない）
		Vector3 moveDir{ 0.0f, 0.0f, 0.0f };
		if (phase_ != Phase::kBoss) {
			moveDir = Add(Scale(meleeBasisRight_, playerMoveInput_.x), Scale(meleeBasisUp_, playerMoveInput_.y));
		}
		launchedEnemy_->SetAttackDirection(meleeBasisForward_, moveDir);
		launchedEnemy_->Update(dt);
	}
}

void StagePlayScene::RefreshRigPosesWhileFrozen() {
	if (enemyRig_) {
		enemyRig_->Update(0.0f);
	}
	if (phase_ == Phase::kBoss && bossStage_) {
		bossStage_->RefreshRigPose();
	}
}

void StagePlayScene::ClearEnemyRigs() {
	if (enemyBeam_) {
		enemyBeam_->Clear();
	}
	if (enemyBall_) {
		enemyBall_->Clear();
	}
	if (launchedEnemy_) {
		launchedEnemy_->Clear();
	}
	if (enemyBarrier_) {
		enemyBarrier_->Clear();
	}
	if (enemyRig_) {
		enemyRig_->Clear();
	}
}

void StagePlayScene::CollectRigEnemies(std::vector<IImGuiEditable*>& out) {
	auto consider = [&](IImGuiEditable* e) {
		if (e && Gameplay::Of(e).GetTag() == EntityTag::kEnemy) {
			out.push_back(e);
		}
	};
	for (auto& up : GetDynamicPrimitives()) consider(up.get());
	for (auto& up : GetDynamicObjects()) consider(up.get());
	for (auto& up : GetDynamicAnimated()) consider(up.get());
}

bool StagePlayScene::FindNearestSurface(const Vector3& pos, float maxDistance, Vector3& outPoint, Vector3& outNormal) {
	SurfaceSnap::Result r;
	if (!SurfaceSnap::FindNearest(GetDynamicObjects(), pos, maxDistance, r)) {
		return false;
	}
	outPoint = r.point;
	outNormal = r.normal;
	return true;
}

Vector3 StagePlayScene::GetRigPlayerAimPoint() const {
	if (!player_) {
		return { 0.0f, 0.0f, 0.0f };
	}
	// 当たり判定の中心（体の真ん中）を狙う。まだ決まっていなければ自機の位置
	const GameplayComponents& g = Gameplay::Of(player_);
	return g.HasColliderPose() ? g.GetColliderPoseCenter() : player_->GetTranslate();
}

Vector3 StagePlayScene::GetRigCameraPos() const {
	return camera_ ? camera_->GetTranslate() : GetRigPlayerAimPoint();
}

Vector3 StagePlayScene::GetRigCameraForward() const {
	return camera_ ? camera_->GetForward() : Vector3{ 0.0f, 0.0f, 1.0f };
}

bool StagePlayScene::GetRigPlayerMeleeReach(Vector3& outCenter, float& outRadius) const {
	return ComputeMeleeReachSphere(outCenter, outRadius);
}

void StagePlayScene::ForEachRigEntityOfPrefab(const std::string& prefab, const std::function<void(IImGuiEditable* e)>& fn) {
	auto consider = [&](IImGuiEditable* e) {
		if (e && Gameplay::Of(e).GetPrefabName() == prefab) {
			fn(e);
		}
	};
	for (auto& up : GetDynamicObjects()) {
		consider(up.get());
	}
	for (auto& up : GetDynamicAnimated()) {
		consider(up.get());
	}
}

void StagePlayScene::ForEachRigPlayerMelee(const std::function<void(IImGuiEditable* melee)>& fn) {
	ForEachPlayerMelee([&](PrimitiveInstance* melee) { fn(melee); });
}

int StagePlayScene::AbsorbEnemyBulletsInSphere(const Vector3& center, float radius) {
	int total = 0;
	const float r2 = radius * radius;
	std::vector<PrimitiveInstance*> absorbed;
	ForEachEnemyBullet([&](PrimitiveInstance* bullet) {
		const Vector3* bp = bullet->GetEditableTranslate();
		if (!bp) {
			return;
		}
		const float dx = bp->x - center.x, dy = bp->y - center.y, dz = bp->z - center.z;
		if (dx * dx + dy * dy + dz * dz > r2) {
			return;
		}
		int dmg = Gameplay::Of(bullet).GetDamageDealer().damage;
		if (dmg <= 0) {
			dmg = defaultContactDamage_;
		}
		total += dmg;
		absorbed.push_back(bullet);
	});
	for (PrimitiveInstance* bullet : absorbed) KillBullet(bullet);
	return total;
}

Vector3 StagePlayScene::SpecialPlayerCenter() const {
	Vector3 base = player_ ? player_->GetTranslate() : Vector3{ 0.0f, 0.0f, 0.0f };
	if (!player_) {
		return base;
	}
	float off = specialPlayerCenterOffset_;
	if (off <= 0.0f) { // プレハブの足元→カプセル中心
		off = Gameplay::Of(player_).GetCollider().offset.y;
	}
	if (off == 0.0f) {
		return base;
	}
	// カメラ平面ベースの演出（楕円射影/放射）と整合するよう up はカメラ up を使う
	const Matrix4x4 camRot = MakeCameraRotateMatrix(camera_ ? camera_->GetRotate() : Vector3{ 0.0f, 0.0f, 0.0f });
	const Vector3 camUp = { camRot.m[1][0], camRot.m[1][1], camRot.m[1][2] };
	return { base.x + camUp.x * off, base.y + camUp.y * off, base.z + camUp.z * off };
}

void StagePlayScene::GetSpecialBodyEllipse(float& horizontal, float& vertical) const {
	horizontal = specialBodyEllipseH_;
	vertical   = specialBodyEllipseV_;
	if ((horizontal <= 0.0f || vertical <= 0.0f) && player_) {
		const Collider& col = Gameplay::Of(player_).GetCollider();
		const float cr = col.capsuleRadius;
		const float ch = col.capsuleHeight;
		if (horizontal <= 0.0f) {
			horizontal = (cr > kMinEllipseRadius ? cr : kFallbackEllipseHorizontal);
		}
		if (vertical   <= 0.0f) {
			vertical   = (ch > kMinEllipseRadius ? ch * 0.5f + cr : horizontal * kFallbackEllipseAspect);
		}
	}
	if (horizontal < kMinEllipseRadius) {
		horizontal = kFallbackEllipseHorizontal;
	}
	if (vertical   < kMinEllipseRadius) {
		vertical   = 1.0f;
	}
}

Vector3 StagePlayScene::SpecialBoltStart(const Vector3& playerPos, const Vector3& dir) const {
	// 自機の体を囲む楕円（画面に投影したカプセル）の表面の点を返す（Storm Lock のチャージ電撃と同じ考え方）。
	// dir は正規化済みの「始点 → 対象」方向。
	float ellipseA = 0.0f, ellipseB = 0.0f;
	GetSpecialBodyEllipse(ellipseA, ellipseB);

	const Matrix4x4 camRot = MakeCameraRotateMatrix(camera_ ? camera_->GetRotate() : Vector3{ 0.0f, 0.0f, 0.0f });
	const Vector3 camRight = { camRot.m[0][0], camRot.m[0][1], camRot.m[0][2] };
	const Vector3 camUp    = { camRot.m[1][0], camRot.m[1][1], camRot.m[1][2] };
	// dir をカメラ平面に投影した成分から角度を求める
	const float cx = Dot(dir, camRight);
	const float cy = dir.x * camUp.x    + dir.y * camUp.y    + dir.z * camUp.z;
	const float ct = std::cos(std::atan2(cy, cx));
	const float st = std::sin(std::atan2(cy, cx));
	const float denom = std::sqrt((ellipseB * ct) * (ellipseB * ct) + (ellipseA * st) * (ellipseA * st));
	const float startR = (denom > kBasisEpsilon) ? (ellipseA * ellipseB) / denom : ellipseA;
	return { playerPos.x + dir.x * startR, playerPos.y + dir.y * startR, playerPos.z + dir.z * startR };
}

void StagePlayScene::EndSpecialMove() {
	specialActive_ = false;
	specialTimer_  = 0.0f;

	// クールタイム開始（両必殺技共通）。Shatterline は Recover(後隙)明けにここへ来る＝後隙明け開始。
	specialCooldownTimer_ = specialCooldown_;

	// 両方の必殺技の段取り・演出を戻す（描画物は遅延削除へ）＋無敵フラグを既定(true)へ戻す
	stormLock_.Reset();
	shatterline_.Reset();
	specialInvincible_ = true;

	// ワールド時間を通常に戻す
	SetTimeScale(TimeGroup::kWorld, 1.0f);

	// プレイヤー位置を「画面内クリップ範囲」に収めるため、入力オフセットを 0 に戻す
	playerInputOffset_ = { 0.0f, 0.0f };
	playerVelocity_    = { 0.0f, 0.0f };
}

void StagePlayScene::ApplySpecialCamera(const Vector3& playerWorldPos) {
	(void)playerWorldPos;
	if (!camera_ || !specialActive_) {
		return;
	}

	// Shatterline は専用のシネマティック演出（フェーズ別の目標姿勢を補間）に分岐。
	if (equippedSpecial_ == SpecialKind::kShatterline) {
		shatterline_.ApplyCamera(GetDxCore() ? GetDxCore()->GetDeltaTime() : 0.0f);
		return;
	}

	// Storm Lock：今のカメラから後ろ＋上へ引く（全フェーズ）
	stormLock_.ApplyCamera();
}

void StagePlayScene::RefreshPlayerHpInvincibility() {
	if (!player_) {
		return;
	}

	// 無敵の発生源を全て集約。どれか1つでも有効なら HP.enabled=false にして
	// CollisionManager::Update の自動ダメージ経路も止める。
	const bool justInv    = justDodgeActive_;
	const bool dodgeInv   = dodgeActive_ && dodgeTimer_ <= dodgeIFrameDuration_;
	const bool dmgInv     = playerInvincibilityTimer_ > 0.0f;
	const bool specialInv = specialActive_ && specialInvincible_;  // 後隙(Recover)では false ＝被弾可能
	const bool invincible = justInv || dodgeInv || dmgInv || specialInv || bossFinisher_.IsActive();

	Gameplay::Of(player_).GetHP().enabled = !invincible;
}
