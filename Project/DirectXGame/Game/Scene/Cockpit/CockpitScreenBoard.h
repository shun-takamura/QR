#pragma once
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include <memory>
#include <string>
#include <string_view>

namespace ArcanaEngine {
class Object3DInstance;
class Object3DManager;
class DirectXCore;
class SRVManager;
class RenderTexture;
class InputActionMap;
} // namespace ArcanaEngine

struct ID3D12GraphicsCommandList;

/// <summary>
/// コクピットの緑のネオンの表示（16_StageStart.md §3.1 / §3.2。LaunchControlBoard と LaunchTachometer の共通部分）。
/// 中身は派生クラスが RenderTexture に積み、同じ絵を 2 枚の板ポリ（logo_plane.mesh、2 × 1、表が −Z）に貼る：
///   一人称 … 座ったパイロットの目からの相対に浮く板
///   三人称 … 三人称のカメラの画面の位置と距離から置くパネル（PlaceOnScreen）
/// 板のモデルはタイトルのロゴ・HatchSign とも共有なので、描く直前にこの表示の絵を貼る。
/// 調整値（置き場所・発光・色）は派生クラスの LoadTuning / SaveTuning から VisitPlacementTuning / VisitColorTuning を通す。
/// </summary>
class CockpitScreenBoard {
public:
	virtual ~CockpitScreenBoard();

	/// <summary>板の発光を戻し（共有のマテリアルの持ち主のときだけ）、外部テクスチャの登録と RenderTexture・板を解放する</summary>
	void Finalize();

	/// <summary>一人称の板（座ったパイロットの目からの相対）と三人称のパネル（カメラの画面の位置から）を置く</summary>
	/// <param name="deltaTime">経過 [秒]</param>
	/// <param name="mechOrigin">機体の原点（ワールド）</param>
	/// <param name="thirdPersonEye">三人称のカメラの目（前進 0 のとき、ワールド）</param>
	/// <param name="thirdPersonTarget">三人称のカメラの注視点（前進 0 のとき、ワールド）</param>
	/// <param name="fovY">三人称のカメラの縦の画角 [ラジアン]</param>
	/// <param name="aspect">三人称のカメラの縦横比（幅 / 高さ）</param>
	void Update(float deltaTime, const ArcanaEngine::Vector3& mechOrigin, const ArcanaEngine::Vector3& thirdPersonEye, const ArcanaEngine::Vector3& thirdPersonTarget,
		float fovY, float aspect);

	/// <summary>中身を RenderTexture に描く。シーンの RT を描き始める前に呼ぶ（RTV とビューポートを切り替える）</summary>
	/// <param name="commandList">描画のコマンドリスト</param>
	void RenderContentsTexture(ID3D12GraphicsCommandList* commandList);
	/// <summary>この表示の絵を貼ってから、一人称なら宙に浮く板、三人称ならパネルを描く（半透明なので最後に）</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="firstPerson">一人称なら true</param>
	void Draw(ArcanaEngine::DirectXCore* dxCore, bool firstPerson);
	/// <summary>発光パスで板の文字の所を描く</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="firstPerson">一人称なら true</param>
	void DrawBloom(ArcanaEngine::DirectXCore* dxCore, bool firstPerson);

	/// <summary>表示を出しているかを返す</summary>
	/// <returns>出していれば true</returns>
	virtual bool IsShown() const { return appearTime_ >= 0.0f; }
	/// <summary>案内に出すキーを引く入力アクションを渡す（最後に使った機器に合わせて表示が変わる）</summary>
	/// <param name="actions">入力アクション（nullptr ならキーボード・マウスの案内）</param>
	void SetActionMap(const ArcanaEngine::InputActionMap* actions) { actions_ = actions; }

