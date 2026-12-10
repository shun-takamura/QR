#pragma once
#include "Vector3.h"
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace ArcanaEngine {
class DirectXCore;
class SRVManager;
class Object3DManager;
class Object3DInstance;
class Camera;
class JsonValue;
} // namespace ArcanaEngine

class EtherVesselGlass;
class EtherStrands;
class EtherPillarFlow;

/// <summary>
/// エーテルの器の全部（19_GameOverAndDifficulty.md §4、G6）。
///   - G4 のモデル 5 部品（EtherVesselGeometry.json の parts。Swing は球と一緒に Z 軸まわりに回す）
///   - G5 のガラスの球と中のエーテル（EtherVesselGlass）
///   - 天へ昇る糸（EtherStrands を使い回す）と昇る粒（PlayerEtherAscend を球の大きさに合わせて流す）＝死んで使った分（§4.5）
///   - 支柱の溝の光（EtherPillarFlow）＝泉との行き来
/// 難易度は 0..1（文字盤の I が 0、IX が 1）で受け、針の傾きと光の強さに変える。数字はどこにも出さない（§3）。
/// 調整値は GameOver.json の "vessel"。
/// </summary>
class EtherVessel {
public:
	EtherVessel();
	/// <summary>昇る粒のエフェクトを止める</summary>
	~EtherVessel();

	/// <summary>器のモデル・ガラスとエーテル・昇る糸・支柱の光を用意する</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	void Initialize(ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager, ArcanaEngine::Object3DManager* object3DManager);
	/// <summary>昇る粒のエフェクトを止める</summary>
	void Finalize();

	/// <summary>器の原点（土台の脚の下）を設定し、部品・ガラス・支柱の光へ伝える</summary>
	/// <param name="origin">ワールド位置</param>
	void SetOrigin(const ArcanaEngine::Vector3& origin);
	/// <summary>器の原点（土台の脚の下）を返す</summary>
	/// <returns>ワールド位置</returns>
	const ArcanaEngine::Vector3& GetOrigin() const { return origin_; }

	/// <summary>液体の量を設定する</summary>
	/// <param name="fill">体積の割合 0〜1</param>
	/// <param name="immediate">true ならすぐ、false なら少し遅れて寄る</param>
	void SetFill(float fill, bool immediate);
	/// <summary>難易度を針の傾きと光の強さに変える</summary>
	/// <param name="difficulty01">難易度 0〜1（I が 0、IX が 1）</param>
	/// <param name="immediate">false なら針が「カチッ」と動き、光はゆっくり寄る</param>
	void SetDifficulty01(float difficulty01, bool immediate);
	/// <summary>光の強さに掛ける倍率を設定する（もう一度を選んだとき）</summary>
	/// <param name="boost">倍率（1 で難易度のまま）</param>
	void SetGlowBoost(float boost);
	/// <summary>球から天へ糸と粒を昇らせ続ける（出している途中なら何もしない）</summary>
	/// <param name="rateScale">糸の本数の倍率</param>
	void BeginRelease(float rateScale = 1.0f);
	/// <summary>出している間の糸の本数の倍率を設定する（液面の下がる速さに合わせて毎フレーム変える）</summary>
	/// <param name="rateScale">糸の本数の倍率</param>
	void SetReleaseRate(float rateScale) { releaseRateScale_ = rateScale; }
	/// <summary>粒だけ先に止める（粒は寿命が長いので、液面が止まる少し前に止めると一緒に消える）</summary>
	void StopReleaseParticles() { StopEffects(); }
	/// <summary>糸と粒を昇らせるのをやめる</summary>
	void StopRelease();
	/// <summary>液面に波を立てる</summary>
	/// <param name="strength">波の強さ</param>
	void Splash(float strength);

	/// <summary>支柱の溝の光を返す</summary>
	/// <returns>支柱の溝の光。Initialize 前は nullptr</returns>
	EtherPillarFlow* GetPillarFlow() const { return pillarFlow_.get(); }
	/// <summary>ガラスの球の中心を返す</summary>
	/// <returns>ワールド位置（ガラスが無ければ器の原点）</returns>
	ArcanaEngine::Vector3 GetSphereCenter() const;
	/// <summary>今の針の先を返す（賭ける画面の数値の札を針に付けるのに使う）</summary>
	/// <returns>ワールド位置</returns>
	ArcanaEngine::Vector3 GetPointerTipWorld() const;
	/// <summary>針が今指している所を返す（動いている途中・行き過ぎも含む）</summary>
	/// <returns>I が 0、IX が 1（0〜1 の外へ出ることがある）</returns>
	float GetNeedle01() const;
	/// <summary>エーテルの色を返す</summary>
	/// <returns>RGB 0〜1</returns>
	const ArcanaEngine::Vector3& GetEtherColor() const { return etherColor_; }

