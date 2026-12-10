#include "CockpitScreenBoard.h"

#include "Cockpit/CockpitModel.h"
#include "Object3DInstance.h"
#include "ModelInstance.h"
#include "Material.h"
#include "RenderTexture.h"
#include "TextureManager.h"
#include "TextRenderer.h"
#include "MathUtility.h"
#include <cmath>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	// 板ポリ（幅 2 × 高さ 1、表が -Z）。タイトルのロゴ・HUB の HatchSign と共有
	constexpr const char* kBoardModelDir = "Resources/Models/TitleLogo";
	constexpr const char* kBoardMesh = "logo_plane.mesh";
	// 板ポリの半分の幅（スケール 1 で幅 2）
	constexpr float kHalfExtent = 0.5f;

	// 表示の発光の初期値
	constexpr float kDefaultEmissive = 0.06f;
	// 表示のブルームの倍率の初期値
	constexpr float kDefaultBloomScale = 1.2f;
	// 表示がチカチカして出る長さの初期値 [秒]
	constexpr float kDefaultAppearSeconds = 0.35f;
	// 地の不透明度の初期値
	constexpr float kDefaultBackgroundAlpha = 0.85f;
	// 緑の初期値
	constexpr Vector4 kDefaultGreen = { 0.35f, 1.0f, 0.6f, 1.0f };
	// 暗い緑の初期値
	constexpr Vector4 kDefaultDimGreen = { 0.12f, 0.45f, 0.25f, 1.0f };
	// 黄色の初期値
	constexpr Vector4 kDefaultYellow = { 1.0f, 0.82f, 0.2f, 1.0f };
	// 赤の初期値
	constexpr Vector4 kDefaultRed = { 1.0f, 0.25f, 0.38f, 1.0f };
}

CockpitScreenBoard::CockpitScreenBoard(float textureWidth, float textureHeight, const char* textureName, const char* boardName,
	const char* panelName, bool ownsSharedMaterial)
	: textureWidth_(textureWidth), textureHeight_(textureHeight), textureName_(textureName), boardName_(boardName),
	  panelName_(panelName), ownsSharedMaterial_(ownsSharedMaterial) {}

CockpitScreenBoard::~CockpitScreenBoard() = default;

void CockpitScreenBoard::ResetCommonTuning(const Vector3& offsetFromEye, const Vector3& rotationDegrees, float width,
	Vector2 panelScreenAnchor, float panelDistance, const Vector3& panelAngleOffsetDegrees, float panelScreenWidth) {
	offsetFromEye_ = offsetFromEye;
	rotationDegrees_ = rotationDegrees;
	width_ = width;
	panelScreenAnchor_ = panelScreenAnchor;
	panelDistance_ = panelDistance;
	panelFaceEye_ = true;
	panelAngleOffsetDegrees_ = panelAngleOffsetDegrees;
	panelScreenWidth_ = panelScreenWidth;
	emissive_ = kDefaultEmissive;
	bloomScale_ = kDefaultBloomScale;
	appearSeconds_ = kDefaultAppearSeconds;
	backgroundAlpha_ = kDefaultBackgroundAlpha;
	green_ = kDefaultGreen;
	dimGreen_ = kDefaultDimGreen;
	yellow_ = kDefaultYellow;
	red_ = kDefaultRed;
}

void CockpitScreenBoard::InitializeBoards(Object3DManager* object3DManager, DirectXCore* dxCore, SRVManager* srvManager) {
	texture_ = CreateBoardTexture(dxCore, srvManager, textureWidth_, textureHeight_, textureName_);
	board_ = CreateBoardModel(object3DManager, dxCore, boardName_);
	panel_ = CreateBoardModel(object3DManager, dxCore, panelName_);
	appearTime_ = -1.0f;
}

void CockpitScreenBoard::Finalize() {
	// 板のモデルはタイトルのロゴ・HatchSign と共有なので、持ち主が発光を戻す（テクスチャは使う側が毎フレーム貼り直す）
	ReleaseBoard(board_, texture_, textureName_, ownsSharedMaterial_);
	panel_.reset();
}