	/// <summary>
	/// 三人称のパネルを、カメラの画面の anchor に見える向きへ distance 進んだ所に置く。板は logo_plane.mesh（2 × 1、表が −Z）
	/// </summary>
	/// <param name="panel">置く板</param>
	/// <param name="anchor">画面の位置（端が ±1、上が +）</param>
	/// <param name="distance">カメラからの距離 [m]</param>
	/// <param name="faceEye">true で目の位置へ向ける（false で画面と平行）</param>
	/// <param name="angleOffsetDegrees">そこからずらす角度 [度]（ピッチ・ヨー・ロール）</param>
	/// <param name="screenWidth">幅（画面の幅の何倍か）</param>
	/// <param name="heightPerWidth">高さ ÷ 幅</param>
	/// <param name="eye">カメラの目（ワールド）</param>
	/// <param name="target">カメラの注視点（ワールド）</param>
	/// <param name="fovY">カメラの縦の画角 [ラジアン]</param>
	/// <param name="aspect">カメラの縦横比（幅 / 高さ）</param>
	static void PlaceOnScreen(ArcanaEngine::Object3DInstance& panel, ArcanaEngine::Vector2 anchor, float distance, bool faceEye,
		const ArcanaEngine::Vector3& angleOffsetDegrees, float screenWidth, float heightPerWidth,
		const ArcanaEngine::Vector3& eye, const ArcanaEngine::Vector3& target, float fovY, float aspect);

	// ---- 文字を描いた光る板の共通部品（この基底を使わない表示板 HatchSign とも共有する）

	/// <summary>板に貼る RenderTexture（透明でクリア）を作り、名前で TextureManager に登録する</summary>
	/// <param name="dxCore">DirectX の基盤</param>
	/// <param name="srvManager">SRV の管理</param>
	/// <param name="width">幅 [px]</param>
	/// <param name="height">高さ [px]</param>
	/// <param name="textureName">登録する名前</param>
	/// <returns>作ったテクスチャ</returns>
	static std::unique_ptr<ArcanaEngine::RenderTexture> CreateBoardTexture(ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager, float width, float height,
		const std::string& textureName);
	/// <summary>板のモデル（タイトルのロゴと共有の 1 枚板）を作る</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	/// <param name="dxCore">DirectX の基盤</param>
	/// <param name="name">オブジェクトの名前</param>
	/// <returns>作った板</returns>
	static std::unique_ptr<ArcanaEngine::Object3DInstance> CreateBoardModel(ArcanaEngine::Object3DManager* object3DManager, ArcanaEngine::DirectXCore* dxCore, const std::string& name);
	/// <summary>板を「描いた色をそのまま出し、文字の所だけ光る」材質にする（GPU の準備前は何もしない）</summary>
	/// <param name="board">板（null なら何もしない）</param>
	/// <param name="textureName">貼るテクスチャの名前</param>
	/// <param name="setTexture">テクスチャも貼るか（共有の材質の持ち主だけ true）</param>
	/// <param name="emissive">発光の強さ</param>
	static void ApplyGlowMaterial(ArcanaEngine::Object3DInstance* board, const std::string& textureName, bool setTexture, float emissive);
	/// <summary>板の発光を戻し（clearEmissive のとき）、テクスチャの登録を外して板とテクスチャを捨てる</summary>
	/// <param name="board">板</param>
	/// <param name="texture">テクスチャ</param>
	/// <param name="textureName">登録した名前</param>
	/// <param name="clearEmissive">共有の板の発光を戻すか（共有の材質の持ち主だけ true）</param>
	static void ReleaseBoard(std::unique_ptr<ArcanaEngine::Object3DInstance>& board, std::unique_ptr<ArcanaEngine::RenderTexture>& texture,
		const std::string& textureName, bool clearEmissive);

protected:
	/// <summary>中身の大きさと名前を決める</summary>
	/// <param name="textureWidth">RenderTexture の幅 [px]</param>
	/// <param name="textureHeight">RenderTexture の高さ [px]</param>
	/// <param name="textureName">RenderTexture をモデルのテクスチャとして引く名前</param>
	/// <param name="boardName">一人称の板の名前</param>
	/// <param name="panelName">三人称のパネルの名前</param>
	/// <param name="ownsSharedMaterial">共有の板のモデルのマテリアルの持ち主か（true なら毎フレーム絵を貼り、Finalize で発光を戻す）</param>
	CockpitScreenBoard(float textureWidth, float textureHeight, const char* textureName, const char* boardName,
		const char* panelName, bool ownsSharedMaterial);

