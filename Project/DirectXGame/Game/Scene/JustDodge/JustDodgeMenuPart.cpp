#include "JustDodgeMenuPart.h"
#include "MathUtility.h"
#include "SpriteInstance.h"
#include "Camera.h"
#include "InputAction.h"
#include "SoundManager.h"
#include "TextRenderer.h"
#include "RandomGenerator.h"
#include "WindowsApplication.h"
#include "Json/JsonValue.h"

#include <algorithm>
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	constexpr const char* kWhiteTexture  = "Resources/Textures/white1x1.dds";
	constexpr const char* kCircleTexture = "Resources/Textures/circle.dds";
	// これより短い時間・距離は 0 とみなす
	constexpr float kNearZero = 1e-4f;
	// 項目の枠は 45 度回した四角（ひし形に見せる）
	constexpr float kDiamondRotation = kPi * 0.25f;
	// TextRenderer の文字の高さ（倍率 1 の時。Framework がフォントを 32px で bake している）
	constexpr float kFontPixelHeight = 32.0f;
	// 項目の並び（0＝上, 1＝右, 2＝下, 3＝左）の向き（画面座標。y は下が +）
	constexpr Vector2 kItemDirections[JustDodgeMenuPart::kItemCount] = {
		{ 0.0f, -1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { -1.0f, 0.0f },
	};
	// 選ばなかった項目は、閉じる時間のこの割合で消し切る（選んだ項目より早く消して目立たせる）
	constexpr float kUnchosenFadeRate = 2.0f;
	// 45 度回した四角の、外接する幅（一辺 × √2）の半分＝中心から角まで
	constexpr float kHalfDiagonal = 0.70710678f;
	// 輪の点は真上から時計回りに並べる（上が 0）
	constexpr float kRingStartAngle = -kPi * 0.5f;

	/// <summary>0〜1 を ease-out（3 次）にかける</summary>
	/// <param name="u">入力（0〜1 に切る）</param>
	/// <returns>なめらかに止まる 0〜1</returns>
	float EaseOutCubic(float u) {
		u = std::clamp(u, 0.0f, 1.0f);
		const float inv = 1.0f - u;
		return 1.0f - inv * inv * inv;
	}

	/// <summary>数をあれば読む</summary>
	void ReadFloat(const JsonValue& j, const char* key, float& v) {
		v = static_cast<float>(j[key].AsDouble(v));
	}
	/// <summary>[x, y] をあれば読む</summary>
	void ReadVec2(const JsonValue& j, const char* key, Vector2& v) {
		const JsonValue& a = j[key];
		if (a.IsArray() && a.Size() >= 2) {
			v.x = static_cast<float>(a[0].AsDouble(v.x));
			v.y = static_cast<float>(a[1].AsDouble(v.y));
		}
	}
	/// <summary>[r, g, b, a] をあれば読む</summary>
	void ReadVec4(const JsonValue& j, const char* key, Vector4& v) {
		const JsonValue& a = j[key];
		if (a.IsArray() && a.Size() >= 4) {
			v.x = static_cast<float>(a[0].AsDouble(v.x));
			v.y = static_cast<float>(a[1].AsDouble(v.y));
			v.z = static_cast<float>(a[2].AsDouble(v.z));
			v.w = static_cast<float>(a[3].AsDouble(v.w));
		}
	}
	/// <summary>[x, y] を作る</summary>
	JsonValue MakeVec2(const Vector2& v) {
		JsonValue a = JsonValue::MakeArray();
		a.Push(JsonValue(static_cast<double>(v.x)));
		a.Push(JsonValue(static_cast<double>(v.y)));
		return a;
	}
	/// <summary>[r, g, b, a] を作る</summary>
	JsonValue MakeVec4(const Vector4& v) {
		JsonValue a = JsonValue::MakeArray();
		a.Push(JsonValue(static_cast<double>(v.x)));
		a.Push(JsonValue(static_cast<double>(v.y)));
		a.Push(JsonValue(static_cast<double>(v.z)));
		a.Push(JsonValue(static_cast<double>(v.w)));
		return a;
	}
	/// <summary>色の不透明度だけ掛ける</summary>
	Vector4 WithAlpha(const Vector4& c, float alpha) {
		return { c.x, c.y, c.z, c.w * alpha };
	}
	/// <summary>真ん中を中心にしたスプライトを作る</summary>
	std::unique_ptr<SpriteInstance> MakeCentered(SpriteManager* sm, const char* texture, const std::string& name) {
		auto s = std::make_unique<SpriteInstance>();
		s->Initialize(sm, texture, name);
		s->SetAnchorPoint({ 0.5f, 0.5f });
		return s;
	}
}