void CockpitScreenBoard::Update(float deltaTime, const Vector3& mechOrigin, const Vector3& thirdPersonEye,
	const Vector3& thirdPersonTarget, float fovY, float aspect) {
	time_ += deltaTime;
	if (!board_ || !panel_) {
		return;
	}
	// 板ポリは 2 × 1。中身の縦横比に合わせる
	const float heightPerWidth = textureHeight_ / textureWidth_;

	const Vector3 eye = CockpitModel::GetSeatedEye();
	board_->SetTranslate(Add(Add(mechOrigin, eye), offsetFromEye_));
	board_->SetRotate({ DegToRad(rotationDegrees_.x), DegToRad(rotationDegrees_.y), DegToRad(rotationDegrees_.z) });
	board_->SetScale({ width_ * kHalfExtent, width_ * heightPerWidth * kHalfExtent, 1.0f });
	board_->Update();

	// 据え付けたパネル：三人称のカメラの画面の panelScreenAnchor に見える所
	PlaceOnScreen(*panel_, panelScreenAnchor_, panelDistance_, panelFaceEye_, panelAngleOffsetDegrees_, panelScreenWidth_,
		heightPerWidth, thirdPersonEye, thirdPersonTarget, fovY, aspect);
	panel_->Update();
	ApplyMaterial();
}

void CockpitScreenBoard::PlaceOnScreen(Object3DInstance& panel, Vector2 anchor, float distance, bool faceEye,
	const Vector3& angleOffsetDegrees, float screenWidth, float heightPerWidth,
	const Vector3& eye, const Vector3& target, float fovY, float aspect) {
	// カメラの基底（左手系。right = up × forward、up = forward × right）から、画面の anchor に見える向きへ distance 進んだ所
	const Vector3 f = Normalize(Subtract(target, eye));
	const Vector3 r = Normalize(Vector3{ f.z, 0.0f, -f.x });
	const Vector3 u = Cross(f, r);
	const float tanV = std::tan(fovY * 0.5f);
	const float sx = anchor.x * tanV * aspect;
	const float sy = anchor.y * tanV;
	const Vector3 dir = Normalize(Vector3{ f.x + r.x * sx + u.x * sy, f.y + r.y * sx + u.y * sy, f.z + r.z * sx + u.z * sy });
	panel.SetTranslate({ eye.x + dir.x * distance, eye.y + dir.y * distance, eye.z + dir.z * distance });
	// 板ポリの表 -Z をカメラの側へ。yaw 0 が +Z・pitch は正が下向き（StageStartPart::ApplyCamera と同じ）。
	// 目へ向けるなら板からカメラへの向き（-dir）、画面と平行ならカメラの前（f）を使う。そこから少しずらす
	const Vector3& face = faceEye ? dir : f;
	const float yaw = std::atan2(face.x, face.z);
	const float pitch = -std::atan2(face.y, std::sqrt(face.x * face.x + face.z * face.z));
	panel.SetRotate({ pitch + DegToRad(angleOffsetDegrees.x), yaw + DegToRad(angleOffsetDegrees.y), DegToRad(angleOffsetDegrees.z) });
	// 画面の幅（その距離で 2·tanH·距離）に対する割合からワールドの幅を出す
	const float width = screenWidth * 2.0f * tanV * aspect * distance;
	panel.SetScale({ width * kHalfExtent, width * heightPerWidth * kHalfExtent, 1.0f });
}

void CockpitScreenBoard::ApplyMaterial() {
	ApplyGlowMaterial(board_.get(), textureName_, ownsSharedMaterial_, emissive_);
}

std::unique_ptr<RenderTexture> CockpitScreenBoard::CreateBoardTexture(DirectXCore* dxCore, SRVManager* srvManager, float width, float height,
	const std::string& textureName) {
	auto texture = std::make_unique<RenderTexture>();
	constexpr float kClearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	texture->Initialize(dxCore, srvManager, static_cast<uint32_t>(width), static_cast<uint32_t>(height),
		DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, kClearColor);
	TextureManager::GetInstance()->RegisterExternalTexture(textureName, texture->GetResource(), texture->GetSRVIndex());
	return texture;
}

