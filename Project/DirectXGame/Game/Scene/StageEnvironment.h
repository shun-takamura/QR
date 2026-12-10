#pragma once
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ArcanaEngine {
class Skybox;
class JsonValue;
class Object3DManager;
class CloudLayer;
class CloudRaymarcher;
class DirectXCore;
class SRVManager;
class Camera;
class RenderTexture;
} // namespace ArcanaEngine

/// <summary>
/// ステージを時間で区切った「環境セクション」1件分の定義。
/// 空・平行光源・フォグをまとめて持ち、道中の経過秒に応じて切り替わる。
/// fog* は Phase B（距離フォグのシェーダ実装）で使う。今は保持と補間のみでシェーダ未接続。
/// </summary>
struct StageSection {
	std::string name = "Section";
	float       startSec = 0.0f;   // このセクションが始まるステージ経過秒
	float       blendSec = 3.0f;   // 「このセクションの開始境界」を跨ぐのにかける秒

	std::string skyboxPath;        // 空文字なら Cubemap は切り替えず前のセクションを引き継ぐ
	// 映り込み（IBL）専用の Cubemap。空文字なら前のセクションを引き継ぐ（空を替えたセクションでは空と同じ）。
	// 背景の空は水平線より下も濃い青なので、雲の上では下を雲の白にした IBL を使う（2026-10-19。gen_title_sky.py --ibl --ground）
	std::string iblPath;
	ArcanaEngine::Vector4     skyboxTint{ 1.0f, 1.0f, 1.0f, 1.0f };

	ArcanaEngine::Vector3 lightDir{ 0.3f, -1.0f, 0.4f };
	ArcanaEngine::Vector4 lightColor{ 1.0f, 1.0f, 1.0f, 1.0f };
	float   lightIntensity = 1.0f;

	ArcanaEngine::Vector4 fogColor{ 0.5f, 0.6f, 0.7f, 1.0f };
	float   fogNear = 50.0f;
	float   fogFar = 800.0f;
	float   fogDensity = 1.0f;
};

/// <summary>セクション間を補間した「今フレームの環境値」。</summary>
struct StageEnvValues {
	ArcanaEngine::Vector4 skyTint{ 1.0f, 1.0f, 1.0f, 1.0f };
	ArcanaEngine::Vector3 lightDir{ 0.3f, -1.0f, 0.4f };
	ArcanaEngine::Vector4 lightColor{ 1.0f, 1.0f, 1.0f, 1.0f };
	float   lightIntensity = 1.0f;
	ArcanaEngine::Vector4 fogColor{ 0.5f, 0.6f, 0.7f, 1.0f };
	float   fogNear = 50.0f;
	float   fogFar = 800.0f;
	float   fogDensity = 1.0f;
};

/// <summary>
/// 道中（Rail フェーズ）の環境演出を時間で駆動するパート。
/// RailStagePart / BossStagePart と同じ切り出し方だが、必要なのは Skybox と
/// LightManager シングルトンだけなので host インターフェースは持たない。
///
/// 補間方針: セクション間を丸ごと lerp すると常に中間色になりセクションの個性が消えるため、
/// 「境界の前後 blendSec/2 の窓の中だけ遷移し、外側は素の値を維持する」方式を採る。
/// Skybox の BlendTo も同じ窓の先頭で同じ尺で発火させるので、空・光・フォグの足並みが揃う。
///
/// セクションが 1 件も無い場合は何も適用しない（＝従来どおりの挙動）。
/// </summary>
class StageEnvironment {
public:
	/// <summary>差し替え先と通知先を受け取り、適用済みの状態を消す</summary>
	/// <param name="skybox">着色/Cubemap 差し替え先。</param>
	/// <param name="object3DManager">距離フォグ（b6）の供給先。null 可。</param>
	/// <param name="onCubemapChanged">
	/// Cubemap が切り替わった時に呼ばれる。環境マップ（Object3DManager::SetEnvironmentTexture）を
	/// 追従させるために使う。不要なら空で良い。
	/// </param>
	void Initialize(ArcanaEngine::Skybox* skybox, ArcanaEngine::Object3DManager* object3DManager,
		std::function<void(const std::string&)> onCubemapChanged = {});

