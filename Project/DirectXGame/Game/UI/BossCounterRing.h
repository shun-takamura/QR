#pragma once
#include <array>
#include <memory>
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {
class Camera;
class SpriteManager;
class SpriteInstance;
} // namespace ArcanaEngine

/// <summary>相殺のアシストの輪の見た目の調整値（BossCounter.json の "ring"）。px は UI の仮想解像度</summary>
struct BossCounterRingParams {
	bool  visible = true;          // アシストの輪を出すか（設定で消せる）
	float approachSeconds = 0.6f;  // 攻撃の判定が出る何秒前から輪を出すか（World の時間）
	float sizePx = 150.0f;         // 動かない輪の直径 [px]
	float thicknessPx = 3.0f;      // 輪の線の太さ [px]（輪の大きさによらず同じ）
	float startScale = 2.4f;       // 縮む輪の出始めの大きさ（動かない輪の何倍か）
	ArcanaEngine::Vector4 targetColor{ 1.0f, 1.0f, 1.0f, 0.55f };  // 動かない輪の色
	ArcanaEngine::Vector4 closingColor{ 1.0f, 0.75f, 0.25f, 0.9f }; // 縮む輪の色
	ArcanaEngine::Vector4 openColor{ 0.35f, 1.0f, 0.95f, 1.0f };   // 受付の間の色（2 つとも）

	/// <summary>キーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="v">JsonTuning::Reader か Writer</param>
	template <class Visitor>
	void Visit(const Visitor& v) {
		v("visible", visible);
		v("approachSeconds", approachSeconds);
		v("sizePx", sizePx);
		v("thicknessPx", thicknessPx);
		v("startScale", startScale);
		v("targetColor", targetColor);
		v("closingColor", closingColor);
		v("openColor", openColor);
	}
};

/// <summary>
/// 相殺のアシストの輪（30_BossInteraction.md §3.1.6）。大きい輪が動かない輪へ縮んでいき、
/// 攻撃の判定が出る瞬間に重なる。色が変わっている間が相殺の受付。
/// 線の太さを大きさによらず保つため、画像ではなく短い線を並べて描く
/// </summary>
class BossCounterRing {
public:
	BossCounterRing();
	~BossCounterRing();

	/// <summary>スプライトを用意する</summary>
	/// <param name="spriteManager">スプライトの管理</param>
	void Initialize(ArcanaEngine::SpriteManager* spriteManager);
	/// <summary>輪を置き直す。出す物が無い・画面の外なら隠す</summary>
	/// <param name="active">相殺できる攻撃の最中か</param>
	/// <param name="open">受付中か（色を変える）</param>
	/// <param name="secondsToHit">攻撃の判定が出るまでの時間 [秒]（0 以下なら重なったまま）</param>
	/// <param name="worldPos">輪を出す所（ワールド）</param>
	/// <param name="camera">写すカメラ</param>
	/// <param name="params">見た目の調整値</param>
	void Update(bool active, bool open, float secondsToHit, const ArcanaEngine::Vector3& worldPos, const ArcanaEngine::Camera* camera, const BossCounterRingParams& params);
	/// <summary>輪を描く（隠している時は何もしない）</summary>
	void Draw();

private:
	static constexpr int kSegmentCount = 48; // 輪 1 つの線の数
	using Ring = std::array<std::unique_ptr<ArcanaEngine::SpriteInstance>, kSegmentCount>;

	/// <summary>輪 1 つの線を円に並べる</summary>
	/// <param name="ring">並べる輪</param>
	/// <param name="center">中心 [px]</param>
	/// <param name="diameter">直径 [px]</param>
	/// <param name="thickness">線の太さ [px]</param>
	/// <param name="color">色</param>
	static void PlaceRing(Ring& ring, const ArcanaEngine::Vector2& center, float diameter, float thickness, const ArcanaEngine::Vector4& color);

	Ring target_;  // 動かない輪
	Ring closing_; // 縮む輪
	bool initialized_ = false;
	bool shown_ = false;
};