std::unique_ptr<Object3DInstance> CockpitScreenBoard::CreateBoardModel(Object3DManager* object3DManager, DirectXCore* dxCore, const std::string& name) {
	auto board = std::make_unique<Object3DInstance>();
	board->Initialize(object3DManager, dxCore, kBoardModelDir, kBoardMesh, name);
	return board;
}

void CockpitScreenBoard::ApplyGlowMaterial(Object3DInstance* board, const std::string& textureName, bool setTexture, float emissive) {
	ModelInstance* model = board ? board->GetModelInstance() : nullptr;
	// テクスチャの差し替えは GPU の準備後（準備時に .mat のパスで上書きされるため）
	if (!model || !model->IsGPUReady()) {
		return;
	}
	if (setTexture && model->GetTextureFilePath() != textureName) {
		model->SetTextureFilePath(textureName);
	}
	for (const RenderSubmesh& sm : model->GetSubmeshes()) {
		if (!sm.material) {
			continue;
		}
		// 光の当たり方で明暗が出ないよう、描いた色をそのまま出す
		sm.material->enableLighting = 0;
		sm.material->color = { 1.0f, 1.0f, 1.0f, 1.0f };
		sm.material->dissolveEnable = kDissolveOff;
	}
	// 文字の所だけ光らせる（テクスチャを掛けた発光）
	model->SetEmissiveByMaterialName("", { emissive, emissive, emissive }, 1.0f);
}

void CockpitScreenBoard::ReleaseBoard(std::unique_ptr<Object3DInstance>& board, std::unique_ptr<RenderTexture>& texture,
	const std::string& textureName, bool clearEmissive) {
	if (clearEmissive && board) {
		if (ModelInstance* model = board->GetModelInstance()) {
			model->ClearEmissive();
		}
	}
	TextureManager::GetInstance()->UnregisterExternalTexture(textureName);
	if (texture) {
		texture->Finalize();
		texture.reset();
	}
	board.reset();
}

void CockpitScreenBoard::BindTexture(Object3DInstance& target) {
	if (ModelInstance* model = target.GetModelInstance(); model && model->IsGPUReady()) {
		model->SetTextureFilePath(textureName_);
	}
}

Object3DInstance* CockpitScreenBoard::DrawTarget(bool firstPerson) const {
	return firstPerson ? board_.get() : panel_.get();
}

void CockpitScreenBoard::RenderContentsTexture(ID3D12GraphicsCommandList* commandList) {
	TextRenderer* tr = TextRenderer::GetInstance();
	if (!texture_ || !tr->IsInitialized() || !IsShown()) {
		return;
	}
	texture_->BeginRender(commandList);   // 透明でクリア
	tr->BeginOffscreen(textureWidth_, textureHeight_);
	DrawContents();
	tr->FlushOffscreen();
	texture_->EndRender(commandList);
}

void CockpitScreenBoard::Draw(DirectXCore* dxCore, bool firstPerson) {
	Object3DInstance* target = DrawTarget(firstPerson);
	if (!target || !IsShown()) {
		return;
	}
	// 板のモデルは共有なので、描く直前にこの表示の絵を貼る（テクスチャは描くときに引かれる）
	BindTexture(*target);
	target->Draw(dxCore);
}

void CockpitScreenBoard::DrawBloom(DirectXCore* dxCore, bool firstPerson) {
	Object3DInstance* target = DrawTarget(firstPerson);
	if (!target || !IsShown()) {
		return;
	}
	BindTexture(*target);
	target->DrawBloomPass(dxCore, bloomScale_);
}

// ---------------------------------------------------------------- 積む（RenderTexture のピクセル）

void CockpitScreenBoard::Text(std::string_view text, float x, float y, float size, const Vector4& color) {
	TextRenderer::GetInstance()->DrawText(text, { x, y }, size, WithAlpha(color, alpha_));
}

