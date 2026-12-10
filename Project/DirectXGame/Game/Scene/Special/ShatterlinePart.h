#pragma once
#include "Effect/EffectManager.h"  // EffectHandle
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ArcanaEngine {
class Camera;
class DirectXCore;
class EffectPrimitiveRenderer;
class IImGuiEditable;
class JsonValue;
class ScreenShardRenderer;
class SRVManager;
} // namespace ArcanaEngine

class ISpecialMoveHost;
struct ID3D12GraphicsCommandList;

/// <summary>
/// 必殺技 Shatterline（線・瞬間・最高単発火力型。設計書 disruptor_spec）。
/// 画面中央を支点に角度だけで決まる線を引き、線上の敵を即死（ボスは固定ダメージ）させて、
/// 反転した世界がガラスのように割れて戻る。段取りは Charge → Slash → Collapse → Recover。
/// 実時間（UI の dt）で進む。World はこの技が止める／戻す。
/// </summary>
class ShatterlinePart {
public:
	ShatterlinePart();
	~ShatterlinePart();

	/// <summary>シーンへの窓口とカメラを受け取る</summary>
	/// <param name="host">シーンへの窓口</param>
	/// <param name="camera">演出で動かすカメラ</param>
	void Initialize(ISpecialMoveHost* host, ArcanaEngine::Camera* camera);
	/// <summary>破片レンダラの GPU リソースを作る（シーンの後回しの初期化から呼ぶ）</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	void InitializeRenderer(ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager);
	/// <summary>再生中のエフェクトを止め、描画物と破片レンダラを解放する</summary>
	void Finalize();

	/// <summary>技を発動して Charge へ入る</summary>
	void Begin();
	/// <summary>発動中の毎フレームの更新。フェーズを進め、照準・ビーム・崩壊を動かす</summary>
	/// <param name="firePressed">射撃ボタンを押したフレームなら true（線の角度を確定する）</param>
	/// <param name="realDt">実時間の経過 [秒]</param>
	/// <returns>技が終わったら true</returns>
	bool Update(bool firePressed, float realDt);
	/// <summary>演出中のカメラを書く（シーンの通常カメラが書いた後に上書きする）</summary>
	/// <param name="realDt">実時間の経過 [秒]</param>
	void ApplyCamera(float realDt);
	/// <summary>終了・中断（シーンの EndSpecialMove から）。色反転や再生中のエフェクトも止める</summary>
	void Reset();
	/// <summary>遅延削除の待ち行列を進める（技が終わった後も毎フレーム呼ぶ）</summary>
	void UpdateTrash();

	/// <summary>自機のアニメの段（PlayerAnimPart の shatterlineCharge / Slash / Recover へ渡す）</summary>
	enum class PoseStage { kNone, kCharge, kSlash, kRecover };
	/// <summary>今の段を返す（崩壊の間も Slash）</summary>
	/// <returns>段（発動していなければ None）</returns>
	PoseStage GetPoseStage() const;
	/// <summary>狙っている間か（チャージ中で、まだ線を決めていない）。ボス戦ではこの間だけ左スティックでカメラを回す</summary>
	/// <returns>狙っている間なら true</returns>
	bool IsAiming() const { return phase_ == Phase::kCharge && !aimConfirmed_; }

	/// <summary>シーンの描画パスの中で、崩壊の元絵のキャプチャと断裂線を描く</summary>
	/// <param name="commandList">描画先のコマンドリスト</param>
	void DrawScene(ID3D12GraphicsCommandList* commandList);
	/// <summary>ポストエフェクトの後に反転したガラスの破片を描く（シーンの中で描くと色反転が二重にかかる）</summary>
	void DrawShards();
	/// <summary>割り方（Voronoi セル）の境界線のプレビューを描く（Debug）</summary>
	void DrawDebug();
	/// <summary>切断した敵の赤熱（溶接線・切り口）を発光 RT に描く（シーンの DrawBloomSources から呼ぶ）</summary>
	/// <param name="dxCore">コマンドリストの取得元</param>
	void DrawBloom(ArcanaEngine::DirectXCore* dxCore);