	/// <summary>
	/// 遠景の雲（タイトルと同じ CloudLayer）を作り、Skybox と Object3DManager に挿す。
	/// Initialize の後・Reset の前に呼ぶ（Reset でセクションの光の向き＝太陽の向きが入る）。
	/// </summary>
	/// <param name="dxCore">DirectX の基盤</param>
	void InitializeClouds(ArcanaEngine::DirectXCore* dxCore);

	/// <summary>
	/// 雲海のレイマーチ（9_CloudRendering フェーズ3）を作る。
	/// パラメータは LoadFromJson（root["raymarchClouds"]）で先に読んだ値を使う
	/// </summary>
	/// <param name="dxCore">DirectX の基盤</param>
	/// <param name="srvManager">SRV の管理</param>
	/// <param name="screenWidth">描画解像度の幅 [px]</param>
	/// <param name="screenHeight">描画解像度の高さ [px]</param>
	/// <param name="shaftPath">降下の線（縦穴の中心。レールから拾う）</param>
	void InitializeRaymarchClouds(ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager,
		uint32_t screenWidth, uint32_t screenHeight, const std::vector<ArcanaEngine::Vector3>& shaftPath);

	/// <summary>雲のスクロールを進める（雲海は自機の進む向きと逆へ流し、降下の前に止める）。フェーズに関係なく毎フレーム、Skybox の Update の前に呼ぶ</summary>
	/// <param name="deltaTime">経過時間 [秒]</param>
	/// <param name="eyePosition">視点のワールド位置</param>
	void UpdateClouds(float deltaTime, const ArcanaEngine::Vector3& eyePosition);

	/// <summary>
	/// 雲海を描いてシーンに重ねる。不透明物・水面の後、Primitive の前。
	/// 雲を抜けきった後（raymarchOff_.sec）は fadeSec で薄くしてからパスごと止める（11 番 §1 空・雲）
	/// </summary>
	/// <param name="camera">描画に使うカメラ</param>
	/// <param name="sceneTarget">重ねる先のシーンの RT</param>
	void DrawRaymarchClouds(const ArcanaEngine::Camera& camera, ArcanaEngine::RenderTexture* sceneTarget);

	/// <summary>雲海（InitializeRaymarchClouds 前でも JSON の値は持つ）。L5 は GetParams().opacity / enabled で消す</summary>
	/// <returns>雲海（まだ作っていなければ nullptr）</returns>
	ArcanaEngine::CloudRaymarcher* GetCloudRaymarcher() { return raymarcher_.get(); }

	/// <summary>
	/// 画面の水滴の濡れ具合の目標（雲の縦穴。13_RiverWater.md §9.9）。視点が雲の層（下面〜最高点）の中にいる間 1、
	/// 層の上下の端の kCloudDropletEdge [m] で 0→1
	/// </summary>
	/// <param name="eyePosition">視点のワールド位置</param>
	/// <returns>濡れ具合の目標（0〜1。雲が無効・薄い時は 0）</returns>
	float GetCloudDropletTarget(const ArcanaEngine::Vector3& eyePosition) const;

	/// <summary>Object3DManager はシーンをまたいで生きるので、雲を外して返す</summary>
	void Finalize();

	/// <summary>unique_ptr<CloudLayer> を前方宣言のまま持つので、生成は .cpp 側で定義する</summary>
	StageEnvironment();
	/// <summary>unique_ptr<CloudLayer> を前方宣言のまま持つので、破棄は .cpp 側で定義する</summary>
	~StageEnvironment();

	/// <summary>
	/// Rail フェーズ中に毎フレーム呼ぶ。区間の値が変わった時（切り替えの補間中・区間の値の編集）だけ
	/// ライト・フォグ・空の着色に書き込む。区間の途中で外から変えた値は、次の切り替えまでそのまま残る。
	/// </summary>
	/// <param name="stageSec">ステージ経過秒（RailStagePart::GetStageSeconds()）。</param>
	/// <param name="applyTint">
	/// false なら Skybox の着色だけ適用しない（必殺技の暗転 FadeColor と喧嘩させないため）。
	/// ライト/フォグ値の更新は続ける。
	/// </param>
	void Update(float stageSec, bool applyTint);