void CockpitScreenBoard::TextCentered(std::string_view text, float cx, float y, float size, const Vector4& color) {
	const float width = TextRenderer::GetInstance()->MeasureWidth(text, size);
	Text(text, cx - width * 0.5f, y, size, color);
}

void CockpitScreenBoard::Rect(float x, float y, float w, float h, const Vector4& color) {
	TextRenderer::GetInstance()->DrawRect({ x, y }, { w, h }, WithAlpha(color, alpha_));
}

void CockpitScreenBoard::Frame(float x, float y, float w, float h, float thickness, const Vector4& color) {
	Rect(x, y, w, thickness, color);
	Rect(x, y + h - thickness, w, thickness, color);
	Rect(x, y, thickness, h, color);
	Rect(x + w - thickness, y, thickness, h, color);
}

// ---------------------------------------------------------------- ImGui

void CockpitScreenBoard::OnImGuiPlacement(const char* idSuffix, const char* firstPersonHeading, const char* thirdPersonHeading) {
#ifdef _DEBUG
	const std::string suffix = idSuffix;
	auto label = [&suffix](const char* name) { return std::string(name) + suffix; };
	ImGui::TextDisabled("%s", firstPersonHeading);
	ImGui::DragFloat3(label("Offset From Eye").c_str(), &offsetFromEye_.x, 0.005f);
	ImGui::DragFloat3(label("Rotation (deg)").c_str(), &rotationDegrees_.x, 0.5f);
	ImGui::DragFloat(label("Width (m)").c_str(), &width_, 0.005f, 0.05f, 3.0f);
	ImGui::TextDisabled("%s", thirdPersonHeading);
	ImGui::DragFloat2(label("Panel Screen Anchor (-1..1)").c_str(), &panelScreenAnchor_.x, 0.005f, -1.5f, 1.5f);
	ImGui::DragFloat(label("Panel Distance (m)").c_str(), &panelDistance_, 0.1f, 1.0f, 200.0f);
	ImGui::Checkbox(label("Panel Face Eye (off = parallel to screen)").c_str(), &panelFaceEye_);
	ImGui::DragFloat3(label("Panel Angle Offset (deg)").c_str(), &panelAngleOffsetDegrees_.x, 0.5f);
	ImGui::DragFloat(label("Panel Screen Width (ratio)").c_str(), &panelScreenWidth_, 0.005f, 0.05f, 1.0f);
	ImGui::TextDisabled("Common");
	ImGui::DragFloat(label("Emissive").c_str(), &emissive_, 0.005f, 0.0f, 2.0f);
	ImGui::DragFloat(label("Bloom Scale").c_str(), &bloomScale_, 0.05f, 0.0f, 50.0f);
	ImGui::DragFloat(label("Appear (s)").c_str(), &appearSeconds_, 0.01f, 0.0f, 2.0f);
	ImGui::DragFloat(label("Background Alpha").c_str(), &backgroundAlpha_, 0.01f, 0.0f, 1.0f);
#else
	(void)idSuffix;
	(void)firstPersonHeading;
	(void)thirdPersonHeading;
#endif // _DEBUG
}

void CockpitScreenBoard::OnImGuiColorsAndPreview(const char* idSuffix, Vector2 previewSize) {
#ifdef _DEBUG
	const std::string suffix = idSuffix;
	auto label = [&suffix](const char* name) { return std::string(name) + suffix; };
	ImGui::ColorEdit4(label("Green").c_str(), &green_.x);
	ImGui::ColorEdit4(label("Dim Green").c_str(), &dimGreen_.x);
	ImGui::ColorEdit4(label("Yellow").c_str(), &yellow_.x);
	ImGui::ColorEdit4(label("Red").c_str(), &red_.x);
	if (texture_) {
		ImGui::Image((ImTextureID)TextureManager::GetInstance()->GetSrvHandleGPU(textureName_).ptr, ImVec2(previewSize.x, previewSize.y));
	}
#else
	(void)idSuffix;
	(void)previewSize;
#endif // _DEBUG
}