	/// <summary>調整値を JSON から読む</summary>
	/// <param name="node">読み込み元の JSON ノード</param>
	void LoadTuning(const ArcanaEngine::JsonValue& node);
	/// <summary>調整値を JSON へ書く</summary>
	/// <param name="node">書き込み先の JSON ノード</param>
	void SaveTuning(ArcanaEngine::JsonValue& node) const;
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整値の ImGui を表示する</summary>
	/// <param name="changed">値を変えたら true にする（シーンが JSON へ保存する）</param>
	void OnImGui(bool& changed);

private:
	// OnImGui の中身（Debug だけ定義）
	/// <summary>段取りの長さ・スロー・判定の幅・ボスへのダメージ・照準と支点の色</summary>
	/// <param name="changed">値を変えたら true にする</param>
	void DrawPhaseTuning(bool& changed);
	/// <summary>カメラ（Charge の後方引き・Slash の発射ショット・Collapse の後方復帰）</summary>
	/// <param name="changed">値を変えたら true にする</param>
	void DrawCameraTuning(bool& changed);
	/// <summary>発射ビーム・断裂線・崩壊リビール・殻と破片の見た目</summary>
	/// <param name="changed">値を変えたら true にする</param>
	void DrawVisualTuning(bool& changed);
	/// <summary>割り方（Voronoi セル・シード）と飛散</summary>
	/// <param name="changed">値を変えたら true にする</param>
	void DrawFractureTuning(bool& changed);
	/// <summary>切断演出（溶接線の見た目・割った後の動き・手で当てるテスト）</summary>
	/// <param name="changed">値を変えたら true にする</param>
	void DrawSliceTuning(bool& changed);
	enum class Phase {
		kIdle,
		kCharge,    // チャージ(収束)：World スロー＋無敵＋プレイヤー中央＋カメラ引き
		kSlash,     // 一閃：World 停止
		kCollapse,  // 崩壊：World 停止
		kRecover,   // 復帰＋後隙：World 再開・無敵なし・入力不可
	};

	// Voronoi のセル（スクリーン UV の凸多角形）
	struct Cell {
		std::vector<ArcanaEngine::Vector2> polyUV;          // セル凸多角形の頂点（スクリーンUV [0,1]）
		ArcanaEngine::Vector2 centroidUV{ 0.5f, 0.5f };     // 重心（スクリーンUV）
	};
	// 割れたセルの飛び方
	struct CellRuntime {
		bool    broken    = false;       // 既に割れて飛んだか
		float   age       = 0.0f;        // broken からの経過秒
		float   lifeDur   = 0.7f;        // 寿命（秒）
		float   breakDist = 0.0f;        // 切断線からの垂直距離（割れ順の閾値、build 時に確定）
		ArcanaEngine::Vector3 vel{ 0.0f, 0.0f, 0.0f }; // 飛散速度（world）
		ArcanaEngine::Vector3 spin{ 0.0f, 0.0f, 0.0f };// 回転速度（rad/s）
		ArcanaEngine::Vector3 rot{ 0.0f, 0.0f, 0.0f }; // 現在回転
		ArcanaEngine::Vector3 offset{ 0.0f, 0.0f, 0.0f }; // 重心からの累積変位（world）
	};
	// GPU が前フレームのコマンドを実行中に解放しないよう、数フレーム持ってから捨てる
	struct TrashEntry {
		std::unique_ptr<ArcanaEngine::EffectPrimitiveRenderer> renderer;
		int framesLeft = 4;
	};

