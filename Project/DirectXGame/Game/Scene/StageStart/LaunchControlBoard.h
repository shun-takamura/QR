#pragma once
#include "Cockpit/CockpitScreenBoard.h"
#include <string_view>

namespace ArcanaEngine {
class Object3DManager;
class DirectXCore;
class SRVManager;
class JsonValue;
} // namespace ArcanaEngine

class LaunchChecklist;

/// <summary>
/// 機体確認の表示板 LAUNCH CONTROL（16_StageStart.md §3.1、F4）。緑のネオンに黄・赤の差し色、CLEAR は白地。
/// 行：POWER CABLE（操作しない。黄の ON-LINE、F5 の切り離しで赤の PURGE）／照準／スラスター（W A S D）／武装。
/// 下の段に状態：SYSTEM CHECK → COURSE CLEAR（カタパルトの点け直し中）→ LAUNCH READY と [SPACE] BOOST。
/// 中身は RenderTexture（kWidth × kHeight）に 1 回だけ描き、同じ絵を 2 枚の板ポリに貼る（2026-10-19 ユーザー決定。共通部分は CockpitScreenBoard）：
///   一人称 … コクピットの中の宙に浮く板（座ったパイロットの目からの相対。HatchSign と同じ作り）
///   三人称 … カタパルトの中に据え付けたパネル。置き場所は「三人称のカメラ（前進 0）から見た画面の位置と距離」で決める
///             （既定は画面の左上）。向きは「カメラの目の位置へ向けて yaw を少しずらす」（据え付けた板らしい斜め。ユーザーが選んだ見え方）
///             と「カメラと同じ向き＝画面と平行」（歪まない）を panelFaceEye で切り替える。目へ向けると画面の端では台形に広がるので、
///             中心は少し内側に置く。カメラは固定なのでパネルは動かない。画面の UI にすると機体と重なったのでやめた（2026-10-19 ユーザー）
/// 板は文字だけ光らせる（Material::emissive の w = 1）。調整値は StagePlay.json の "stageStart" → "board"。
/// </summary>
class LaunchControlBoard : public CockpitScreenBoard {
public:
	enum class Status {
		kChecking,   // 項目を確認中
		kPowerUp,    // 全部 CLEAR：カタパルトのネオンを点け直している
		kCharging,   // 射出口まで点いた：カタパルトを充電中（F5）
		kReady,      // 充電済み（CHARGED）：SPACE の長押しはタコメーター（LaunchTachometer）に出す
		kLaunch,     // 発進（F5）
	};

	/// <summary>調整値を既定にする</summary>
	LaunchControlBoard();
	~LaunchControlBoard() override;
	/// <summary>調整値（色・板の置き場所・大きさ・発光）を既定に戻す</summary>
	void ResetToDefaults();

	/// <summary>中身を描く RenderTexture を作って外部テクスチャとして登録し、一人称と三人称の板のモデルを読み込む</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	void Initialize(ArcanaEngine::Object3DManager* object3DManager, ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager);

	/// <summary>表示の状態を設定する</summary>
	/// <param name="checklist">機体確認の判定（項目の表示に使う）</param>
	/// <param name="status">下の段の状態</param>
	/// <param name="statusTime">今の状態に入ってからの秒 [秒]</param>
	/// <param name="appearTime">表示板が出始めてからの秒 [秒]（負で出さない）</param>
	/// <param name="cablePurged">給電ケーブルを切り離したか（POWER CABLE を PURGE にする）</param>
	void SetState(const LaunchChecklist* checklist, Status status, float statusTime, float appearTime, bool cablePurged);

	/// <summary>表示板を出しているかを返す</summary>
	/// <returns>出していれば true</returns>
	bool IsShown() const override { return checklist_ && appearTime_ >= 0.0f; }

	/// <summary>調整値（StagePlay.json の "stageStart" → "board"）を読む</summary>
	/// <param name="node">読み込み元の JSON ノード</param>
	void LoadTuning(const ArcanaEngine::JsonValue& node);
	/// <summary>調整値を JSON へ書く</summary>
	/// <param name="node">書き込み先の JSON ノード</param>
	void SaveTuning(ArcanaEngine::JsonValue& node) const;
	/// <summary>調整値の ImGui を表示する</summary>
	void OnImGui();

	static constexpr float kWidth = 940.0f;    // 2026-10-19 項目名とゲージの列のあいだの空きを詰めた（1024 → 940）
	static constexpr float kHeight = 720.0f;   // 2026-10-19 ユーザー指示で縦を少し大きく（640 → 720）

private:
	/// <summary>表示板の中身（見出し・各行・下の段の状態）を積む</summary>
	void DrawContents() override;
	/// <summary>地・枠・四隅の鉤と見出しを積む</summary>
	void DrawFrameAndHeader();
	/// <summary>行の番号・名前・説明と、行の区切りの点線を積む</summary>
	/// <param name="row">行の番号（0 から）</param>
	/// <param name="index">行の番号の文字（"00" など）</param>
	/// <param name="label">行の名前</param>
	/// <param name="help">行の説明</param>
	void DrawRowFrame(int row, const char* index, const char* label, const char* help);
	/// <summary>キーの枠を積む</summary>
	/// <param name="key">キーの名前</param>
	/// <param name="x">左端 [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="size">文字の大きさ</param>
	/// <param name="textColor">文字の色（パッドの A/B/X/Y はボタンの色。null なら黄）</param>
	/// <returns>枠の幅 [px]</returns>
	float DrawKeyHint(std::string_view key, float x, float y, float size, const ArcanaEngine::Vector4* textColor = nullptr);
	/// <summary>0. 給電ワイヤーの行（操作しない。黄の ON-LINE、切り離しで赤の PURGE）</summary>
	void DrawCableRow();
	/// <summary>1. 照準の行</summary>
	/// <param name="gamepad">最後に使った機器がパッドか</param>
	void DrawAimRow(bool gamepad);
	/// <summary>2. スラスターの行（4 方向のランプ）</summary>
	/// <param name="gamepad">最後に使った機器がパッドか</param>
	void DrawThrusterRow(bool gamepad);
	/// <summary>3. 武装の行（射撃の回数）</summary>
	void DrawWeaponRow();
	/// <summary>下の段の状態（点検中・点け直し・充電・発進準備）</summary>
	void DrawFooter();
	/// <summary>行の右の状態の枠を積む（CLEAR になった瞬間は蛍光灯のようにチラついて白地に変わる）</summary>
	/// <param name="x">左端 [px]</param>
	/// <param name="y">上端 [px]</param>
	/// <param name="w">幅 [px]</param>
	/// <param name="h">高さ [px]</param>
	/// <param name="cleared">CLEAR になったか</param>
	/// <param name="sinceCleared">CLEAR になってからの秒 [秒]</param>
	void DrawStatusBox(float x, float y, float w, float h, bool cleared, float sinceCleared);
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);

	const LaunchChecklist* checklist_ = nullptr;
	Status status_ = Status::kChecking;
	float statusTime_ = 0.0f;
	bool cablePurged_ = false;
};