JustDodgeMenuPart::JustDodgeMenuPart() = default;
JustDodgeMenuPart::~JustDodgeMenuPart() = default;

void JustDodgeMenuPart::Initialize(SpriteManager* spriteManager, const std::array<int, kItemCount>& actionIds) {
	actionIds_ = actionIds;
	if (!spriteManager) {
		return;
	}
	for (int i = 0; i < kItemCount; ++i) {
		const std::string n = std::to_string(i);
		itemFrame_[i]   = MakeCentered(spriteManager, kWhiteTexture, "JdMenuFrame" + n);
		itemFill_[i]    = MakeCentered(spriteManager, kWhiteTexture, "JdMenuFill" + n);
		buttonRound_[i] = MakeCentered(spriteManager, kCircleTexture, "JdMenuRound" + n);
		buttonPlate_[i] = MakeCentered(spriteManager, kWhiteTexture, "JdMenuPlate" + n);
	}
	for (int i = 0; i < kRingDotCount; ++i) {
		ringDots_[i] = MakeCentered(spriteManager, kCircleTexture, "JdMenuRing" + std::to_string(i));
	}
	for (int i = 0; i < kLineSpriteCount; ++i) {
		lineCore_[i] = MakeCentered(spriteManager, kWhiteTexture, "JdMenuLineCore" + std::to_string(i));
		lineGlow_[i] = MakeCentered(spriteManager, kWhiteTexture, "JdMenuLineGlow" + std::to_string(i));
	}
	initialized_ = true;
	Reset();
}

void JustDodgeMenuPart::Begin(const InputActionMap* actions, bool drawCloneLines) {
	elapsed_ = 0.0f;
	closeTime_ = -1.0f;
	chosen_ = -1;
	remainRatio_ = 1.0f;
	drawCloneLines_ = drawCloneLines;
	cloneTargetValid_.fill(false);
	lineJitterTimer_ = 0.0f;
	RerollLineJitter();
	RefreshPrompts(actions);
	if (!seElectric_.empty()) {
		SoundManager::GetInstance()->Play2DSound(seElectric_);
	}
}

void JustDodgeMenuPart::Close(int chosenIndex) {
	if (elapsed_ < 0.0f || closeTime_ >= 0.0f) {
		return;
	}
	chosen_ = (chosenIndex >= 0 && chosenIndex < kItemCount) ? chosenIndex : -1;
	closeTime_ = 0.0f;
}

void JustDodgeMenuPart::Reset() {
	elapsed_ = -1.0f;
	closeTime_ = -1.0f;
	chosen_ = -1;
	remainRatio_ = 1.0f;
	cloneTargetValid_.fill(false);
}

Vector2 JustDodgeMenuPart::GetScreenCenter() const {
	return {
		static_cast<float>(WindowsApplication::kUIWidth) * 0.5f + screenCenterOffset_.x,
		static_cast<float>(WindowsApplication::kUIHeight) * 0.5f + screenCenterOffset_.y,
	};
}

void JustDodgeMenuPart::SetCloneTarget(int index, const Vector2* targetPx) {
	if (index < 0 || index >= kItemCount) {
		return;
	}
	cloneTargetValid_[index] = targetPx != nullptr;
	if (targetPx) {
		cloneTargetPx_[index] = *targetPx;
	}
}

bool JustDodgeMenuPart::ProjectToScreen(const Vector3& world, const Camera* camera, Vector2& outPx) {
	if (!camera) {
		return false;
	}
	const Matrix4x4& vp = camera->GetViewProjectionMatrix();
	const float cx = world.x * vp.m[0][0] + world.y * vp.m[1][0] + world.z * vp.m[2][0] + vp.m[3][0];
	const float cy = world.x * vp.m[0][1] + world.y * vp.m[1][1] + world.z * vp.m[2][1] + vp.m[3][1];
	const float cw = world.x * vp.m[0][3] + world.y * vp.m[1][3] + world.z * vp.m[2][3] + vp.m[3][3];
	if (cw <= kNearZero) {
		return false;
	}
	outPx.x = (cx / cw * 0.5f + 0.5f) * static_cast<float>(WindowsApplication::kUIWidth);
	outPx.y = (1.0f - (cy / cw * 0.5f + 0.5f)) * static_cast<float>(WindowsApplication::kUIHeight);
	return true;
}