	/// <summary>フェーズを切り替え、World の時間と無敵をそのフェーズ用に切り替える</summary>
	/// <param name="p">次のフェーズ</param>
	void  EnterPhase(Phase p);
	/// <summary>画面中央からレティクルへの角度を求める</summary>
	/// <returns>角度 [ラジアン]（0 で水平）</returns>
	float AngleFromReticle() const;
	/// <summary>画面端まで伸ばした切断線と中央の支点を LineRenderer(3D) へ積む</summary>
	void  DrawAimLine();
	/// <summary>一閃：線上の敵・敵弾を集め、切断線をワールドへ焼き付ける（キルは遅延）</summary>
	void  ExecuteSlash();
	/// <summary>
	/// 中心を画面へ投影し「中央支点を通る切断線への距離 <= 判定半幅 + 投影半径(かすり)」か調べる。
	/// 深度は見ない（物陰の敵もヒット）
	/// </summary>
	/// <param name="centerWorld">コライダーの中心（ワールド）</param>
	/// <param name="worldRadius">コライダーの半径 [m]</param>
	/// <returns>線上なら true</returns>
	bool  IsOnSlashLine(const ArcanaEngine::Vector3& centerWorld, float worldRadius) const;
	/// <summary>線上の敵弾と敵本体を集める（キルはしない）</summary>
	/// <returns>焼き付ける奥行き [m]（ヒットした敵のカメラ前方距離の平均。無ければ既定）</returns>
	float CollectSlashTargets();
	/// <summary>画面端まで延ばした切断線を、指定の奥行きでワールドへ焼き付ける</summary>
	/// <param name="depth">焼き付ける奥行き [m]</param>
	void  BakeCutLine(float depth);
	/// <summary>集めた対象を一括でキルする（断裂線が引き切った瞬間に呼ぶ）</summary>
	void  ExecuteKills();
	/// <summary>Slash に入ったときに発射ビームと衝撃波のエフェクトを出す</summary>
	void  BuildFireVisuals();
	/// <summary>Collapse に入ったときに断裂線のビームを作る</summary>
	void  BuildRift();
	/// <summary>断裂線の走り込み・色反転・セルの割れを進める</summary>
	/// <param name="realDt">実時間の経過 [秒]</param>
	void  UpdateVisuals(float realDt);
	/// <summary>描画物を遅延削除の待ち行列へ移す</summary>
	/// <param name="r">移す描画物（移した後は空になる。空なら何もしない）</param>
	void  TrashVisual(std::unique_ptr<ArcanaEngine::EffectPrimitiveRenderer>& r);
	/// <summary>反転シェーダの ON/OFF を切り替える（Slash の全反転と Collapse のつなぎの全反転だけ ON）</summary>
	void  UpdateReveal();
	/// <summary>Collapse の割れの進み具合を求める</summary>
	/// <returns>進み具合 0〜1（smoothstep 済み）</returns>
	float CollapseRevealT() const;
	/// <summary>seed から Voronoi のセルを作り cells_ に入れる</summary>
	void  BuildCells();
	/// <summary>cells_ をワールドの三角形にして破片レンダラへ渡す（崩壊中に 1 回）</summary>
	void  BuildCellMeshesAndUpload();
	/// <summary>割れ順を測る物差し（縦横比をかけたスクリーン空間での、切断線からの垂直距離）</summary>
	struct BreakOrder {
		float aspect = 1.0f;    // スクリーンの縦横比（横 / 縦）
		ArcanaEngine::Vector2 origin{};       // 切断線の始点（縦横比をかけた空間）
		ArcanaEngine::Vector2 perp{};         // 切断線に垂直な単位ベクトル
		float maxDist = 1.0f;   // 全画面を覆う最大の垂直距離（余白込み）
		/// <summary>スクリーン UV の点の、切断線からの垂直距離</summary>
		/// <param name="uv">スクリーン UV</param>
		/// <returns>距離（縦横比をかけた空間）</returns>
		float DistanceOf(ArcanaEngine::Vector2 uv) const;
	};
	/// <summary>今の切断線（無効なら水平線 y=0.5）から割れ順の物差しを作る</summary>
	/// <returns>物差し</returns>
	BreakOrder MakeBreakOrder() const;
	/// <summary>割れの境界の進みに合わせてセルを順に割り、飛散・回転・フェードを進める</summary>
	/// <param name="realDt">実時間の経過 [秒]</param>
	void  UpdateCells(float realDt);
	/// <summary>セルの境界線を割れる順で色分けして LineRenderer へ積む（スクラブ対応）</summary>
	void  DrawCellBordersDebug();

