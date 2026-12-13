#pragma once
#include <wrl.h>
#include <d3d12.h>
#include <cstdint>
#include <memory>
#include <vector>
#include "Matrix4x4.h"
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {

class DirectXCore;
class SRVManager;
class Object3DManager;
class Object3DInstance;
class AnimatedObject3DInstance;
class Camera;
class RenderTexture;
struct CameraForGPU;

/// <summary>
/// 平面リフレクション（水面・鏡）。
/// 水平な反射面（y = waterHeight）で鏡像にした ViewProj を持ち、登録された物だけを反射 RT へ描く。
///
/// - 鏡像 ViewProj は「鏡像行列 × 本編カメラの ViewProj」なので、反射 RT は画面座標で水面と1:1に対応する
///   （水面のシェーダは自分の画面座標でそのまま引ける）。
/// - CB は鏡側が1個だけ持つ。映る物は自分の World を使い回すので、映る物の数だけ CB が増えることはない。
/// - 水面より下の物は SV_ClipDistance で落とす（斜めニアクリップの代わり）。
/// - 空は反射 RT に描かず、水面のシェーダが反射ベクトルで cubemap を直接引く。
///   反射 RT の α=0 の所が「何も映っていない＝空」になる。
/// </summary>
class WaterReflection {
public:
	WaterReflection();
	/// <summary>反射 RT を解放する</summary>
	~WaterReflection();

	/// <summary>反射 RT（sRGB）・専用の深度・鏡側の CB（VS b1 の鏡像 ViewProj と PS b2 のカメラを 1 本に同居）を作る</summary>
	/// <param name="dxCore">デバイスとコマンドリストの取得元</param>
	/// <param name="srvManager">反射 RT の SRV を確保する先</param>
	/// <param name="object3DManager">映す物を描く時の DrawSetting に使う</param>
	/// <param name="resolutionScale">反射 RT の解像度倍率（本体解像度に対する比。0.25〜1.0）</param>
	void Initialize(DirectXCore* dxCore, SRVManager* srvManager, Object3DManager* object3DManager,
		float resolutionScale = 1.0f);

	//==============================
	// 映す物の登録
	//==============================
	/// <summary>静的なモデルを映す物に加える（nullptr・登録済みは無視）</summary>
	/// <param name="target">映す物</param>
	void AddTarget(Object3DInstance* target);
	/// <summary>静的なモデルを映す物から外す</summary>
	/// <param name="target">外す物</param>
	void RemoveTarget(Object3DInstance* target);
	/// <summary>アニメーションするモデル（自機・敵など）。スキニングは反射のパスの中で済ませる</summary>
	/// <param name="target">映す物（nullptr・登録済みは無視）</param>
	void AddTarget(AnimatedObject3DInstance* target);
	/// <summary>静的・アニメーションの両方を外す</summary>
	void ClearTargets();

	/// <summary>
	/// 反射 RT を更新する。シーン描画の最初（本編の不透明物より前）に呼ぶ。
	/// 呼んだ後は RTV/DSV が反射 RT のままなので、呼び出し側でシーン RT を貼り直すこと
	/// （ビューポート／シザーは本体解像度に戻して返す）。
	/// 描画距離内に映す物が無く、前フレームも空だったならパスごと飛ばす。
	/// </summary>
	/// <param name="camera">本編のカメラ（エフェクトのビルボードにも使う）</param>
	void Render(const Camera& camera);

	/// <summary>
	/// 視点を行列で直接渡す版。水面を描くカメラと別の視点で反射を作るとき
	/// （デバッグカメラ中にゲームカメラ基準の反射を確認する等）に使う。
	/// </summary>
	/// <param name="viewProjection">反射の基準にする ViewProj</param>
	/// <param name="eyePosition">反射の基準にする視点の位置</param>
	void Render(const Matrix4x4& viewProjection, const Vector3& eyePosition);

	/// <summary>
	/// エフェクト（GPU パーティクル・エフェクトの Primitive）も反射 RT に描くか。既定 false（タイトルは描かない）。
	/// ビルボードに View 行列が要るので、Render(const Camera&) の時だけ描く。
	/// </summary>
	/// <param name="draw">描くなら true</param>
	void SetDrawEffects(bool draw) { drawEffects_ = draw; }

	//==============================
	// パラメータ
	//==============================
	/// <summary>反射面の高さを設定する</summary>
	/// <param name="height">y [m]</param>
	void SetWaterHeight(float height) { waterHeight_ = height; }
	/// <summary>反射面の高さを返す</summary>
	/// <returns>y [m]</returns>
	float GetWaterHeight() const { return waterHeight_; }
	/// <summary>反射側の描画距離（本編カメラから物を包む球の表面まで）。これより遠い物は映さない</summary>
	/// <param name="distance">距離 [m]</param>
	void SetFarClip(float distance) { farClip_ = distance; }
	/// <summary>反射側の描画距離を返す</summary>
	/// <returns>距離 [m]</returns>
	float GetFarClip() const { return farClip_; }

	//==============================
	// 水面シェーダ向け
	//==============================
	/// <summary>反射 RT が SRV として読める状態か（最初の Render 以降 true）</summary>
	/// <returns>読めるなら true</returns>
	bool IsReady() const { return srvReady_; }
	/// <summary>このフレームの反射 RT に何か描かれているか（false なら空だけ映せばよい）</summary>
	/// <returns>描かれていれば true</returns>
	bool HasContent() const { return hasContent_; }
	/// <summary>反射 RT の SRV を返す（α=0 の所は空）</summary>
	/// <returns>SRV のハンドル</returns>
	D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandle() const;

	/// <summary>反射に使った視点の ViewProj（鏡像前）。水面はこれで投影して反射 RT を引く</summary>
	/// <returns>ViewProj</returns>
	const Matrix4x4& GetSourceViewProjection() const { return sourceViewProjection_; }
	/// <summary>反射に使った視点の位置。フレネル・反射方向・屈折の基準になる</summary>
	/// <returns>ワールド座標</returns>
	const Vector3& GetSourceEyePosition() const { return sourceEyePosition_; }

	/// <summary>このフレームに反射 RT へ描いた物の数（ArcanaProfiler/ImGui の確認用）</summary>
	/// <returns>描いた物の数</returns>
	uint32_t GetDrawnCount() const { return drawnCount_; }

	/// <summary>反射の描画距離・クリップ平面のずれの調整と、描いた数の表示（Debug だけ）</summary>
	void OnImGui();

private:
	// VS b1。反射用 VS の ReflectionCameraBuffer と 1:1
	struct ReflectionViewProjForGPU {
		Matrix4x4 viewProj;
		Vector4 clipPlane;
	};

	// VS b1（先頭）と PS b2（256 バイト先）を1本のバッファに同居させる
	static constexpr uint32_t kCameraCBOffset = 256;

	/// <summary>反射 RT 用の深度（D24S8）と DSV を作る（作り直しは前の物を捨てて）</summary>
	/// <param name="width">幅 [px]</param>
	/// <param name="height">高さ [px]</param>
	void CreateDepthBuffer(uint32_t width, uint32_t height);
	/// <summary>描画解像度 × 倍率の大きさ。描画解像度が変わっていたら RT と深度を作り直す</summary>
	void FitToRenderResolution();
	/// <summary>描画距離で映す物を絞り、鏡像 ViewProj とクリップ平面・鏡像カメラを CB に書いて反射 RT へ描く（映す物が無く RT も空なら飛ばす）</summary>
	/// <param name="viewProjection">反射の基準にする ViewProj</param>
	/// <param name="eyePosition">反射の基準にする視点の位置</param>
	/// <param name="view">本編カメラの View。null ならエフェクトは描かない</param>
	void RenderInternal(const Matrix4x4& viewProjection, const Vector3& eyePosition, const Matrix4x4* view);

	DirectXCore* dxCore_ = nullptr;
	SRVManager* srvManager_ = nullptr;
	Object3DManager* object3DManager_ = nullptr;

	std::unique_ptr<RenderTexture> renderTexture_;
	float resolutionScale_ = 1.0f;
	Microsoft::WRL::ComPtr<ID3D12Resource> depthBuffer_;
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;

	Microsoft::WRL::ComPtr<ID3D12Resource> cameraResource_;
	ReflectionViewProjForGPU* viewProjData_ = nullptr;
	CameraForGPU* cameraData_ = nullptr;

	std::vector<Object3DInstance*> targets_;
	std::vector<Object3DInstance*> visibleTargets_;
	std::vector<AnimatedObject3DInstance*> animatedTargets_;
	std::vector<AnimatedObject3DInstance*> visibleAnimatedTargets_;

	Matrix4x4 sourceViewProjection_{};
	Vector3 sourceEyePosition_{};

	float waterHeight_ = 0.0f;
	float farClip_ = 500.0f;
	// 水面ぎりぎりの物が接地部で途切れないよう、クリップ平面を少しだけ下げる
	float clipOffset_ = 0.01f;

	bool srvReady_ = false;
	bool hasContent_ = false;
	bool drawEffects_ = false;
	uint32_t drawnCount_ = 0;
};

} // namespace ArcanaEngine