void JustDodgeMenuPart::RefreshPrompts(const InputActionMap* actions) {
	for (int i = 0; i < kItemCount; ++i) {
		prompts_[i] = actions ? actions->GetActionPrompt(actionIds_[i]) : InputPromptLabel{};
	}
}

void JustDodgeMenuPart::RerollLineJitter() {
	RandomGenerator* rng = RandomGenerator::GetInstance();
	for (auto& line : lineJitter_) {
		for (int k = 0; k <= kLineSegments; ++k) {
			// 両端は動かさない（項目と分身にぴたりと付ける）
			line[k] = (k == 0 || k == kLineSegments) ? 0.0f : rng->NextVisualFloat(-1.0f, 1.0f);
		}
	}
}

float JustDodgeMenuPart::MenuOpenAmount() const {
	if (elapsed_ < 0.0f) {
		return 0.0f;
	}
	const float u = (menuOpenSeconds_ > kNearZero) ? (elapsed_ - menuDelay_) / menuOpenSeconds_ : 1.0f;
	return EaseOutCubic(u);
}

float JustDodgeMenuPart::MenuAlpha() const {
	if (elapsed_ < 0.0f || elapsed_ < menuDelay_) {
		return 0.0f;
	}
	float alpha = std::clamp((menuOpenSeconds_ > kNearZero) ? (elapsed_ - menuDelay_) / menuOpenSeconds_ : 1.0f, 0.0f, 1.0f);
	if (closeTime_ >= 0.0f) {
		const float c = (closeSeconds_ > kNearZero) ? closeTime_ / closeSeconds_ : 1.0f;
		alpha *= std::clamp(1.0f - c, 0.0f, 1.0f);
	}
	return alpha;
}

Vector2 JustDodgeMenuPart::ItemPosition(int i) const {
	const float r = itemRadius_ * MenuOpenAmount();
	return { centerPx_.x + kItemDirections[i].x * r, centerPx_.y + kItemDirections[i].y * r };
}

void JustDodgeMenuPart::ItemAppearance(int i, float& outScale, float& outAlpha) const {
	outScale = 1.0f;
	outAlpha = std::clamp((menuOpenSeconds_ > kNearZero) ? (elapsed_ - menuDelay_) / menuOpenSeconds_ : 1.0f, 0.0f, 1.0f);
	if (elapsed_ < 0.0f) {
		outAlpha = 0.0f;
		return;
	}
	if (closeTime_ < 0.0f) {
		return;
	}
	const float c = std::clamp((closeSeconds_ > kNearZero) ? closeTime_ / closeSeconds_ : 1.0f, 0.0f, 1.0f);
	if (i == chosen_) {
		// 選んだ項目：大きくなりながら消える
		outScale = 1.0f + chosenScaleAdd_ * EaseOutCubic(c);
		outAlpha *= 1.0f - c;
	} else {
		outAlpha *= (std::max)(0.0f, 1.0f - c * kUnchosenFadeRate);
	}
}

bool JustDodgeMenuPart::IsVisible() const {
	if (elapsed_ < 0.0f) {
		return false;
	}
	const bool menuShown = closeTime_ < 0.0f || closeTime_ < closeSeconds_;
	return menuShown || elapsed_ < justSeconds_ || elapsed_ < flashSeconds_;
}