	// ----- 切断演出（26_ShatterlineSlice.md） -----
	/// <summary>
	/// 画面の線（中央支点・角度）から切断面を作る。面は今のカメラの位置を通るので、画面の線を奥へ伸ばした面になる
	/// </summary>
	/// <param name="angle">線の角度 [ラジアン]（0 で水平）</param>
	/// <param name="outNormal">切断面の単位法線の書き込み先</param>
	/// <param name="outDistance">切断面の距離（dot(n, x) = d）の書き込み先</param>
	/// <returns>作れたら true（カメラが無いときは false）</returns>
	bool  BuildCutPlaneFromScreenLine(float angle, ArcanaEngine::Vector3& outNormal, float& outDistance) const;
	/// <summary>
	/// 割った半分ごとの動き（SliceParams::motion）を作る（26_ShatterlineSlice.md §4）。
	/// 敵の中心を切断面へ下ろした点を中心に、面の中で視線と直角な軸のまわりへ、切り口がカメラを向く側に回し、
	/// 軸に沿って逆向きにずらす。2 つの半分は本を手前に開くように逆向きに回る
	/// </summary>
	/// <param name="center">敵の中心（ワールド）</param>
	/// <param name="radius">敵の代表半径 [m]（ずれの量に掛ける）</param>
	/// <param name="eye">切ったときのカメラ位置（切断面の上にある）</param>
	/// <param name="progress">進み具合 0〜1（中で EaseOutCubic を掛ける）</param>
	/// <param name="slice">normal / distance を読み、motion を書く</param>
	void  BuildSliceMotion(const ArcanaEngine::Vector3& center, float radius, const ArcanaEngine::Vector3& eye, float progress, ArcanaEngine::SliceParams& slice) const;
	/// <summary>溶接線・割るの見た目の値（色・幅・ゆらぎ）を入れた切断の設定を作る（切断面と動きは呼ぶ側が入れる）</summary>
	/// <param name="mode">kSliceWeld / kSliceSplit</param>
	/// <param name="heat">熱 0..1</param>
	/// <returns>切断の設定</returns>
	ArcanaEngine::SliceParams MakeSliceLook(int32_t mode, float heat) const;
	/// <summary>一閃（ExecuteSlash の終わり）：切断面を作り、線上の敵ごとに「この一撃で死ぬか」を予測する（ダメージは入れない）</summary>
	void  PrepareSliceTargets();
	/// <summary>断裂線が走り切った瞬間：敵弾を消し、死ぬ敵・壊れる部位を割り、残りに溶接線を付ける</summary>
	void  ApplySlices();
	/// <summary>割った敵のずれを進めて、切断を付け直す（毎フレーム）</summary>
	/// <param name="realDt">実時間の経過 [秒]</param>
	void  UpdateSlices(float realDt);
	/// <summary>割った敵のずれが止まり切ったか（画面崩壊の元絵を撮る条件）</summary>
	/// <returns>止まり切った（割る敵が無いときは切断を付けた時点）なら true</returns>
	bool  IsSliceMotionDone() const;
	/// <summary>付けた切断を全部外す（技の終わり・やり直し）</summary>
	void  ClearSlices();
	/// <summary>切断のテスト（ImGui）：今のカメラと角度で切断面を作り、全部の敵に溶接線を付ける</summary>
	void  ApplyWeldTest();
	/// <summary>切断のテストで付けた溶接線を外す</summary>
	void  ClearWeldTest();

