#pragma once
#include <memory>
#include "Vector2.h"
#include "Vector4.h"

namespace ArcanaEngine {
class SpriteManager;
class SpriteInstance;
} // namespace ArcanaEngine

/// <summary>スタンゲージのバーの見た目の調整値（BossStun.json の "bar"）。px は UI の仮想解像度</summary>
struct BossStunBarParams {
	bool  visible = true;       // バーを出すか（設定で消せる）
	float gapPx = 8.0f;         // ボスの HP バーの下端からの隙間 [px]
	float heightPx = 6.0f;      // バーの高さ [px]
	float framePx = 2.0f;       // 下地の枠の太さ [px]
	float flashSeconds = 0.25f; // 溜まった時に明るく光る長さ [秒]
	ArcanaEngine::Vector4 backColor{ 0.05f, 0.05f, 0.08f, 0.8f };  // 下地の色
	ArcanaEngine::Vector4 fillColor{ 0.95f, 0.75f, 0.2f, 1.0f };   // 溜まった量の色
	ArcanaEngine::Vector4 flashColor{ 1.0f, 1.0f, 1.0f, 1.0f };    // 溜まった瞬間の色
	ArcanaEngine::Vector4 downColor{ 0.35f, 0.85f, 1.0f, 1.0f };   // ダウン中（残り時間）の色

	/// <summary>キーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(const Visitor& v) {
		v("visible", visible);
		v("gapPx", gapPx);
		v("heightPx", heightPx);
		v("framePx", framePx);
		v("flashSeconds", flashSeconds);
		v("backColor", backColor);
		v("fillColor", fillColor);
		v("flashColor", flashColor);
		v("downColor", downColor);
	}
};

/// <summary>
/// ボスのスタンゲージのバー（30_BossInteraction.md §3.1.5）。ボスの HP バーの下に細く出す。
/// ふだんは溜まった量、ダウン中はダウンの残り時間を見せる
/// </summary>
class BossStunBar {
public:
	BossStunBar();
	~BossStunBar();

	/// <summary>スプライトを用意する</summary>
	/// <param name="spriteManager">スプライトの管理</param>
	void Initialize(ArcanaEngine::SpriteManager* spriteManager);
	/// <summary>溜まった量に合わせてバーを置き直す</summary>
	/// <param name="dt">経過時間 [秒]（スローの影響を受けない UI の時間）</param>
	/// <param name="ratio">溜まった割合（ダウン中は残り時間の割合）。0〜1</param>
	/// <param name="down">ダウン中なら true</param>
	/// <param name="topLeft">ボスの HP バーの左下の角 [px]</param>
	/// <param name="width">バーの幅 [px]</param>
	/// <param name="params">見た目の調整値</param>
	void Update(float dt, float ratio, bool down, const ArcanaEngine::Vector2& topLeft, float width, const BossStunBarParams& params);
	/// <summary>バーを描く（設定で消している時は何もしない）</summary>
	void Draw();

private:
	std::unique_ptr<ArcanaEngine::SpriteInstance> back_; // 下地
	std::unique_ptr<ArcanaEngine::SpriteInstance> fill_; // 溜まった量
	bool  visible_ = false;
	float lastRatio_ = 0.0f;  // 前のフレームの割合（増えたら光らせる）
	float flashTimer_ = 0.0f; // 光の残り [秒]
};