void JustDodgeMenuPart::Update(float dt, const InputActionMap* actions, float remainRatio) {
	if (!initialized_ || elapsed_ < 0.0f) {
		return;
	}
	elapsed_ += dt;
	if (closeTime_ >= 0.0f) {
		closeTime_ += dt;
	}
	remainRatio_ = std::clamp(remainRatio, 0.0f, 1.0f);
	if (!IsVisible()) {
		Reset();
		return;
	}
	// 最後に触った機器が変わったら（パッド⇔キーボード）ボタン表示を作り直す
	if (actions && actions->IsLastDeviceChanged()) {
		RefreshPrompts(actions);
	}
	lineJitterTimer_ += dt;
	if (lineJitterTimer_ >= lineJitterInterval_) {
		lineJitterTimer_ = 0.0f;
		RerollLineJitter();
	}

	const float menuAlpha = MenuAlpha();
	// 項目
	for (int i = 0; i < kItemCount; ++i) {
		float scale = 1.0f;
		float alpha = 0.0f;
		ItemAppearance(i, scale, alpha);
		const Vector2 p = ItemPosition(i);
		const float frame = itemSize_ * scale;
		const float fill = (std::max)(0.0f, itemSize_ - itemBorder_ * 2.0f) * scale;
		itemFrame_[i]->SetPosition(p);
		itemFrame_[i]->SetRotation(kDiamondRotation);
		itemFrame_[i]->SetSize({ frame, frame });
		itemFrame_[i]->SetColor(WithAlpha(itemFrameColor_, alpha));
		itemFrame_[i]->Update();
		itemFill_[i]->SetPosition(p);
		itemFill_[i]->SetRotation(kDiamondRotation);
		itemFill_[i]->SetSize({ fill, fill });
		itemFill_[i]->SetColor(WithAlpha(itemFillColor_, alpha));
		itemFill_[i]->Update();
		// ボタン：パッドは色付きの丸、キーボードはキー名の幅の板
		const InputPromptLabel& pr = prompts_[i];
		buttonRound_[i]->SetPosition(p);
		buttonRound_[i]->SetSize({ buttonSize_ * scale, buttonSize_ * scale });
		buttonRound_[i]->SetColor(WithAlpha(pr.color, alpha));
		buttonRound_[i]->Update();
		float plateWidth = plateHeight_;
		if (TextRenderer* tr = TextRenderer::GetInstance(); tr->IsInitialized() && !pr.text.empty()) {
			plateWidth = (std::max)(plateHeight_, tr->MeasureWidth(pr.text, buttonTextScale_) + platePadding_ * 2.0f);
		}
		buttonPlate_[i]->SetPosition(p);
		buttonPlate_[i]->SetSize({ plateWidth * scale, plateHeight_ * scale });
		buttonPlate_[i]->SetColor(WithAlpha(plateColor_, alpha));
		buttonPlate_[i]->Update();
	}

	// 残り時間の輪：真上から時計回りに、残っている分だけ明るい
	const int lit = static_cast<int>(std::ceil(remainRatio_ * static_cast<float>(kRingDotCount)));
	const float ringR = ringRadius_ * MenuOpenAmount();
	for (int k = 0; k < kRingDotCount; ++k) {
		const float a = kRingStartAngle + kTwoPi * static_cast<float>(k) / static_cast<float>(kRingDotCount);
		ringDots_[k]->SetPosition({ centerPx_.x + std::cos(a) * ringR, centerPx_.y + std::sin(a) * ringR });
		ringDots_[k]->SetSize({ ringDotSize_, ringDotSize_ });
		ringDots_[k]->SetColor(WithAlpha(k < lit ? ringOnColor_ : ringOffColor_, menuAlpha));
		ringDots_[k]->Update();
	}

	// 電気の線（案 A）：項目の角から分身へ、ぎざぎざの折れ線
	if (drawCloneLines_) {
		for (int i = 0; i < kItemCount; ++i) {
			if (!cloneTargetValid_[i]) {
				continue;
			}
			float scale = 1.0f;
			float alpha = 0.0f;
			ItemAppearance(i, scale, alpha);
			const Vector2 p = ItemPosition(i);
			const float tip = itemSize_ * scale * kHalfDiagonal;
			const Vector2 start{ p.x + kItemDirections[i].x * tip, p.y + kItemDirections[i].y * tip };
			const Vector2 end = cloneTargetPx_[i];
			const Vector2 d{ end.x - start.x, end.y - start.y };
			const float len = std::sqrt(d.x * d.x + d.y * d.y);
			if (len < kNearZero) {
				continue;
			}
			const Vector2 n{ -d.y / len, d.x / len }; // 線に直角な向き
			for (int k = 0; k < kLineSegments; ++k) {
				const float t0 = static_cast<float>(k) / static_cast<float>(kLineSegments);
				const float t1 = static_cast<float>(k + 1) / static_cast<float>(kLineSegments);
				const float j0 = lineJitter_[i][k] * lineJitterPx_;
				const float j1 = lineJitter_[i][k + 1] * lineJitterPx_;
				const Vector2 a{ start.x + d.x * t0 + n.x * j0, start.y + d.y * t0 + n.y * j0 };
				const Vector2 b{ start.x + d.x * t1 + n.x * j1, start.y + d.y * t1 + n.y * j1 };
				const Vector2 mid{ (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f };
				const float segLen = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
				const float rot = std::atan2(b.y - a.y, b.x - a.x);
				const int s = i * kLineSegments + k;
				lineGlow_[s]->SetPosition(mid);
				lineGlow_[s]->SetRotation(rot);
				lineGlow_[s]->SetSize({ segLen, lineGlowThickness_ });
				lineGlow_[s]->SetColor(WithAlpha(lineGlowColor_, alpha));
				lineGlow_[s]->Update();
				lineCore_[s]->SetPosition(mid);
				lineCore_[s]->SetRotation(rot);
				lineCore_[s]->SetSize({ segLen, lineThickness_ });
				lineCore_[s]->SetColor(WithAlpha(lineCoreColor_, alpha));
				lineCore_[s]->Update();
			}
		}
	}
}

void JustDodgeMenuPart::DrawSprites() {
	if (!initialized_ || elapsed_ < 0.0f || MenuAlpha() <= 0.0f) {
		return;
	}
	if (drawCloneLines_) {
		for (int i = 0; i < kItemCount; ++i) {
			if (!cloneTargetValid_[i]) {
				continue;
			}
			for (int k = 0; k < kLineSegments; ++k) {
				lineGlow_[i * kLineSegments + k]->Draw();
				lineCore_[i * kLineSegments + k]->Draw();
			}
		}
	}
	for (auto& dot : ringDots_) {
		dot->Draw();
	}
	for (int i = 0; i < kItemCount; ++i) {
		itemFrame_[i]->Draw();
		itemFill_[i]->Draw();
		if (prompts_[i].text.empty()) {
			continue;
		}
		if (prompts_[i].hasColor) {
			buttonRound_[i]->Draw();
		} else {
			buttonPlate_[i]->Draw();
		}
	}
}

void JustDodgeMenuPart::DrawTexts() {
	if (!initialized_ || elapsed_ < 0.0f) {
		return;
	}
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!tr->IsInitialized()) {
		return;
	}
	const float screenW = static_cast<float>(WindowsApplication::kUIWidth);
	const float screenH = static_cast<float>(WindowsApplication::kUIHeight);

	// 閃光：成立した瞬間に画面全体を青白く覆って消える
	if (flashSeconds_ > kNearZero && elapsed_ < flashSeconds_) {
		tr->DrawRect({ 0.0f, 0.0f }, { screenW, screenH }, WithAlpha(flashColor_, 1.0f - elapsed_ / flashSeconds_));
	}

	// JUST：大きい所から縮んで止まり、最後に消える
	if (elapsed_ < justSeconds_) {
		const float pop = (justPopSeconds_ > kNearZero) ? EaseOutCubic(elapsed_ / justPopSeconds_) : 1.0f;
		const float scale = justTextScale_ * (justStartScale_ + (1.0f - justStartScale_) * pop);
		const float fadeStart = justSeconds_ - justFadeSeconds_;
		float alpha = 1.0f;
		if (justFadeSeconds_ > kNearZero && elapsed_ > fadeStart) {
			alpha = 1.0f - (elapsed_ - fadeStart) / justFadeSeconds_;
		}
		const char* text = "JUST";
		const float w = tr->MeasureWidth(text, scale);
		const Vector2 c{ centerPx_.x + justOffset_.x, centerPx_.y + justOffset_.y };
		tr->DrawText(text, { c.x - w * 0.5f, c.y - kFontPixelHeight * scale * 0.5f }, scale,
			WithAlpha(justColor_, alpha), justOutline_, WithAlpha(justOutlineColor_, alpha));
	}

	if (MenuAlpha() <= 0.0f) {
		return;
	}
	for (int i = 0; i < kItemCount; ++i) {
		float scale = 1.0f;
		float alpha = 0.0f;
		ItemAppearance(i, scale, alpha);
		if (alpha <= 0.0f) {
			continue;
		}
		const Vector2 p = ItemPosition(i);
		// ボタン名（パッドは丸の上に白、キーボードは板の上に濃い色）
		const InputPromptLabel& pr = prompts_[i];
		if (!pr.text.empty()) {
			const float s = buttonTextScale_ * scale;
			const float w = tr->MeasureWidth(pr.text, s);
			tr->DrawText(pr.text, { p.x - w * 0.5f, p.y - kFontPixelHeight * s * 0.5f }, s,
				WithAlpha(pr.hasColor ? roundTextColor_ : plateTextColor_, alpha));
		}
		// 項目名：枠の外側（上は上、右は右…）
		const std::string& label = labels_[i];
		if (label.empty()) {
			continue;
		}
		const float ls = labelTextScale_;
		const float lw = tr->MeasureWidth(label, ls);
		const float lh = kFontPixelHeight * ls;
		const float out = itemSize_ * scale * kHalfDiagonal + labelGap_;
		Vector2 pos{ p.x - lw * 0.5f, p.y - lh * 0.5f };
		switch (i) {
			case 0: { pos.y = p.y - out - lh; } break;
			case 1: { pos.x = p.x + out; } break;
			case 2: { pos.y = p.y + out; } break;
			default: { pos.x = p.x - out - lw; } break;
		}
		tr->DrawText(label, pos, ls, WithAlpha(labelColor_, alpha), labelOutline_, WithAlpha(labelOutlineColor_, alpha));
	}
}