	ISpecialMoveHost* host_ = nullptr;
	ArcanaEngine::Camera* camera_ = nullptr;

	Phase phase_      = Phase::kIdle;
	float phaseTimer_ = 0.0f;  // 現フェーズ経過秒（実時間）
	// フェーズ長（秒、実時間）
	float chargeDuration_   = 2.5f;  // チャージ（狙う猶予）
	float slashDuration_    = 1.5f;  // 一閃＝発射ショットの表示尺（カメラ到達は門番で別途保証）
	float collapseDuration_ = 2.5f;  // 崩壊（リビールの剥がれ時間も兼ねる）
	float recoverDuration_  = 2.0f;  // 後隙（無敵なし・入力不可）
	float chargeTimeScale_  = 0.0f;  // チャージ中の World 時間倍率（0=停止＝敵が固定で狙いやすい。>0でスロー）
	// Slash 中の発射タイミング：カメラが発射ショット位置へ回り込み切ってからビーム発射し、
	// 発射から少し遅れて色反転を入れる（回り込み→発射→一瞬遅れて反転→崩壊 の順を保証）。
	bool  fired_       = false;  // この一閃でビーム発射済みか（カメラ到達後に true）
	float fireElapsed_ = 0.0f;   // 発射からの経過秒（色反転ディレイ／表示尺に使用）
	float invertDelay_ = 0.1f;   // 発射から色反転 ON までの遅れ（秒）
	// Collapse：カメラが「狙うアングル」へ戻り切ってから崩壊を進めるタイマー
	float collapseRevealTimer_ = 0.0f;

	// 照準（中央支点・1点置き・角度自由）。スクリーン空間、深度無視。0=横一閃(水平)
	float aimAngle_     = 0.0f;   // 切断線の角度(rad)。チャージ中はレティクルへライブ追従
	bool  aimConfirmed_ = false;  // 射撃ボタンで角度を確定したか
	float lineWidthPx_  = 40.0f;  // スクリーン空間の線への距離しきい値(px, 半幅)
	int   bossDamage_   = 1000;   // ボスへの固定ダメージ
	ArcanaEngine::Vector4 aimPreviewColor_{ 1.0f, 0.85f, 0.2f, 0.6f }; // 予測線（調整中）＝半透明の金
	ArcanaEngine::Vector4 aimConfirmColor_{ 0.6f, 0.4f, 1.0f, 1.0f };  // 確定線＝紫
	float   pivotRadiusPx_  = 14.0f;                     // 中央支点マーカー（リング）の半径(px)
	ArcanaEngine::Vector4 pivotColor_{ 1.0f, 1.0f, 1.0f, 0.9f };       // 支点マーカー色（白）

