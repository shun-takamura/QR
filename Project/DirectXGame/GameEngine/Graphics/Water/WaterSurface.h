#pragma once
#include <wrl.h>
#include <d3d12.h>
#include <cstdint>
#include <memory>
#include <string>
#include "Matrix4x4.h"
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {

class DirectXCore;
class SRVManager;
class RippleSimulation;
class Object3DManager;
class WaterReflection;
class Camera;
class CloudLayer;

/// <summary>
/// 浅い水面（1枚の水平な板）。専用 PSO で描く。
///
/// 1ピクセルで次を合成する：
///   - 反射：反射 RT（映す物）＋ 反射ベクトルで引いた cubemap（空）
///   - 透過：屈折レイが水底（水面 - depth）に当たった位置の床テクスチャ。平行光源・影で照らし、水の吸収を掛ける
///   - フレネル（Schlick）で反射と透過を混ぜ、最後に距離フォグ
///
/// レジスタは Object3D と取り決めを共有する（b1=平行光源 / b5,t3,s1,s2=シャドウ / b6=フォグ）。
/// t2 は PBR 法線用に空けておく。b7,t5,s4,t9 は遠景の雲（Skybox と同じ CloudLayer を挿す）。
///
/// 大河モード（ステージの低空。13_RiverWater.md）では床を描かず、t10 の川のマップの水深で
/// 水の色と不透明度を決め、乗算済み α で下の地形を透かす。範囲外と浅い所は描かない。
/// </summary>
class WaterSurface {
public:
	/// <summary>EmitRing で出した波の最大同時数（超えたら一番古いものを上書き）</summary>
	static constexpr int kMaxEmittedRings = 16;

	/// <summary>EmitRing で出した波1つ分。HLSL の EmittedRing と 1:1（32 バイト）</summary>
	struct EmittedRingForGPU {
		Vector2 center{};          // ワールド XZ
		float   emitTime = 0.0f;   // Params::time 基準
		float   amplitude = 0.0f;  // 0 なら未使用の枠
		float   wavelength = 1.0f;
		float   packetLength = 3.0f;
		float   maxRadius = 35.0f;
		float   padding = 0.0f;
	};

	/// <summary>PS b0。WaterSurface.PS.hlsl の WaterParams と 1:1（16 バイト境界に注意）</summary>
	struct Params {
		Vector4 waterColor{ 0.10f, 0.45f, 0.55f, 1.0f };   // 深い所で寄っていく水の色
		Vector3 absorption{ 3.0f, 1.2f, 0.8f };             // 吸収係数 [1/m]。赤ほど早く減る
		float   depth = 0.1f;                               // 水深 [m]
		Vector3 cameraPosition{};                           // 毎フレーム内部で設定
		float   waterHeight = 0.0f;                         // 水面の高さ（WaterReflection と揃える）
		Vector2 screenSize{};                               // 毎フレーム内部で設定
		float   fresnelF0 = 0.02f;                          // 水の垂直入射反射率
		float   reflectionIntensity = 1.0f;
		float   floorTiling = 0.5f;                         // 床テクスチャの繰り返し [回/m]
		float   ambient = 0.3f;                             // 床の環境光
		float   ior = 1.333f;                               // 屈折率（空気→水）
		float   skyIntensity = 1.0f;
		int     hasReflection = 0;                          // 毎フレーム内部で設定
		int     debugView = 0;                              // 0=合成 / 1=床のみ / 2=反射のみ / 3=フレネル / 4=法線
		float   padding[2]{};
		Matrix4x4 reflectionViewProj{};                     // 毎フレーム内部で設定（反射 RT を引く投影）
		Vector3 shadingEye{};                               // 毎フレーム内部で設定（フレネル・反射方向・屈折の視点）
		float   padding2 = 0.0f;
		// ----- さざ波（同心円）：中心からランダムな間隔で波の束が出て外へ広がる -----
		Vector2 rippleCenter{};                             // 波紋の中心（ワールド XZ）
		float   ringAmplitude = 0.04f;                      // 束の最大の高さ [m] 相当
		float   ringWavelength = 1.6f;                      // 最大の波長 [m]（束ごとに 0.5〜1.0 倍）
		float   ringSpeed = 0.8f;                           // 外向きの伝播速度 [m/s]
		float   ringFalloff = 40.0f;                        // 振幅が 1/e になる距離 [m]
		// ----- 揺らぎ（ノイズ2オクターブを別方向に流す） -----
		float   noiseAmplitude = 0.02f;                     // [m] 相当
		float   noiseScale = 0.8f;                          // [回/m]
		float   noiseSpeed = 0.25f;                         // [m/s]
		float   distortion = 0.03f;                         // 反射 RT の UV をずらす量
		float   time = 0.0f;                                // Update で内部加算
		float   ringInterval = 3.0f;                        // 束が出る平均間隔 [s]
		float   ringJitter = 0.6f;                          // 間隔のばらつき（0..1）。大きいほど出ない回も増える
		float   ringMinAmplitude = 0.2f;                    // 束の高さの下限（最大に対する比）。小さい波の混ざり具合
		float   ringPacketLength = 2.5f;                    // 1つの束の長さ（波長の数）
		float   ringMaxRadius = 30.0f;                      // 波紋が届く距離 [m]
		float   ambientRingScale = 1.0f;                    // ランダムな波（待機中の波）の振幅倍率。SetAmbientRingScale で補間
		float   padding3[3]{};
		EmittedRingForGPU emittedRings[kMaxEmittedRings]{}; // EmitRing / Burst で出した波
		// ----- 波のシミュレーション（RippleSimulation の高さマップ t6）。毎フレーム内部で設定 -----
		Vector2 simCenter{};                                // 範囲の中心（ワールド XZ）
		float   simSize = 40.0f;                            // 範囲の一辺 [m]
		float   simNormalScale = 1.0f;                      // 高さの傾きを法線に足す倍率
		float   simTexel = 1.0f / 512.0f;                   // 1 テクセルの UV 幅
		float   simMaxSlope = 0.0f;                         // シミュレーションの傾きの上限（0 で無し＝既定）。深いへこみで反射が空の一色になるのを防ぐ
		float   padding4[2]{};
		// ----- 水底の床の法線マップ（t7）と視差（ハイトマップ t8）。SetFloorMaps で有効になる -----
		float   floorParallaxDepth = 0.0f;                  // 凹凸の深さ（UV 1 あたり。深さ[m] ÷ テクスチャ1枚の長さ[m]）
		float   floorNormalStrength = 1.0f;                 // 法線マップの強さ
		int     floorUseNormalMap = 0;                      // 内部で設定
		int     floorUseParallax = 0;                       // 内部で設定
		float   floorParallaxMinLayers = 8.0f;              // 真上から見たときのレイマーチの段数
		float   floorParallaxMaxLayers = 24.0f;             // 浅い角度から見たときの段数
		float   floorNormalFlipY = 1.0f;                    // 法線マップの緑の向き（-1 で反転）
		float   padding5 = 0.0f;
		// ----- 大河モード（SetRiverMap で有効）。床を描かず、川のマップの水深で色と不透明度を決めて地形を透かす -----
		int     riverMode = 0;                              // 内部で設定
		float   riverDepthThreshold = 0.03f;                // これより浅い所は描かない [m]（岸の下・滝の縁の先）
		float   riverMaxDepth = 10.0f;                      // 川のマップの R=1 の水深 [m]。内部で設定
		float   riverOpacity = 0.6f;                        // 水の濁り [1/m]。大きいほど浅くても不透明
		Vector2 riverMapOrigin{};                           // (x_min, z_max)。内部で設定
		Vector2 riverMapInvSize{};                          // (1/(x_max-x_min), 1/(z_max-z_min))。内部で設定
		Vector4 riverShallowColor{ 0.30f, 0.55f, 0.45f, 1.0f }; // 浅い所の水の色
		Vector4 riverDeepColor{ 0.04f, 0.16f, 0.20f, 1.0f };    // 深い所の水の色
		float   riverDeepDepth = 6.0f;                      // この水深で深い色になりきる [m]
		float   riverMinCos = 0.15f;                        // 浅い角度で水の中を通る長さが伸びすぎないようにする下限
		float   riverShoreFade = 0.4f;                      // 水際で反射ごと消えていく幅 [m]
		float   reflectionRtWeight = 1.0f;                  // 反射 RT（映す物）の重み。0 で空だけ。カメラの高さでの足切りのフェードに使う
		// ----- 反射 RT の揺らぎ方 -----
		// 映る物までの想定距離 [m]。> 0 なら反射 RT も空と同じく「波で傾いた反射の向き」で引く
		// （その向きへこの距離だけ進んだ点の鏡像を投影する）。大きいほど揺れが空に近づく。0 で従来（UV を distortion だけずらす）
		float   reflectionDistance = 0.0f;
		// ----- 八角形の穴（SetOctagonHole で有効。16_StageStart.md §2 の HUB の床のリフト）。内側は描かない -----
		int     holeEnabled = 0;                            // 0 = 穴なし（既定）
		float   holeHalfWidth = 10.0f;                      // 正方形の半分の幅 [m]
		float   holeChamfer = 1.0f;                         // 角を落とす量 [m]
		Vector2 holeCenter{};                               // 穴の中心（ワールド XZ）
		// ----- 描く範囲を絞る（SetKeepCircle / SetClipMinZ）。ボス戦の足場の円・海の手前の端 -----
		Vector2 keepCenter{};                               // 円の中心（ワールド XZ）
		float   keepRadius = 0.0f;                          // > 0 ならこの半径の外は描かない
		float   clipMinZ = -1.0e9f;                         // ワールド Z がこれより手前は描かない
		float   padding7[2]{};

		/// <summary>調整できる見た目の値のキーと変数の一覧（JsonTuning::Load / Save に通す）。
		/// 毎フレーム内部で決める値・高さや範囲のように置き場所で決まる値は入れない</summary>
		/// <param name="v">JsonTuning::Reader か Writer</param>
		template <class Visitor>
		void Visit(Visitor& v) {
			v("waterColor", waterColor);
			v("absorption", absorption);
			v("depth", depth);
			v("fresnelF0", fresnelF0);
			v("reflectionIntensity", reflectionIntensity);
			v("floorTiling", floorTiling);
			v("ambient", ambient);
			v("ior", ior);
			v("skyIntensity", skyIntensity);
			v("ringAmplitude", ringAmplitude);
			v("ringWavelength", ringWavelength);
			v("ringSpeed", ringSpeed);
			v("ringFalloff", ringFalloff);
			v("noiseAmplitude", noiseAmplitude);
			v("noiseScale", noiseScale);
			v("noiseSpeed", noiseSpeed);
			v("distortion", distortion);
			v("ringInterval", ringInterval);
			v("ringJitter", ringJitter);
			v("ringMinAmplitude", ringMinAmplitude);
			v("ringPacketLength", ringPacketLength);
			v("ringMaxRadius", ringMaxRadius);
			v("simNormalScale", simNormalScale);
			v("simMaxSlope", simMaxSlope);
			v("floorNormalStrength", floorNormalStrength);
			v("floorParallaxMinLayers", floorParallaxMinLayers);
			v("floorParallaxMaxLayers", floorParallaxMaxLayers);
			v("reflectionDistance", reflectionDistance);
		}
	};

	/// <summary>川のマップとワールド座標の対応（RiverTerrain.json と同じ値）</summary>
	struct RiverMapInfo {
		float xMin = -1000.0f;
		float xMax = 1000.0f;
		float zMin = 900.0f;
		float zMax = 2600.0f;
		float maxDepth = 10.0f;
	};

	WaterSurface();
	~WaterSurface();

	/// <summary>波のシミュレーション・床と雲のダミーのテクスチャ・ルートシグネチャ・不透明の PSO・板・CB を作る</summary>
	/// <param name="dxCore">デバイスとコマンドリストの取得元</param>
	/// <param name="srvManager">波のシミュレーションの SRV/UAV を確保する先</param>
	/// <param name="object3DManager">シャドウ・フォグの CB / SRV の取得元</param>
	/// <param name="floorTexturePath">水底の床。空文字なら床を使わない（大河モード用。代わりのテクスチャで埋める）</param>
	void Initialize(DirectXCore* dxCore, SRVManager* srvManager, Object3DManager* object3DManager,
		const std::string& floorTexturePath);

	//==============================
	// 大河モード
	//==============================
	/// <summary>
	/// 大河モード用の PSO（乗算済み α のブレンド）を作る。重いのでシーン初期化で呼ぶ。
	/// タイトル・ボス戦は呼ばない（従来の不透明の PSO だけを使う）。
	/// </summary>
	void InitializeRiverMode();
	/// <summary>
	/// 川のマップ（R=水深 / maxDepth、GB=流れ）を挿して大河モードにする。
	/// テクスチャは GPU フェーズまで済ませておくこと。InitializeRiverMode の後に呼ぶ。
	/// </summary>
	/// <param name="riverMapPath">川のマップのパス（GPU 未完了なら大河モードにならない）</param>
	/// <param name="info">マップとワールド座標の対応</param>
	void SetRiverMap(const std::string& riverMapPath, const RiverMapInfo& info);
	/// <summary>大河モードか</summary>
	/// <returns>大河モードなら true</returns>
	bool IsRiverMode() const { return params_.riverMode != 0; }

	/// <summary>波の時間を進める（待機中の波の倍率の補間、連続発射もここで進む）</summary>
	/// <param name="deltaTime">経過時間 [秒]</param>
	void Update(float deltaTime);

	//==============================
	// 波の制御（演出から呼ぶ）
	//==============================
	/// <summary>
	/// ランダムに出る波（待機中の波）の振幅倍率を変える。1=既定、0=無し。
	/// blendSeconds > 0 なら現在値から滑らかに補間する。
	/// </summary>
	/// <param name="scale">振幅倍率（負なら 0）</param>
	/// <param name="blendSeconds">補間にかける時間 [秒]（0 以下で即座）</param>
	void SetAmbientRingScale(float scale, float blendSeconds = 0.0f);
	/// <summary>待機中の波の振幅倍率を返す</summary>
	/// <returns>今の倍率</returns>
	float GetAmbientRingScale() const { return params_.ambientRingScale; }

	/// <summary>
	/// 大きな波を1発出す。中心から外へ広がり、maxRadius に届くと消える。
	/// 速度と距離減衰は待機中の波と共通（Params::ringSpeed / ringFalloff）。
	/// </summary>
	/// <param name="center">波の中心（ワールド。Y は無視）</param>
	/// <param name="amplitude">高さ [m] 相当（待機中の波の ringAmplitude と同じ単位）</param>
	/// <param name="wavelength">波長 [m]</param>
	/// <param name="packetLength">束の長さ（波長の数）</param>
	/// <param name="maxRadius">届く距離 [m]</param>
	void EmitRing(const Vector3& center, float amplitude, float wavelength,
		float packetLength = 3.0f, float maxRadius = 35.0f);

	/// <summary>
	/// 大きな波を連続で出し始める（開始時に1発、その後 interval 秒ごと）。
	/// 間隔 ±20%・振幅 0.7〜1.0 倍・波長 0.8〜1.0 倍でばらつかせる。
	/// </summary>
	/// <param name="center">波の中心（ワールド。Y は無視）</param>
	/// <param name="interval">発射の間隔 [秒]（最小 0.1）</param>
	/// <param name="amplitude">高さ [m] 相当</param>
	/// <param name="wavelength">波長 [m]</param>
	void StartRingBurst(const Vector3& center, float interval, float amplitude, float wavelength);
	/// <summary>新しく出すのをやめる。出た波は外へ広がって自然に消える</summary>
	void StopRingBurst() { bursting_ = false; }
	/// <summary>連続発射中か</summary>
	/// <returns>発射中なら true</returns>
	bool IsRingBursting() const { return bursting_; }

	/// <summary>EmitRing で出した波のうち、まだ水面に残っている数</summary>
	/// <returns>束の後端が maxRadius を越えていない波の数</returns>
	int GetActiveEmittedRingCount() const;

	//==============================
	// 波のシミュレーション（RippleSimulation。数の上限なし・干渉する）
	//==============================
	/// <summary>
	/// その位置にガウス形のへこみを入れて波を立てる（マウスでなぞる等）。範囲は波紋の中心まわり simSize 四方。
	/// </summary>
	/// <param name="position">波源の位置（ワールド。XZ だけ使う）</param>
	/// <param name="radius">へこみの半径 [m]</param>
	/// <param name="strength">へこみの深さ [m] 相当（正でへこむ）</param>
	void AddRippleImpulse(const Vector3& position, float radius, float strength);
	/// <summary>シミュレーションを進める。シーンの Draw の最初（水面・反射を描く前）に呼ぶ</summary>
	void DispatchSimulation();
	/// <summary>波のシミュレーションを返す</summary>
	/// <returns>RippleSimulation</returns>
	RippleSimulation* GetRippleSimulation() const { return rippleSimulation_.get(); }

	/// <summary>
	/// 描画。シーン RT（本体 DSV）がバインド済みで、不透明物を描いた後に呼ぶ。
	/// reflection が nullptr / 未準備なら空の反射だけになる。
	/// </summary>
	/// <param name="camera">描画に使うカメラ（followCamera 時は真下を中心にする）</param>
	/// <param name="skyCubemapPath">空の cubemap のパス（PS t1）</param>
	/// <param name="reflection">反射（PS t0。nullptr 可）</param>
	void Draw(const Camera& camera, const std::string& skyCubemapPath, const WaterReflection* reflection);

	/// <summary>水面の調整値（書き換える時はコピーして SetParams で戻す）</summary>
	/// <returns>今の値</returns>
	const Params& GetParams() const { return params_; }
	/// <summary>水面の調整値をまとめて差し替える</summary>
	/// <param name="value">新しい値</param>
	void SetParams(const Params& value) { params_ = value; }
	/// <summary>水面の高さを設定する（WaterReflection と揃える）</summary>
	/// <param name="height">y [m]</param>
	void SetWaterHeight(float height) { params_.waterHeight = height; }
	/// <summary>水面の一辺の長さ [m]。followCamera 時はカメラの真下を中心にする</summary>
	/// <param name="size">一辺 [m]</param>
	void SetSize(float size) { size_ = size; }
	/// <summary>水面の中心をカメラの真下に付いていかせるか設定する</summary>
	/// <param name="follow">付いていかせるなら true</param>
	void SetFollowCamera(bool follow) { followCamera_ = follow; }
	/// <summary>followCamera でない時の水面の中心を設定する</summary>
	/// <param name="center">ワールド座標（Y は無視）</param>
	void SetCenter(const Vector3& center) { center_ = center; }
	/// <summary>
	/// 水底の床に法線マップとハイトマップ（視差）を足す。空文字ならその機能は使わない。
	/// 床のテクスチャ 1 枚の長さは Params::floorTiling（[回/m]）で合わせること。
	/// </summary>
	/// <param name="normalMapPath">床の法線マップのパス（PS t7。空なら使わない）</param>
	/// <param name="heightMapPath">床のハイトマップのパス（PS t8。空なら使わない）</param>
	/// <param name="parallaxDepth">凹凸の深さ（UV 1 あたり。深さ[m] ÷ テクスチャ1枚の長さ[m]）</param>
	void SetFloorMaps(const std::string& normalMapPath, const std::string& heightMapPath, float parallaxDepth);
	/// <summary>同心円のさざ波の中心（ワールド座標。Y は無視）</summary>
	/// <param name="center">ワールド座標</param>
	void SetRippleCenter(const Vector3& center) { params_.rippleCenter = { center.x, center.z }; }
	/// <summary>映り込む空に遠景の雲を重ねる（null で外す）。Skybox と同じ CloudLayer を渡すこと</summary>
	/// <param name="cloudLayer">遠景の雲（PS b7 / t5 / t9）</param>
	void SetCloudLayer(const CloudLayer* cloudLayer) { cloudLayer_ = cloudLayer; }

	/// <summary>
	/// 水面に八角形（正方形の角を落とした形）の穴を開ける。内側（SDF &lt; 0）のピクセルは描かない。
	/// 判定は max(|x|−H, |z|−H, (|x|+|z|−(2H−C))/√2) &lt; 0（x, z は中心からの距離）
	/// </summary>
	/// <param name="center">穴の中心（ワールド座標。Y は無視）</param>
	/// <param name="halfWidth">正方形の半分の幅 H [m]</param>
	/// <param name="chamfer">角を落とす量 C [m]</param>
	void SetOctagonHole(const Vector3& center, float halfWidth, float chamfer);
	/// <summary>八角形の穴を消す</summary>
	void ClearHole() { params_.holeEnabled = 0; }
	/// <summary>円（中心 XZ・半径）の中だけ描く。radius &lt;= 0 で無効</summary>
	/// <param name="center">円の中心（ワールド。Y は無視）</param>
	/// <param name="radius">半径 [m]</param>
	void SetKeepCircle(const Vector3& center, float radius) { params_.keepCenter = { center.x, center.z }; params_.keepRadius = radius; }
	/// <summary>ワールド Z がこれより手前（小さい）所は描かない（海岸より陸側に水を張らない）</summary>
	/// <param name="minZ">ワールド Z [m]</param>
	void SetClipMinZ(float minZ) { params_.clipMinZ = minZ; }
	/// <summary>八角形の穴が開いているか</summary>
	/// <returns>開いていれば true</returns>
	bool HasHole() const { return params_.holeEnabled != 0; }

	/// <summary>水面の調整値・波の発射・大河モードの確認の ImGui（Debug だけ）</summary>
	void OnImGui();

private:
	struct TransformForGPU {
		Matrix4x4 WVP;
		Matrix4x4 World;
	};

	/// <summary>
	/// ルートシグネチャを作る。[0]=VS b0 変換 / [1]=PS b0 Params / [2]=PS b1 平行光源 / [3]=t0 反射 RT / [4]=t1 空の cubemap /
	/// [5]=t4 床 / [6]=b5 シャドウ定数 / [7]=t3 シャドウマップ / [8]=b6 フォグ / [9]=b7 雲 / [10]=t5 雲のノイズ /
	/// [11]=t6 波の高さ / [12]=t7 床の法線 / [13]=t8 床のハイト / [14]=t9 雲のもこもこ / [15]=t10 川のマップ（テクスチャはすべて PS）。
	/// s0=ラップ / s1=シャドウ比較 / s2=シャドウ生深度 / s3=反射 RT（クランプ）/ s4=雲のノイズ（異方性）
	/// </summary>
	void CreateRootSignature();
	/// <summary>水面の PSO を作る（sRGB の RT）</summary>
	/// <param name="premultipliedAlpha">true なら大河モード用（乗算済み α のブレンド）</param>
	/// <returns>作った PSO</returns>
	Microsoft::WRL::ComPtr<ID3D12PipelineState> CreatePipelineState(bool premultipliedAlpha);
	/// <summary>XZ 平面の単位正方形（TriangleStrip の 4 頂点）の頂点バッファを作る</summary>
	void CreateVertexBuffer();

	DirectXCore* dxCore_ = nullptr;
	Object3DManager* object3DManager_ = nullptr;
	std::string floorTexturePath_;
	std::string floorNormalMapPath_;
	std::string floorHeightMapPath_;
	std::unique_ptr<RippleSimulation> rippleSimulation_;

	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> riverPipelineState_; // InitializeRiverMode で作る
	std::string riverMapPath_;

	Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer_;
	D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};

	Microsoft::WRL::ComPtr<ID3D12Resource> transformResource_;
	TransformForGPU* transformData_ = nullptr;
	Microsoft::WRL::ComPtr<ID3D12Resource> paramsResource_;
	Params* paramsData_ = nullptr;
	// 雲を使わないときに b7 へ挿す enabled=0 の CB
	Microsoft::WRL::ComPtr<ID3D12Resource> disabledCloudResource_;
	const CloudLayer* cloudLayer_ = nullptr;

	/// <summary>0..1 の乱数（演出用。再現性は不要なので簡易な LCG）</summary>
	/// <returns>0 以上 1 未満の乱数</returns>
	float NextRandom01();

	Params params_;
	Vector3 center_{};
	float size_ = 400.0f;
	bool followCamera_ = true;

	// 待機中の波の倍率の補間
	float ambientFrom_ = 1.0f;
	float ambientTo_ = 1.0f;
	float ambientBlendElapsed_ = 0.0f;
	float ambientBlendDuration_ = 0.0f;

	// EmitRing のリングバッファ（次に書く枠＝一番古い枠）
	int nextRingSlot_ = 0;

	// 連続発射
	bool bursting_ = false;
	Vector3 burstCenter_{};
	float burstInterval_ = 1.0f;
	float burstAmplitude_ = 0.1f;
	float burstWavelength_ = 2.5f;
	float burstTimer_ = 0.0f;   // 次の発射までの残り秒
	uint32_t randomState_ = 0x2545F491u;

	// ImGui の確認用
	float debugEmitAmplitude_ = 0.12f;
	float debugEmitWavelength_ = 2.5f;
	float debugBurstInterval_ = 1.2f;
	float debugAmbientTarget_ = 1.0f;
	float debugAmbientBlend_ = 1.0f;
};

} // namespace ArcanaEngine