void JustDodgeMenuPart::LoadFromJson(const JsonValue& j) {
	if (!j.IsObject()) {
		return;
	}
	ReadFloat(j, "flashSeconds", flashSeconds_);
	ReadVec4(j, "flashColor", flashColor_);
	ReadFloat(j, "justSeconds", justSeconds_);
	ReadFloat(j, "justPopSeconds", justPopSeconds_);
	ReadFloat(j, "justFadeSeconds", justFadeSeconds_);
	ReadFloat(j, "justStartScale", justStartScale_);
	ReadFloat(j, "justTextScale", justTextScale_);
	ReadVec2(j, "justOffset", justOffset_);
	ReadVec4(j, "justColor", justColor_);
	ReadVec4(j, "justOutlineColor", justOutlineColor_);
	ReadFloat(j, "justOutline", justOutline_);
	seElectric_ = j["seElectric"].AsString(seElectric_);
	ReadFloat(j, "menuDelay", menuDelay_);
	ReadFloat(j, "menuOpenSeconds", menuOpenSeconds_);
	ReadFloat(j, "itemRadius", itemRadius_);
	ReadFloat(j, "itemSize", itemSize_);
	ReadFloat(j, "itemBorder", itemBorder_);
	ReadVec4(j, "itemFrameColor", itemFrameColor_);
	ReadVec4(j, "itemFillColor", itemFillColor_);
	ReadFloat(j, "buttonSize", buttonSize_);
	ReadFloat(j, "buttonTextScale", buttonTextScale_);
	ReadFloat(j, "plateHeight", plateHeight_);
	ReadFloat(j, "platePadding", platePadding_);
	ReadVec4(j, "plateColor", plateColor_);
	ReadVec4(j, "plateTextColor", plateTextColor_);
	ReadVec4(j, "roundTextColor", roundTextColor_);
	ReadFloat(j, "labelTextScale", labelTextScale_);
	ReadFloat(j, "labelGap", labelGap_);
	ReadVec4(j, "labelColor", labelColor_);
	ReadVec4(j, "labelOutlineColor", labelOutlineColor_);
	ReadFloat(j, "labelOutline", labelOutline_);
	const JsonValue& labels = j["labels"];
	if (labels.IsArray()) {
		for (size_t i = 0; i < labels.Size() && i < static_cast<size_t>(kItemCount); ++i) {
			labels_[i] = labels[i].AsString(labels_[i]);
		}
	}
	ReadVec2(j, "screenCenterOffset", screenCenterOffset_);
	ReadFloat(j, "closeSeconds", closeSeconds_);
	ReadFloat(j, "chosenScaleAdd", chosenScaleAdd_);
	ReadFloat(j, "ringRadius", ringRadius_);
	ReadFloat(j, "ringDotSize", ringDotSize_);
	ReadVec4(j, "ringOnColor", ringOnColor_);
	ReadVec4(j, "ringOffColor", ringOffColor_);
	ReadFloat(j, "lineThickness", lineThickness_);
	ReadFloat(j, "lineGlowThickness", lineGlowThickness_);
	ReadFloat(j, "lineJitterPx", lineJitterPx_);
	ReadFloat(j, "lineJitterInterval", lineJitterInterval_);
	ReadVec4(j, "lineCoreColor", lineCoreColor_);
	ReadVec4(j, "lineGlowColor", lineGlowColor_);
}