	// カメラ演出。Charge=後方引き(狙う) → Slash=左横やや前・あおり(発射ショット) → Collapse=後方復帰 → Recover=通常へ。
	// 切断線は一閃でワールド空間へ焼き付くので、アングルを変えても線と敵がズレない。
	float camPullback_ = 8.0f;   // forward 逆方向への後退量（Charge 時）
	float camUpAdd_    = 1.5f;   // up 方向の持ち上げ（Charge 時）
	float camFovAdd_   = 0.06f;  // FovY 加算（Charge 時）
	float camEaseTime_ = 0.25f;  // 1フェーズ分のカメラ移動時間（秒・決定的smoothstep。これが終わるまで次フェーズへ進まない）
	bool    camActive_ = false;   // 演出中フラグ
	bool    camInit_   = false;   // 補間状態を実カメラで初期化済みか
	ArcanaEngine::Vector3 camEyeCur_{ 0.0f, 0.0f, 0.0f };  // 補間中のカメラ位置
	ArcanaEngine::Vector3 camLookCur_{ 0.0f, 0.0f, 0.0f }; // 補間中の注視点
	float   camFovCur_ = 0.0f;    // 補間中の FovY
	// 決定的なフェーズ間移動（前の移動が完了してから次フェーズへ＝手続き形式）
	Phase   camMovePhase_ = Phase::kIdle; // 現在移動中の対象フェーズ（変化検出用）
	ArcanaEngine::Vector3 camFromEye_{ 0.0f, 0.0f, 0.0f };  // 移動開始時のカメラ位置
	ArcanaEngine::Vector3 camFromLook_{ 0.0f, 0.0f, 0.0f }; // 移動開始時の注視点
	float   camFromFov_   = 0.0f; // 移動開始時の FovY
	float   camMoveTimer_ = 0.0f; // 現フェーズ移動の経過秒
	bool    camArrived_   = false;// 現フェーズの目標姿勢へ到達したか（フェーズ遷移の門番）
	// 発射ショット（Slash）：プレイヤー基準オフセット（左横やや前・あおり）
	float   camFireSide_   = 6.0f; // プレイヤー左方向の距離
	float   camFireFront_  = 5.0f; // 前方（画面奥）方向の距離
	float   camFireDown_   = 3.0f; // 下げ量（あおり）
	float   camFireLookUp_ = 0.5f; // 注視点の持ち上げ
	float   camFireFovAdd_ = 0.0f; // 発射ショットの FovY 加算
	// Collapse：後方引き（Charge とは別値で管理）
	float   camCollapsePullback_ = 8.0f;
	float   camCollapseUpAdd_    = 1.5f;

	// 一閃の瞬間に確定するワールド空間の切断線（カメラを引いても敵と一緒に世界に残る＝描いた通り）
	bool    cutWorldValid_ = false;
	ArcanaEngine::Vector3 cutWorldP1_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 cutWorldP2_{ 0.0f, 0.0f, 0.0f };
	float   cutDepth_ = 40.0f;   // ヒット敵が無いときの焼き付け奥行き（敵があれば平均で上書き）

	// 発射ビーム（衝撃波の Ring も含む）とチャージ演出は EffectDef。中身はエフェクトエディターで作る
	std::string  beamEffectName_   = "ShatterlineBeam";    // Resources/Json/Effects/ShatterlineBeam.json
	ArcanaEngine::EffectHandle beamHandle_       = ArcanaEngine::kInvalidEffectHandle;
	std::string  chargeEffectName_ = "ShatterlineCharge";  // Resources/Json/Effects/ShatterlineCharge.json
	ArcanaEngine::EffectHandle chargeHandle_     = ArcanaEngine::kInvalidEffectHandle;
	ArcanaEngine::Vector3 beamDir_{ 0.0f, 0.15f, 1.0f };  // 固定発射方向（ワールド。既定=前方やや上＝戦場へ）。狙い角度とは無関係
	ArcanaEngine::Vector3 beamFireDir_{ 0.0f, 0.0f, 1.0f };// ランタイム：確定発射方向
	ArcanaEngine::Vector3 beamMuzzle_{ 0.0f, 0.0f, 0.0f }; // ランタイム：筒先位置
	// 断裂線ビジュアル（Collapse 中に P1[右]→P2[左] へ走り込む）。太さは判定帯に一致させる
	std::unique_ptr<ArcanaEngine::EffectPrimitiveRenderer> rift_;
	float   riftWidthScale_     = 1.0f;   // 判定帯に対する太さ倍率
	float   riftBakedHalfWidth_ = 0.0f;   // ランタイム：焼き付け時に確定した world 半幅
	ArcanaEngine::Vector4 riftColor_{ 0.6f, 0.4f, 1.0f, 1.0f };
	float   riftRevealTime_ = 0.45f;      // 右→左へ走り込む時間（Collapse 内・決定的）
	float   riftTimer_      = 0.0f;
	std::vector<TrashEntry> trash_;
	// 遅延キル：判定は Slash で収集し、断裂線が引き切った瞬間に一括キル（線＝判定の対応を見せる）
	std::vector<ArcanaEngine::IImGuiEditable*> pendingEnemies_;  // 収集した敵本体（Enemy/Boss）
	std::vector<ArcanaEngine::IImGuiEditable*> pendingBullets_;  // 収集した敵弾
	bool killsDone_ = false;                       // この一閃のキルを実行済みか

