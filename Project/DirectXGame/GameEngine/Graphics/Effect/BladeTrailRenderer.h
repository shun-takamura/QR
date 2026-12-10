#pragma once
#include <wrl.h>
#include <d3d12.h>
#include <deque>
#include "Matrix4x4.h"
#include "Vector3.h"
#include "BladeTrailAppearance.h"

namespace ArcanaEngine {

class DirectXCore;
class Camera;

/// <summary>
/// 刃の軌跡（スラッシュトレイル）。毎フレーム刃の根元と刃先を記録し、振った面を光る帯で描く。
/// 点の間は Catmull-Rom でなめらかにつなぐ（速い振りで 1 フレームに大きく動いても角ばらない）。
/// 刃先の速さで濃さが決まるので、振った時だけ出て、構え・歩きでは出ない。
/// 時間は呼び出し側が渡す（自機の時間を渡せば、ヒットストップ中は弧が止まって残る）。
/// 乗算済み α で重ね、光る分を DrawBloomPass で発光 RT にも描く。
///
/// レジスタ：VS b0=ビュー射影 / PS b0=色。テクスチャは使わない。
/// </summary>
class BladeTrailRenderer {
public:
	/// <summary>ルートシグネチャ・通常/発光の 2 本の PSO・頂点バッファ・定数バッファを作る</summary>
	/// <param name="dxCore">デバイスとコマンドリストの取得元</param>
	void Initialize(DirectXCore* dxCore);

	/// <summary>点を古くし、寿命の切れた点を捨てる（AddSample より先に呼ぶ）</summary>
	/// <param name="deltaTime">経過時間 [秒]（0 なら何もしない＝ヒットストップ中は弧が残る）</param>
	void Update(float deltaTime);
	/// <summary>このフレームの刃の位置を足す（刃が出ている間だけ呼ぶ）</summary>
	/// <param name="root">刃の根元（ワールド）</param>
	/// <param name="tip">刃先（ワールド）</param>
	/// <param name="deltaTime">経過時間 [秒]（0 なら足さない。刃先の速さを出すのに使う）</param>
	void AddSample(const Vector3& root, const Vector3& tip, float deltaTime);
	/// <summary>軌跡を全部消す（武器の付け替え・場面の切り替え）</summary>
	void Clear();

	/// <summary>形と濃さを設定する</summary>
	/// <param name="appearance">見た目</param>
	void SetAppearance(const BladeTrailAppearance& appearance) { appearance_ = appearance; }
	/// <summary>色を設定する（刃の色に合わせて毎フレーム渡す）</summary>
	/// <param name="head">新しい所・刃先の縁の色</param>
	/// <param name="tail">古い所の色</param>
	void SetColors(const Vector3& head, const Vector3& tail) { headColor_ = head; tailColor_ = tail; }
	/// <summary>描く物があるか</summary>
	/// <returns>点が 2 つ以上あれば true</returns>
	bool IsVisible() const { return samples_.size() >= kMinDrawSamples; }

	/// <summary>シーン RT（本体 DSV）がバインド済みで、不透明物を描いた後に呼ぶ。ルートシグネチャを替える</summary>
	/// <param name="camera">描画に使うカメラ</param>
	void Draw(const Camera& camera);
	/// <summary>発光 RT に光る分だけを加算で描く（シーンの DrawBloomSources から）</summary>
	/// <param name="camera">描画に使うカメラ</param>
	void DrawBloomPass(const Camera& camera);

	/// <summary>調整用の ImGui（Debug だけ）</summary>
	/// <param name="appearance">編集する見た目</param>
	/// <returns>値を変えたら true（Debug 以外は常に false）</returns>
	static bool EditAppearance(BladeTrailAppearance& appearance);

private:
	// 描くのに要る点の数（帯は 2 点から）
	static constexpr size_t kMinDrawSamples = 2;

	/// <summary>記録した刃の位置 1 つ</summary>
	struct Sample {
		Vector3 root;
		Vector3 tip;
		float age = 0.0f;    // 足してから [秒]
		float speed = 0.0f;  // 刃先の速さ [m/秒]
	};
	/// <summary>帯の頂点（BladeTrail.VS.hlsl の入力と 1:1）</summary>
	struct Vertex {
		Vector3 position;    // ワールド
		float age;           // 古さ 0（新しい）〜1（消える）
		float side;          // 0＝根元, 1＝刃先
		float weight;        // 刃先の速さから決めた濃さ 0〜1
	};
	// BladeTrail.VS.hlsl の BladeTrailTransform と 1:1
	struct TransformForGPU {
		Matrix4x4 viewProjection;
	};
	// BladeTrail.PS.hlsl の BladeTrailParams と 1:1（16 バイト境界に注意）
	struct ParamsForGPU {
		Vector3 headColor;
		float intensity;
		Vector3 tailColor;
		float alpha;
		float fadePower;
		float edgeSharpness;
		float innerAlpha;
		float bloomScale;
		int   bloomPass;
		float padding0[3];
	};

	/// <summary>ルートシグネチャを作る（[0]=VS b0 の TransformForGPU、[1]=PS b0 の ParamsForGPU、どちらもルート CBV）</summary>
	void CreateRootSignature();
	/// <summary>帯の PSO を作る（両面描画・深度は読むだけ・三角形ストリップ）</summary>
	/// <param name="bloomPass">true で発光 RT（R16G16B16A16_FLOAT・加算）用、false でシーン RT（sRGB・乗算済み α）用</param>
	/// <returns>作った PSO</returns>
	Microsoft::WRL::ComPtr<ID3D12PipelineState> CreatePipelineState(bool bloomPass);
	/// <summary>点から帯の頂点を作って頂点バッファへ書く（点が変わった時だけ）</summary>
	void BuildVertices();
	/// <summary>CB を書いて帯を 1 回描く。描く物が無ければ何もしない</summary>
	/// <param name="camera">描画に使うカメラ</param>
	/// <param name="bloomPass">true で発光パス用の PSO と CB を使う</param>
	void DrawImpl(const Camera& camera, bool bloomPass);

	DirectXCore* dxCore_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> bloomPipelineState_;

	Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer_;
	D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};
	Vertex* vertexData_ = nullptr;
	UINT vertexCount_ = 0;
	bool verticesDirty_ = false;

	// 通常の描画と発光パスは同じフレームで描くので、CB を分ける
	Microsoft::WRL::ComPtr<ID3D12Resource> transformResource_;
	TransformForGPU* transformData_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> bloomTransformResource_;
	TransformForGPU* bloomTransformData_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> paramsResource_;
	ParamsForGPU* paramsData_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> bloomParamsResource_;
	ParamsForGPU* bloomParamsData_ = nullptr;

	BladeTrailAppearance appearance_;
	Vector3 headColor_{ 0.7f, 1.0f, 1.0f };
	Vector3 tailColor_{ 0.1f, 0.75f, 1.0f };
	std::deque<Sample> samples_;   // 古い順
	bool hasLastTip_ = false;
	Vector3 lastTip_{ 0.0f, 0.0f, 0.0f };
};

} // namespace ArcanaEngine