JsonValue JustDodgeMenuPart::ToJson() const {
	JsonValue j = JsonValue::MakeObject();
	j["flashSeconds"] = static_cast<double>(flashSeconds_);
	j["flashColor"] = MakeVec4(flashColor_);
	j["justSeconds"] = static_cast<double>(justSeconds_);
	j["justPopSeconds"] = static_cast<double>(justPopSeconds_);
	j["justFadeSeconds"] = static_cast<double>(justFadeSeconds_);
	j["justStartScale"] = static_cast<double>(justStartScale_);
	j["justTextScale"] = static_cast<double>(justTextScale_);
	j["justOffset"] = MakeVec2(justOffset_);
	j["justColor"] = MakeVec4(justColor_);
	j["justOutlineColor"] = MakeVec4(justOutlineColor_);
	j["justOutline"] = static_cast<double>(justOutline_);
	j["seElectric"] = JsonValue(seElectric_);
	j["menuDelay"] = static_cast<double>(menuDelay_);
	j["menuOpenSeconds"] = static_cast<double>(menuOpenSeconds_);
	j["itemRadius"] = static_cast<double>(itemRadius_);
	j["itemSize"] = static_cast<double>(itemSize_);
	j["itemBorder"] = static_cast<double>(itemBorder_);
	j["itemFrameColor"] = MakeVec4(itemFrameColor_);
	j["itemFillColor"] = MakeVec4(itemFillColor_);
	j["buttonSize"] = static_cast<double>(buttonSize_);
	j["buttonTextScale"] = static_cast<double>(buttonTextScale_);
	j["plateHeight"] = static_cast<double>(plateHeight_);
	j["platePadding"] = static_cast<double>(platePadding_);
	j["plateColor"] = MakeVec4(plateColor_);
	j["plateTextColor"] = MakeVec4(plateTextColor_);
	j["roundTextColor"] = MakeVec4(roundTextColor_);
	j["labelTextScale"] = static_cast<double>(labelTextScale_);
	j["labelGap"] = static_cast<double>(labelGap_);
	j["labelColor"] = MakeVec4(labelColor_);
	j["labelOutlineColor"] = MakeVec4(labelOutlineColor_);
	j["labelOutline"] = static_cast<double>(labelOutline_);
	{
		JsonValue labels = JsonValue::MakeArray();
		for (const std::string& l : labels_) {
			labels.Push(JsonValue(l));
		}
		j["labels"] = std::move(labels);
	}
	j["screenCenterOffset"] = MakeVec2(screenCenterOffset_);
	j["closeSeconds"] = static_cast<double>(closeSeconds_);
	j["chosenScaleAdd"] = static_cast<double>(chosenScaleAdd_);
	j["ringRadius"] = static_cast<double>(ringRadius_);
	j["ringDotSize"] = static_cast<double>(ringDotSize_);
	j["ringOnColor"] = MakeVec4(ringOnColor_);
	j["ringOffColor"] = MakeVec4(ringOffColor_);
	j["lineThickness"] = static_cast<double>(lineThickness_);
	j["lineGlowThickness"] = static_cast<double>(lineGlowThickness_);
	j["lineJitterPx"] = static_cast<double>(lineJitterPx_);
	j["lineJitterInterval"] = static_cast<double>(lineJitterInterval_);
	j["lineCoreColor"] = MakeVec4(lineCoreColor_);
	j["lineGlowColor"] = MakeVec4(lineGlowColor_);
	return j;
}