	// 崩壊リビール＋色反転（PostEffect の ColorInvert を駆動）
	float revealIntensity_  = 1.0f;   // 反転の強さ（1=完全反転）
	float revealStartDelay_ = 0.45f;  // Collapse 入りからこの秒数は全画面反転（断裂線が走り切るまで殻のまま）
	float collapseEndAt_    = 0.9f;   // 画面がこの割合まで通常色に戻ったら崩壊終了＝後隙(World再開)へ

	// 破片レンダラ（反転世界の殻のかけら）。未割れセル＝静止した反転シャードで“殻”、割れたセルは飛散
	std::unique_ptr<ArcanaEngine::ScreenShardRenderer> shards_;
	bool  captureDone_ = false;       // この崩壊でシーンキャプチャ済みか
	float fragSpin_     = 6.0f;       // 破片の回転速度の上限(rad/s)
	float fragMinScale_ = 0.06f;      // 破片サイズ(1=発生時)がこの比まで縮んだら完全に消す
	float fragAlpha_    = 1.0f;       // 殻・破片の不透明度（1=反転スクリーンをそのまま貼る）
	float fragSatBoost_ = 1.6f;       // 反転色の彩度ブースト（1=そのまま, >1で色を強調）
	static constexpr uint32_t kShardCap = 2048; // 破片レンダラの per-cell 描画上限（Cell Count 上限以上に取る）

	// 事前分割セル（手続き Voronoi）。種点はスクリーン空間固定＝同じ seed で同じ割れ方が再現される。
	// 割れ順は「重心の切断線からの垂直距離」で決まり、リビール境界が来た片から順に割れる。
	std::vector<Cell> cells_;
	uint32_t fractureSeed_     = 1u;     // 割り方のシード（同値＝同じ割れ方）
	bool     fractureSeedLock_ = false;  // true: 発動ごとにこの seed を使う / false: 毎回ランダム（使った値は seed に残す）
	int      cellCount_        = 100;    // セル数（種点数）
	bool     cellDebugDraw_      = false; // セル境界線を LineRenderer で表示
	float    cellPreviewRevealT_ = 0.0f;  // 手動スクラブ：この revealT まで割れたとみなして色分け
	std::vector<ArcanaEngine::Vector3> cellCentroidWorld_; // 各セル重心のワールド配置（rest）。飛散の基準にも使う
	bool cellMeshUploaded_ = false;          // この崩壊で SetCells 済みか
	bool cellStaticDraw_   = false;          // 割らずに全セルを静止描画（マッピング確認用）
	std::vector<CellRuntime> cellRuntime_;
	float cellMaxBreakDist_ = 1.0f; // 割れ閾値の正規化用（全画面を覆う最大垂直距離・build 時に確定）
	// 飛散のチューニング
	float breakFreeze_   = 0.12f; // 割れた直後この秒数は静止（バリン）
	float breakPopSpeed_ = 6.0f;  // 視点方向へ飛び出す速さ
	float breakSpread_   = 4.0f;  // ランダム拡散の速さ
	float breakGravity_  = 6.0f;  // 断裂線へ引き寄せる加速
	float breakLifeMin_  = 0.5f;  // ※ ImGui の DragFloat2 で Min/Max を並べて触るので、この 2 つは続けて置く
	float breakLifeMax_  = 1.0f;