	/// <summary>
	/// 補間状態を捨てて stageSec の値を即時適用する（Seek / シーン開始時）。
	/// クロスフェードを挟むと巻き戻しでの色確認にならないので Cubemap も即差し替える。
	/// </summary>
	/// <param name="stageSec">ステージ経過秒</param>
	void Reset(float stageSec);
	/// <summary>今のセクションの IBL</summary>
	/// <returns>IBL のパス（空なら空と同じ。セクションが無ければ空文字）</returns>
	const std::string& GetCurrentIblPath() const { return iblPath_; }

	/// <summary>セクションが 1 件でもあるか</summary>
	/// <returns>あれば true（無ければ何も適用しない）</returns>
	bool HasSections() const { return !sections_.empty(); }
	/// <summary>遠景の雲。大河の水面に映る空へ重ねるのに使う</summary>
	/// <returns>遠景の雲（InitializeClouds 前は null）</returns>
	const ArcanaEngine::CloudLayer* GetCloudLayer() const { return cloudLayer_.get(); }
	/// <summary>今フレームの補間済みの環境値</summary>
	/// <returns>今の環境値</returns>
	const StageEnvValues& GetCurrent() const { return current_; }
	/// <summary>必殺技の暗転から復帰する時の目標色（＝今のセクションの着色）。</summary>
	/// <returns>空の着色</returns>
	const ArcanaEngine::Vector4& GetCurrentTint() const { return current_.skyTint; }

	/// <summary>セクションの一覧と、雲の流れ・雲海を消す時刻の調整 UI</summary>
	/// <param name="changed">値を書き換えたら true にする（呼ぶ側が保存する）</param>
	/// <param name="seekTo">"Jump" ボタンでその秒へシークするためのコールバック。</param>
	void OnImGuiTuning(bool& changed, const std::function<void(float)>& seekTo);
	/// <summary>遠景の雲のパラメータ（ステージの Save で root["cloudLayer"] に保存される）</summary>
	/// <param name="changed">Save を押したら true にする（呼ぶ側が保存する）</param>
	void OnImGuiClouds(bool& changed);
	/// <summary>雲海のパラメータ（ステージの Save で root["raymarchClouds"] に保存される）</summary>
	void OnImGuiRaymarchClouds();

	/// <summary>
	/// 雲海を流す向き（XZ。自機の進む向き＝レール t=0 の進行方向）。雲はこの逆へ cloudFlow の速さで流れる。
	/// レールは雲の上ではほとんど進まないので、流さないと止まって見える（2026-10-19 ユーザー）
	/// </summary>
	/// <param name="forwardXZ">自機の進む向き（XZ。正規化する。長さがほぼ 0 なら今の向きのまま）</param>
	void SetCloudFlowDirection(ArcanaEngine::Vector2 forwardXZ);