	/// <summary>中身を描く RenderTexture を作って外部テクスチャとして登録し、一人称と三人称の板のモデルを読み込む</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	void InitializeBoards(ArcanaEngine::Object3DManager* object3DManager, ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager);

	/// <summary>中身（RenderTexture のピクセル）を積む</summary>
	virtual void DrawContents() = 0;

	/// <summary>置き場所を渡された既定に、発光・地の濃さ・チラつき・色を共通の既定に戻す</summary>
	/// <param name="offsetFromEye">一人称：座った目からの位置 [m]</param>
	/// <param name="rotationDegrees">一人称：傾き [度]</param>
	/// <param name="width">一人称：板の幅 [m]</param>
	/// <param name="panelScreenAnchor">三人称：画面の位置</param>
	/// <param name="panelDistance">三人称：カメラからの距離 [m]</param>
	/// <param name="panelAngleOffsetDegrees">三人称：足す傾き [度]</param>
	/// <param name="panelScreenWidth">三人称：幅（画面に対する割合）</param>
	void ResetCommonTuning(const ArcanaEngine::Vector3& offsetFromEye, const ArcanaEngine::Vector3& rotationDegrees, float width,
		ArcanaEngine::Vector2 panelScreenAnchor, float panelDistance, const ArcanaEngine::Vector3& panelAngleOffsetDegrees, float panelScreenWidth);

	/// <summary>置き場所・発光・地の濃さのキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitPlacementTuning(Self& self, const Visitor& v);
	/// <summary>色のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitColorTuning(Self& self, const Visitor& v);

	/// <summary>置き場所・発光・地の濃さの ImGui を表示する</summary>
	/// <param name="idSuffix">ImGui の ID の後ろに付ける文字（"##tacho" など。無ければ ""）</param>
	/// <param name="firstPersonHeading">一人称の見出し</param>
	/// <param name="thirdPersonHeading">三人称の見出し</param>
	void OnImGuiPlacement(const char* idSuffix, const char* firstPersonHeading, const char* thirdPersonHeading);
	/// <summary>色の ImGui と中身の絵を表示する</summary>
	/// <param name="idSuffix">ImGui の ID の後ろに付ける文字</param>
	/// <param name="previewSize">中身の絵の表示の大きさ [px]</param>
	void OnImGuiColorsAndPreview(const char* idSuffix, ArcanaEngine::Vector2 previewSize);

	// RenderTexture のピクセルで積む
	/// <summary>文字を積む</summary>
	/// <param name="text">文字列</param>
	/// <param name="x">左端 [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="size">文字の高さ [px]</param>
	/// <param name="color">色</param>
	void Text(std::string_view text, float x, float y, float size, const ArcanaEngine::Vector4& color);
	/// <summary>文字を横の中央にそろえて積む</summary>
	/// <param name="text">文字列</param>
	/// <param name="cx">中央の x [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="size">文字の高さ [px]</param>
	/// <param name="color">色</param>
	void TextCentered(std::string_view text, float cx, float y, float size, const ArcanaEngine::Vector4& color);
	/// <summary>塗りつぶしの四角を積む</summary>
	/// <param name="x">左端 [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="w">幅 [px]</param>
	/// <param name="h">高さ [px]</param>
	/// <param name="color">色</param>
	void Rect(float x, float y, float w, float h, const ArcanaEngine::Vector4& color);
	/// <summary>四角の枠線（4 辺）を積む</summary>
	/// <param name="x">左端 [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="w">幅 [px]</param>
	/// <param name="h">高さ [px]</param>
	/// <param name="thickness">線の太さ [px]</param>
	/// <param name="color">色</param>
	void Frame(float x, float y, float w, float h, float thickness, const ArcanaEngine::Vector4& color);

	float alpha_ = 1.0f;   // 出るときのチラつき（全部の色の不透明度に掛ける）
	const ArcanaEngine::InputActionMap* actions_ = nullptr;   // 案内のキーの名前と最後に使った機器を引く（持ち主は InputManager）
	float appearTime_ = -1.0f;
	float time_ = 0.0f;