	/// <summary>針（少し行き過ぎて戻る）・光・ガラス・糸・支柱の光を進める</summary>
	/// <param name="deltaTime">経過 [秒]</param>
	void Update(float deltaTime);
	/// <summary>液面の波のシミュレーションを進める。シーンの Draw の最初に呼ぶ</summary>
	void DispatchSimulation();
	/// <summary>器のモデル（不透明）を描く。Object3D の DrawSetting・ライトは呼ぶ側</summary>
	/// <param name="dxCore">DirectX の中核</param>
	void DrawOpaque(ArcanaEngine::DirectXCore* dxCore);
	/// <summary>不透明物の後に、ガラスの球 → 支柱の光 → 糸の順に描く（ルートシグネチャを替える）</summary>
	/// <param name="camera">描画に使うカメラ（nullptr なら何もしない）</param>
	/// <param name="environmentCubemapPath">映り込みに使う環境マップのパス</param>
	void DrawTransparent(ArcanaEngine::Camera* camera, const std::string& environmentCubemapPath);
	/// <summary>発光パスでガラスの球・支柱の光・糸を描く</summary>
	/// <param name="camera">描画に使うカメラ（nullptr なら何もしない）</param>
	/// <param name="environmentCubemapPath">映り込みに使う環境マップのパス</param>
	void DrawBloom(ArcanaEngine::Camera* camera, const std::string& environmentCubemapPath);

	/// <summary>調整値（GameOver.json の "vessel"）を読む</summary>
	/// <param name="node">読み込み元の JSON ノード</param>
	void LoadTuning(const ArcanaEngine::JsonValue& node);
	/// <summary>調整値を JSON へ書く</summary>
	/// <param name="node">書き込み先の JSON ノード</param>
	void SaveTuning(ArcanaEngine::JsonValue& node) const;
	/// <summary>ガラスの調整値を EtherVesselGlass.json（G5）に別に保存する</summary>
	void SaveGlassTuning() const;
	/// <summary>調整値の ImGui を表示する</summary>
	void OnImGui();

private:
	/// <summary>EtherVesselGeometry.json の parts から器のモデル 5 部品を作る（読めなければ何もしない）</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	void LoadGeometry(ArcanaEngine::Object3DManager* object3DManager);
	/// <summary>液面のすぐ下から天へ昇る糸を 1 本出し、液面に小さな波紋を立てる</summary>
	void EmitStrand();
	/// <summary>昇る粒のエフェクトを止める</summary>
	void StopEffects();

	ArcanaEngine::DirectXCore* dxCore_ = nullptr;
	std::unique_ptr<EtherVesselGlass> glass_;
	std::unique_ptr<EtherStrands> strands_;
	std::unique_ptr<EtherPillarFlow> pillarFlow_;
	struct Part {
		std::unique_ptr<ArcanaEngine::Object3DInstance> object;
		ArcanaEngine::Vector3 position;   // 器の原点から
	};
	std::vector<Part> parts_;
	ArcanaEngine::Object3DInstance* swing_ = nullptr;
	ArcanaEngine::Vector3 origin_{};
	float iDegrees_ = 45.0f;   // 文字盤の I（と IX）の真上からの角度。EtherVesselGeometry.json の dial.iDegrees
	float pointerTipDistance_ = 0.5643f;   // 球の中心から針の先まで。swing.pointerTipDistance

	// 針（傾き）と光
	float difficulty01_ = 0.5f;
	float tiltFromDeg_ = 0.0f;
	float tiltToDeg_ = 0.0f;
	float tickTimer_ = -1.0f;
	float glowFrom01_ = 0.5f;
	float glowTo01_ = 0.5f;
	float glowTimer_ = -1.0f;

	// 天へ昇る
	bool releasing_ = false;
	float releaseRateScale_ = 1.0f;
	float strandAccum_ = 0.0f;   // 出す本数の端数（倍率が毎フレーム変わるので、間隔ではなく本数を貯める）
	uint64_t ascendHandle_ = 0;
	std::mt19937 random_{ 20261024u };

	// 調整値
	ArcanaEngine::Vector3 etherColor_{ 0.0f, 0.641f, 1.0f };   // §4.3（2026-10-24 G5 の実機で決定）
	float tickSeconds_ = 0.8f;           // 針が新しい難易度へ動く秒
	float tickBack_ = 2.0f;              // 行き過ぎの強さ（ease-out-back の係数。0 で行き過ぎなし。1.7 で約 10%）
	float glowFadeSeconds_ = 1.0f;       // 光が新しい難易度の強さへ寄る秒
	float strandRate_ = 30.0f;           // 糸の本数 [本/s]（rateScale 1 のとき）
	float strandScale_ = 0.2f;           // 糸の大きさ（体の大きさ 1 の糸に掛ける）
	float strandSpread_ = 0.75f;         // 糸の根元を散らす半径（その高さの球の断面の半径に対して）
	float strandDepth_ = 0.1f;           // 糸の根元を液面からどれだけ下まで散らすか（球の半径に対して）
	float strandRippleStrength_ = 0.0008f; // 糸が出るたびに液面に立てる波紋（0 で無し）
	float strandRippleRadius_ = 0.015f;  // [m]
	float ascendRadiusScale_ = 0.45f;    // 昇る粒の散らばり（球の半径に対して）
	float ascendSizeScale_ = 0.4f;       // 昇る粒の大きさの倍率
	float ascendLifeScale_ = 0.5f;       // 昇る粒の寿命の倍率（液面が止まったら粒も消えるように短く）
};
