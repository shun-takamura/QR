#pragma once
#include "Cockpit/CockpitScreenBoard.h"

namespace ArcanaEngine {
class Object3DManager;
class DirectXCore;
class SRVManager;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// スラスターの出力のタコメーター（16_StageStart.md §3.2、F5）。2026-10-19 ユーザー決定：SPACE はスラスターの出力で、
/// 長押しの間メーターが上がり、離すと下がる。100% で射出。カタパルトの充電が済むまでは受け付けない（STANDBY）。
/// 見た目は表示板 LAUNCH CONTROL と同じ緑のネオン。TextRenderer は傾いた四角を描けないので、
/// 小さい四角を弧に並べた LED のセグメント（緑 → 黄 → 赤）と点を並べた針で描く。
/// 置き場所（2026-10-19 ユーザーのスケッチ）：一人称は確認パネルの右に浮く板、三人称は画面の右下に見えるパネル
/// （確認パネルと同じく、三人称のカメラの画面の位置と距離から置く。CockpitScreenBoard::PlaceOnScreen）。
/// 中身は RenderTexture（kSize × kSize）に描き、板のモデル（logo_plane.mesh）は確認パネルと共有なので描く直前に絵を貼る（共通部分は CockpitScreenBoard）。
/// 調整値は StagePlay.json の "stageStart" → "tachometer"。
/// </summary>
class LaunchTachometer : public CockpitScreenBoard {
public:
	enum class Mode {
		kStandby,   // カタパルトの充電中（SPACE を受け付けない）
		kReady,     // 充電済み：HOLD [SPACE]
		kLaunch,    // 射出中
	};

	/// <summary>調整値を既定にする</summary>
	LaunchTachometer();
	~LaunchTachometer() override;
	/// <summary>調整値（色・セグメント・板の置き場所）を既定に戻す</summary>
	void ResetToDefaults();

	/// <summary>中身を描く RenderTexture を作って外部テクスチャとして登録し、一人称と三人称の板のモデルを読み込む</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	void Initialize(ArcanaEngine::Object3DManager* object3DManager, ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager);

	/// <summary>表示の状態を設定する</summary>
	/// <param name="thrust">出力 0〜1</param>
	/// <param name="rpm">回転数</param>
	/// <param name="maxRpm">最大の回転数</param>
	/// <param name="redZone">赤の始まり（出力 0〜1）</param>
	/// <param name="mode">表示の段階</param>
	/// <param name="modeTime">今の Mode に入ってからの秒 [秒]</param>
	/// <param name="appearTime">出始めてからの秒 [秒]（負で出さない）</param>
	void SetState(float thrust, float rpm, float maxRpm, float redZone, Mode mode, float modeTime, float appearTime);

	/// <summary>調整値（StagePlay.json の "stageStart" → "tachometer"）を読む</summary>
	/// <param name="node">読み込み元の JSON ノード</param>
	void LoadTuning(const ArcanaEngine::JsonValue& node);
	/// <summary>調整値を JSON へ書く</summary>
	/// <param name="node">書き込み先の JSON ノード</param>
	void SaveTuning(ArcanaEngine::JsonValue& node) const;
	/// <summary>調整値の ImGui を表示する</summary>
	void OnImGui();

	static constexpr float kSize = 600.0f;

private:
	/// <summary>メーターの中身（LED のセグメント・針・数字・状態）を積む</summary>
	void DrawContents() override;
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);


	float thrust_ = 0.0f;
	float rpm_ = 0.0f;
	float maxRpm_ = 12000.0f;
	float redZone_ = 0.85f;
	Mode mode_ = Mode::kStandby;
	float modeTime_ = 0.0f;

	// 調整値（置き場所・発光・色は CockpitScreenBoard）
	int segmentCount_ = 36;                                  // 弧の LED の数
	float sweepDegrees_ = 270.0f;                            // 弧の開き
	float yellowFrom_ = 0.65f;                               // 黄に変わる出力（赤は CatapultLaunch の redZone）
};