	// 調整値（置き場所の既定は派生クラスの ResetToDefaults が ResetCommonTuning で入れる）
	ArcanaEngine::Vector3 offsetFromEye_{};            // 一人称：座った目からの板の位置（エンジン座標、正面 +Z）
	ArcanaEngine::Vector3 rotationDegrees_{};          // 一人称：目の方へ少し向ける
	float width_ = 0.0f;                 // 一人称：板の幅 [m]（高さは中身の縦横比）
	ArcanaEngine::Vector2 panelScreenAnchor_{};        // 三人称：パネルの中心が来る画面の位置（端が ±1、上が +）
	float panelDistance_ = 0.0f;         // 三人称：カメラからの距離 [m]
	bool panelFaceEye_ = true;           // 三人称：true でカメラの目の位置へ向ける、false で画面と平行
	ArcanaEngine::Vector3 panelAngleOffsetDegrees_{};  // 三人称：上の向きからずらす角度（度。ピッチ・ヨー・ロール）
	float panelScreenWidth_ = 0.0f;      // 三人称：パネルの幅（画面の幅に対する割合。距離を変えても画面の大きさは同じ）
	float emissive_ = 0.0f;              // 板の文字に足す明るさ
	float bloomScale_ = 0.0f;            // 板を発光 RT に書く倍率（強いと白地の箱がにじんで文字がつぶれる）
	float appearSeconds_ = 0.0f;         // 出るときのチラつき
	float backgroundAlpha_ = 0.0f;
	ArcanaEngine::Vector4 green_{};
	ArcanaEngine::Vector4 dimGreen_{};
	ArcanaEngine::Vector4 yellow_{};
	ArcanaEngine::Vector4 red_{};

private:
	/// <summary>板のマテリアルをライティングなし・文字の所だけ発光にする（GPU の準備ができてから）</summary>
	void ApplyMaterial();
	/// <summary>板のモデル（共有）にこの表示の絵を貼る（GPU の準備ができてから）</summary>
	/// <param name="target">貼る板</param>
	void BindTexture(ArcanaEngine::Object3DInstance& target);
	/// <summary>一人称なら浮く板、三人称ならパネルを返す</summary>
	/// <param name="firstPerson">一人称なら true</param>
	/// <returns>描く板（無ければ nullptr）</returns>
	ArcanaEngine::Object3DInstance* DrawTarget(bool firstPerson) const;

	float textureWidth_;
	float textureHeight_;
	std::string textureName_;
	std::string boardName_;
	std::string panelName_;
	bool ownsSharedMaterial_;

	std::unique_ptr<ArcanaEngine::RenderTexture> texture_;
	std::unique_ptr<ArcanaEngine::Object3DInstance> board_;   // 一人称：宙に浮く板
	std::unique_ptr<ArcanaEngine::Object3DInstance> panel_;   // 三人称：画面の位置から置くパネル
};

template <class Self, class Visitor>
void CockpitScreenBoard::VisitPlacementTuning(Self& self, const Visitor& v) {
	v("offsetFromEye", self.offsetFromEye_);
	v("rotationDegrees", self.rotationDegrees_);
	v("width", self.width_);
	// 画面の位置は [x, y, 0] で書く（今までのファイルの形）
	ArcanaEngine::Vector3 anchor = { self.panelScreenAnchor_.x, self.panelScreenAnchor_.y, 0.0f };
	v("panelScreenAnchor", anchor);
	if constexpr (Visitor::kIsReader) {
		self.panelScreenAnchor_ = { anchor.x, anchor.y };
	}
	v("panelDistance", self.panelDistance_);
	v("panelFaceEye", self.panelFaceEye_);
	v("panelScreenWidth", self.panelScreenWidth_);
	v("panelAngleOffsetDegrees", self.panelAngleOffsetDegrees_);
	v("emissive", self.emissive_);
	v("bloomScale", self.bloomScale_);
	v("appearSeconds", self.appearSeconds_);
	v("backgroundAlpha", self.backgroundAlpha_);
}

template <class Self, class Visitor>
void CockpitScreenBoard::VisitColorTuning(Self& self, const Visitor& v) {
	v("green", self.green_);
	v("dimGreen", self.dimGreen_);
	v("yellow", self.yellow_);
	v("red", self.red_);
}
