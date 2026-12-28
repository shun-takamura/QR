#pragma once
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include <array>
#include <memory>

namespace ArcanaEngine {
class SpriteManager;
class SpriteInstance;
class Camera;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// ボス戦のロックオンの照準マーカー。ロックオン中はボスの画面上の位置に、中心を指す細い三角 4 つ（上下左右）と
/// 細い輪＋白い点を出す。大きさはボスまでの距離によらず画面上で一定（遠くても近くても同じ見え方）。
/// ロックオンに入ると大きい所から回りながら縮んで現れ、外すと広がりながら消える（切り替えの音も鳴らす）。
/// テクスチャは tools/Python/gen_lockon_textures.py で作る（白い形＋黒い縁。色はここで掛ける）
/// </summary>
class BossLockOnMarker {
public:
	BossLockOnMarker();
	~BossLockOnMarker();

	/// <summary>スプライトを用意する</summary>
	/// <param name="spriteManager">スプライトの管理</param>
	void Initialize(ArcanaEngine::SpriteManager* spriteManager);
	/// <summary>ロックオンの状態を受けて、出る・消える動きと位置・回転を進める</summary>
	/// <param name="dt">経過時間 [秒]（スローの影響を受けない UI の時間）</param>
	/// <param name="lockOn">ロックオン中なら true</param>
	/// <param name="targetWorld">ボスの中心（ワールド）。ボスがいなければ nullptr（音を鳴らさずに消す）</param>
	/// <param name="camera">画面へ写すためのカメラ</param>
	void Update(float dt, bool lockOn, const ArcanaEngine::Vector3* targetWorld, const ArcanaEngine::Camera* camera);
	/// <summary>マーカーを描く（見えている時だけ）</summary>
	void Draw();
	/// <summary>表示を消して始めの状態に戻す（音は鳴らさない）</summary>
	void Reset();
	/// <summary>狙う部位を切り替えた：ロックオン中なら、縮んで現れる動きをもう一度出す（音は鳴らさない。30 番 §3.1.2）</summary>
	void RestartEngage();
	/// <summary>調整 UI（Debug のみ中身あり）</summary>
	/// <param name="changed">値を確定したら true にする（StagePlay.json の自動保存の合図）</param>
	void OnImGui(bool& changed);

	/// <summary>調整値を JSON の欄から読む（無いキーは今の値のまま）</summary>
	/// <param name="json">読み込み元の欄</param>
	void LoadTuning(const ArcanaEngine::JsonValue& json);
	/// <summary>調整値を JSON の欄へ書く</summary>
	/// <param name="json">書き込み先の欄</param>
	void SaveTuning(ArcanaEngine::JsonValue& json) const;

	/// <summary>ワールドの位置を UI の画面座標へ写す（相殺の輪も使う）</summary>
	/// <param name="world">写す位置</param>
	/// <param name="camera">カメラ</param>
	/// <param name="outPx">画面座標の書き込み先 [px]</param>
	/// <param name="outClipW">クリップ空間の w（カメラからの奥行き）の書き込み先</param>
	/// <returns>カメラの前にあれば true</returns>
	static bool ProjectToScreen(const ArcanaEngine::Vector3& world, const ArcanaEngine::Camera* camera, ArcanaEngine::Vector2& outPx, float& outClipW);

private:
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	static constexpr int kChevronCount = 4;

	std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kChevronCount> chevrons_; // 中心を指す三角（上・右・下・左）
	std::unique_ptr<ArcanaEngine::SpriteInstance> core_;  // 中心の細い輪
	std::unique_ptr<ArcanaEngine::SpriteInstance> pip_;   // 輪の中の白い点（明滅しない）

	bool    wasLockOn_  = false;  // 前のフレームのロックオン（切り替わりの検出）
	bool    onScreen_   = false;  // ボスがカメラの前にあって写せたか
	float   engageTime_ = -1.0f;  // ロックオンに入ってからの時間 [秒]（<0 は入っていない）
	float   releaseTime_ = -1.0f; // ロックオンを外してからの時間 [秒]（<0 は外す動きをしていない）
	float   spin_       = 0.0f;   // 三角の並びの回転 [rad]（入った直後だけ回って 0 で止まる）
	ArcanaEngine::Vector2 screenPos_  = { 0.0f, 0.0f };

	// 調整値
	float   radiusPx_          = 72.0f;  // 中心から三角までの距離 [px]（距離によらず一定）
	float   chevronSizePx_     = 40.0f;  // 三角 1 つの大きさ [px]
	float   coreSizePx_        = 36.0f;  // 中心の輪の大きさ [px]
	float   pipSizePx_         = 10.0f;  // 中心の白い点の大きさ [px]
	float   engageSpinAngle_   = 1.5708f; // 入った時に回り始める角度 [rad]（縮み切るまでに 0 へ戻る。既定は 90 度）
	float   engageSeconds_     = 0.22f;  // 入った時に縮み切るまでの時間 [秒]
	float   engageStartScale_  = 2.4f;   // 入った時の始めの大きさ（倍）
	float   releaseSeconds_    = 0.18f;  // 外した時に消え切るまでの時間 [秒]
	float   releaseEndScale_   = 1.6f;   // 外した時の終わりの大きさ（倍）
	float   corePulseSpeed_    = 6.0f;   // 中心の点の明滅の速さ [rad/秒]
	float   corePulseDepth_    = 0.2f;   // 中心の輪の明滅の深さ（0 で明滅しない）
	ArcanaEngine::Vector4 chevronColor_      = { 1.0f, 0.85f, 0.2f, 1.0f };   // 三角：黄色
	ArcanaEngine::Vector4 coreColor_         = { 1.0f, 0.85f, 0.2f, 1.0f };   // 中心の輪：黄色
	ArcanaEngine::Vector4 pipColor_          = { 1.0f, 1.0f, 1.0f, 1.0f };    // 中心の点：白

	/// <summary>今の出る・消える動きから、大きさの倍率と不透明度を求める</summary>
	/// <param name="outScale">大きさの倍率の書き込み先</param>
	/// <param name="outAlpha">不透明度の書き込み先</param>
	/// <returns>見えていれば true</returns>
	bool ComputeAppearance(float& outScale, float& outAlpha) const;
};