	/// <summary>セクション（root["sections"]）・雲の流れ・雲海とそれを消す時刻を読む</summary>
	/// <param name="root">ステージのチューニング JSON のルート</param>
	void LoadFromJson(const ArcanaEngine::JsonValue& root);
	/// <summary>セクション・雲の流れ・雲海とそれを消す時刻を書く</summary>
	/// <param name="root">書き込み先のルート</param>
	void SaveToJson(ArcanaEngine::JsonValue& root) const;
	/// <summary>StagePlay.json の環境の欄のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);

private:
	// OnImGuiTuning の中身
	/// <summary>今の状態・セクションの追加と削除・一覧（Jump でその秒へ）</summary>
	/// <param name="changed">値を書き換えたら true にする</param>
	/// <param name="seekTo">"Jump" ボタンでその秒へシークするためのコールバック</param>
	void DrawSectionList(bool& changed, const std::function<void(float)>& seekTo);
	/// <summary>選んだセクションの名前・始まる秒・切り替えの秒（始まる秒を変えたら並べ直す）</summary>
	/// <param name="s">選んだセクション</param>
	/// <param name="changed">値を書き換えたら true にする</param>
	void DrawSectionTiming(StageSection& s, bool& changed);
	/// <summary>選んだセクションの空（Cubemap・IBL・着色）</summary>
	/// <param name="s">選んだセクション</param>
	/// <param name="changed">値を書き換えたら true にする</param>
	void DrawSectionSky(StageSection& s, bool& changed);
	/// <summary>選んだセクションの平行光源とフォグ</summary>
	/// <param name="s">選んだセクション</param>
	/// <param name="changed">値を書き換えたら true にする</param>
	void DrawSectionLightAndFog(StageSection& s, bool& changed);
	/// <summary>stageSec が属するセクション番号（startSec <= stageSec の最後のもの）</summary>
	/// <param name="stageSec">ステージ経過秒</param>
	/// <returns>セクション番号。空なら -1</returns>
	int  FindSectionIndex(float stageSec) const;
	/// <summary>「Cubemap としてどのセクションを採用すべきか」= 遷移窓の先頭を跨いだ時点で次へ進む</summary>
	/// <param name="stageSec">ステージ経過秒</param>
	/// <returns>セクション番号。空なら -1</returns>
	int  FindSkyIndex(float stageSec) const;
	/// <summary>遷移窓を考慮した補間値を求める</summary>
	/// <param name="stageSec">ステージ経過秒</param>
	/// <param name="out">補間値の書き込み先（セクションが無ければ変えない）</param>
	void Evaluate(float stageSec, StageEnvValues& out) const;
	/// <summary>index から遡って最初に見つかる非空の skyboxPath（空セクションは前を引き継ぐ）</summary>
	/// <param name="index">セクション番号</param>
	/// <returns>Cubemap のパス。見つからなければ nullptr</returns>
	const std::string* ResolveCubemapPath(int index) const;
	/// <summary>index から遡って最初に見つかる iblPath。先に空を替えたセクションに当たったらその空</summary>
	/// <param name="index">セクション番号</param>
	/// <returns>IBL のパス（見つからなければ今の Skybox の Cubemap）</returns>
	std::string ResolveIblPath(int index) const;
	/// <summary>IBL を index のセクションのものにする（変わったら onCubemapChanged を呼ぶ）</summary>
	/// <param name="index">セクション番号</param>
	/// <param name="force">true なら同じでも貼り直す</param>
	void ApplyIbl(int index, bool force);
	/// <summary>環境値を空の着色・平行光源・距離フォグ・雲の太陽の向きへ書き込む</summary>
	/// <param name="v">書き込む環境値</param>
	/// <param name="applyTint">false なら Skybox の着色だけ書かない</param>
	void ApplyValues(const StageEnvValues& v, bool applyTint);
	/// <summary>遠景の雲の器を作る（まだ無い時だけ。高さはステージの既定値）。GPU の準備は InitializeClouds</summary>
	void CreateCloudLayer();

	ArcanaEngine::Skybox* skybox_ = nullptr;
	ArcanaEngine::Object3DManager* object3DManager_ = nullptr;
	std::function<void(const std::string&)> onCubemapChanged_;
	std::unique_ptr<ArcanaEngine::CloudLayer> cloudLayer_;
	std::unique_ptr<ArcanaEngine::CloudRaymarcher> raymarcher_;

	// 雲の流れ（root["cloudFlow"]）。ステージの fadeStartSec〜fadeEndSec で 0 へ（縦穴の降下の前に止める）
	struct CloudFlow {
		float speed = 60.0f;          // [m/s]
		float fadeStartSec = 40.0f;
		float fadeEndSec = 48.0f;
	} cloudFlow_;
	ArcanaEngine::Vector2 cloudFlowForward_{ 0.0f, 1.0f };

	// 雲海を消す時刻（root["raymarchCloudsOff"]）。雲を抜けきった後の敵なしの区間で、雲はカメラの上か後ろにある。
	// レールの時刻だけで決めるので、シークで巻き戻せば戻る
	struct RaymarchOff {
		float sec = 70.0f;
		float fadeSec = 0.5f;
	} raymarchOff_;
	/// <summary>stageSec_ での雲海の濃さの倍率</summary>
	/// <returns>1 = そのまま、0 = 描かない</returns>
	float RaymarchVisibility() const;
	float stageSec_ = 0.0f;   // Update / Reset で受け取った今のステージ秒（雲の流れの強さ）

	std::vector<StageSection> sections_;
	int            skyIndex_ = -1;   // 今 Skybox に載っているセクション（BlendTo の再発火防止）
	std::string    iblPath_;          // 今の環境マップ（IBL）
	StageEnvValues current_{};

	int selected_ = -1;   // ImGui 一覧の選択行
};