	// 切断演出の溶接線の見た目（26_ShatterlineSlice.md §3）
	ArcanaEngine::Vector3 weldColor_{ 4.0f, 1.2f, 0.25f }; // 赤熱の色×強さ（1 を超えてよい）
	float   weldWidth_          = 0.06f;    // 光る帯の半幅 [m]
	float   weldNoiseScale_     = 6.0f;     // 帯のゆらぎの細かさ [1/m]
	float   weldNoiseAmplitude_ = 0.02f;    // 帯のゆらぎの振れ幅 [m]
	// 切断のテスト（ImGui。ステップ 1 の確認用）
	float   weldTestAngleDeg_ = 0.0f;       // テストの線の角度 [度]
	float   weldTestHeat_     = 1.0f;       // テストの熱 0..1
	bool    weldTestSplit_    = false;      // テストで割るか（false = 溶接線だけ）
	bool    weldTestManual_   = false;      // テストのずれを手で進めるか（false = 押してから sliceMoveTime_ 秒で再生）
	float   weldTestProgress_ = 1.0f;       // 手で進めるときの進み具合 0〜1
	float   weldTestTimer_    = 0.0f;       // 押してからの経過秒（再生のとき）
	ArcanaEngine::Vector3 weldTestEye_{ 0.0f, 0.0f, 0.0f }; // 押したときのカメラ位置（切断面の上にある）

	// 本番の切断（26_ShatterlineSlice.md §1・§5）。一閃で作り、断裂線が走り切ったら付け、Recover でキルする
	struct SliceTarget {
		ArcanaEngine::IImGuiEditable* entity = nullptr;
		bool    willDie = false;          // この一撃で死ぬ（胴）／壊れる（腕・拳）なら割る。そうでなければ溶接線
		ArcanaEngine::Vector3 center{ 0.0f, 0.0f, 0.0f }; // コライダーの中心（World 停止中なので一閃のときのまま）
		float   radius = 0.0f;            // コライダーの代表半径（ずれの量に使う）
	};
	std::vector<SliceTarget> sliceTargets_;
	bool    cutPlaneValid_ = false;
	ArcanaEngine::Vector3 cutPlaneNormal_{ 0.0f, 1.0f, 0.0f }; // 切断面（照準を決めたカメラの位置を通る）
	float   cutPlaneDistance_ = 0.0f;
	ArcanaEngine::Vector3 cutEye_{ 0.0f, 0.0f, 0.0f };          // 照準を決めたときのカメラ位置
	bool    slicesApplied_ = false;               // 断裂線が走り切って切断を付けたか
	bool    sliceHasSplit_ = false;               // 割る敵がいるか（いなければずれを待たない）
	float   sliceTimer_ = 0.0f;                   // 切断を付けてからの経過秒（ずれの進み具合）
	float   coolTimer_ = 0.0f;                    // Recover に入ってからの経過秒（溶接線が冷める）
	float   weldCoolTime_ = 1.0f;                 // 生き残った敵の溶接線が冷め切るまでの時間 [秒]（冷め切ったら外す）
	float   sliceBloomScale_ = 1.0f;              // 赤熱の発光（ブルーム）の倍率

	// 割った後の動き（26_ShatterlineSlice.md §4）
	float   sliceSlideRatio_    = 0.35f;    // 切断線に沿ったずれ（敵の半径に対する倍率）
	float   sliceSeparateRatio_ = 0.08f;    // 法線の向きに離す量（敵の半径に対する倍率）
	float   sliceFaceCameraDeg_ = 15.0f;    // 切り口をカメラへ向ける角度 [度]
	float   sliceMoveTime_      = 0.35f;    // ずれと回転が止まるまでの時間 [秒]
	std::vector<ArcanaEngine::IImGuiEditable*> weldTestTargets_; // 溶接線を付けた敵（外すときに使う）
	ArcanaEngine::Vector3 weldTestNormal_{ 0.0f, 1.0f, 0.0f };   // 「敵に当てる」を押したときの切断面（見た目の値を触ったら付け直す）
	float   weldTestDistance_ = 0.0f;
};