bool JustDodgeMenuPart::OnImGui() {
	bool changed = false;
#ifdef _DEBUG
	ImGui::Text("Menu %s  elapsed %.2f  close %.2f  chosen %d", elapsed_ >= 0.0f ? "ON" : "off", elapsed_, closeTime_, chosen_);
	if (ImGui::TreeNode("Success (Flash / JUST)")) {
		changed |= ImGui::DragFloat("Flash Seconds", &flashSeconds_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::ColorEdit4("Flash Color", &flashColor_.x);
		changed |= ImGui::DragFloat("JUST Seconds", &justSeconds_, 0.01f, 0.0f, 3.0f, "%.2f");
		changed |= ImGui::DragFloat("JUST Pop Seconds", &justPopSeconds_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("JUST Fade Seconds", &justFadeSeconds_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("JUST Start Scale", &justStartScale_, 0.05f, 1.0f, 5.0f, "%.2f");
		changed |= ImGui::DragFloat("JUST Text Scale", &justTextScale_, 0.05f, 0.5f, 8.0f, "%.2f");
		changed |= ImGui::DragFloat2("JUST Offset (px)", &justOffset_.x, 1.0f, -800.0f, 800.0f, "%.0f");
		changed |= ImGui::ColorEdit4("JUST Color", &justColor_.x);
		changed |= ImGui::ColorEdit4("JUST Outline Color", &justOutlineColor_.x);
		changed |= ImGui::DragFloat("JUST Outline", &justOutline_, 0.1f, 0.0f, 10.0f, "%.1f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Diamond")) {
		changed |= ImGui::DragFloat("Menu Delay", &menuDelay_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("Open Seconds", &menuOpenSeconds_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("Close Seconds", &closeSeconds_, 0.01f, 0.0f, 1.0f, "%.2f");
		changed |= ImGui::DragFloat("Chosen Scale Add", &chosenScaleAdd_, 0.01f, 0.0f, 3.0f, "%.2f");
		changed |= ImGui::DragFloat("Item Radius (px)", &itemRadius_, 0.5f, 0.0f, 400.0f, "%.0f");
		changed |= ImGui::DragFloat("Item Size (px)", &itemSize_, 0.5f, 4.0f, 200.0f, "%.0f");
		changed |= ImGui::DragFloat("Item Border (px)", &itemBorder_, 0.1f, 0.0f, 30.0f, "%.1f");
		changed |= ImGui::ColorEdit4("Item Frame Color", &itemFrameColor_.x);
		changed |= ImGui::ColorEdit4("Item Fill Color", &itemFillColor_.x);
		changed |= ImGui::DragFloat("Button Size (px)", &buttonSize_, 0.5f, 4.0f, 120.0f, "%.0f");
		changed |= ImGui::DragFloat("Button Text Scale", &buttonTextScale_, 0.01f, 0.1f, 4.0f, "%.2f");
		changed |= ImGui::DragFloat("Plate Height (px)", &plateHeight_, 0.5f, 4.0f, 120.0f, "%.0f");
		changed |= ImGui::DragFloat("Plate Padding (px)", &platePadding_, 0.5f, 0.0f, 60.0f, "%.0f");
		changed |= ImGui::ColorEdit4("Plate Color", &plateColor_.x);
		changed |= ImGui::ColorEdit4("Plate Text Color", &plateTextColor_.x);
		changed |= ImGui::ColorEdit4("Round Text Color", &roundTextColor_.x);
		changed |= ImGui::DragFloat("Label Text Scale", &labelTextScale_, 0.01f, 0.1f, 4.0f, "%.2f");
		changed |= ImGui::DragFloat("Label Gap (px)", &labelGap_, 0.5f, -50.0f, 200.0f, "%.0f");
		changed |= ImGui::ColorEdit4("Label Color", &labelColor_.x);
		changed |= ImGui::ColorEdit4("Label Outline Color", &labelOutlineColor_.x);
		changed |= ImGui::DragFloat("Label Outline", &labelOutline_, 0.1f, 0.0f, 10.0f, "%.1f");
		changed |= ImGui::DragFloat2("Screen Center Offset (B)", &screenCenterOffset_.x, 1.0f, -800.0f, 800.0f, "%.0f");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Remain Ring")) {
		changed |= ImGui::DragFloat("Ring Radius (px)", &ringRadius_, 0.5f, 0.0f, 500.0f, "%.0f");
		changed |= ImGui::DragFloat("Ring Dot Size (px)", &ringDotSize_, 0.1f, 0.0f, 40.0f, "%.1f");
		changed |= ImGui::ColorEdit4("Ring On Color", &ringOnColor_.x);
		changed |= ImGui::ColorEdit4("Ring Off Color", &ringOffColor_.x);
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Electric Lines (A)")) {
		changed |= ImGui::DragFloat("Line Thickness (px)", &lineThickness_, 0.1f, 0.0f, 20.0f, "%.1f");
		changed |= ImGui::DragFloat("Glow Thickness (px)", &lineGlowThickness_, 0.1f, 0.0f, 60.0f, "%.1f");
		changed |= ImGui::DragFloat("Jitter (px)", &lineJitterPx_, 0.1f, 0.0f, 80.0f, "%.1f");
		changed |= ImGui::DragFloat("Jitter Interval", &lineJitterInterval_, 0.005f, 0.005f, 0.5f, "%.3f");
		changed |= ImGui::ColorEdit4("Line Core Color", &lineCoreColor_.x);
		changed |= ImGui::ColorEdit4("Line Glow Color", &lineGlowColor_.x);
		ImGui::TreePop();
	}
#endif
	return changed;
}
