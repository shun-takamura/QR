#pragma once
#include "BoneSocket.h"
#include <memory>

namespace ArcanaEngine {
class AnimatedObject3DInstance;
class BeamShieldRenderer;
class Camera;
class DirectXCore;
class Object3DInstance;
class Object3DManager;
class SkinningComputeManager;
class SRVManager;
} // namespace ArcanaEngine

class FlightUnitPart;
class PlayerWingUnit;
class GameSession;
struct MainWeaponDef;
struct ShieldDef;

/// <summary>
/// HUB の機体（HubMechModel の本体）に、いま付けている装備（LoadoutState）を付けて見せる（20_Loadout.md の装備画面）。
///  - メイン武器（右手）・盾（左手。ビームシールドならビームも）：ステージ（StagePlayScene）と同じく手のボーンへ握りのずらしで付ける
///  - 飛行ユニット：FlightUnitPart をモデルだけ使う（技は動かさない。窓口はここの中の預かり物 PreviewHost）
///  - 初期の羽根（Wings）：PlayerWingUnit を開いた形で
/// 付ける所のずらしは「骨のスケールを除いたメートル」なので、18m の機体には体の拡大率を掛けて付ける。
/// 付け替えたら Rebuild（モデルの差し替え）。描画は持ち主（HubScene）が Draw / DrawTransparent / DrawBloom を呼ぶ。
/// </summary>
class LoadoutAttachments {
public:
	/// <summary>シーンをまたいで残るプレイの状態を設定する（作った直後、Initialize より前に HubScene が呼ぶ）</summary>
	/// <param name="gameSession">Game が持つプレイの状態（参照のみ）</param>
	void SetGameSession(GameSession* gameSession) { gameSession_ = gameSession; }

	/// <summary>ID マスクに描く部分（付け替えのノイズは替えた部分だけにかける）</summary>
	enum class Part {
		kAll,          // 武器・盾・背中のユニット・羽根
		kMainWeapon,
		kShield,
		kFlightUnit,   // 背中のユニットと羽根
	};

	LoadoutAttachments();
	~LoadoutAttachments();

	/// <summary>ビームシールド・飛行ユニット（モデルだけ）・羽根を用意し、今の装備を付ける</summary>
	/// <param name="object3DManager">3D オブジェクトの管理</param>
	/// <param name="skinningComputeManager">スキニングの計算の管理</param>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="srvManager">SRV の管理</param>
	/// <param name="camera">描画に使うカメラ</param>
	void Initialize(ArcanaEngine::Object3DManager* object3DManager, ArcanaEngine::SkinningComputeManager* skinningComputeManager,
		ArcanaEngine::DirectXCore* dxCore, ArcanaEngine::SRVManager* srvManager, ArcanaEngine::Camera* camera);
	/// <summary>LoadoutState に合わせて付け直す（付け替えた直後に呼ぶ）</summary>
	void Rebuild();
	/// <summary>手・背中のボーンに装備を付けて行列を作る。body のスケルトンを更新した後に呼ぶ</summary>
	/// <param name="body">機体の本体</param>
	/// <param name="deltaTime">羽根・ビームの時間の経過 [秒]</param>
	void Update(ArcanaEngine::AnimatedObject3DInstance* body, float deltaTime);

	/// <summary>不透明の物（武器・盾・背中のユニット・羽根）を描く</summary>
	/// <param name="dxCore">DirectX の中核</param>
	void Draw(ArcanaEngine::DirectXCore* dxCore);
	/// <summary>半透明の物（ビームシールド）を描く。不透明物の後。ルートシグネチャを替える</summary>
	/// <param name="camera">描画に使うカメラ</param>
	void DrawTransparent(const ArcanaEngine::Camera& camera);
	/// <summary>発光パスに描く物があるかを返す</summary>
	/// <returns>ビームシールドか羽根が光っていれば true</returns>
	bool HasBloom() const;
	/// <summary>発光パスでビームシールドと羽根を描く（本体が見えている間だけ）</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="camera">描画に使うカメラ</param>
	void DrawBloom(ArcanaEngine::DirectXCore* dxCore, const ArcanaEngine::Camera& camera);
	/// <summary>ID マスクへ描く（ノイズを機体だけ・機体以外・替えた部分だけにかけるため）</summary>
	/// <param name="dxCore">DirectX の中核</param>
	/// <param name="part">描く部分</param>
	void DrawIdPass(ArcanaEngine::DirectXCore* dxCore, Part part);

	/// <summary>飛行ユニットを返す（装備画面が付けていない系統の値も読む）</summary>
	/// <returns>飛行ユニット。Initialize 前は nullptr</returns>
	const FlightUnitPart* GetFlightUnit() const { return flightUnit_.get(); }
	/// <summary>
	/// 飛行ユニットの調整（付ける所の位置・向き。FlightUnit.json に Save）。ステージと同じ ImGui で、
	/// 敵・レティクルが無い所でモデルを止めて合わせられる。系統を替えたら付け直す
	/// </summary>
	void OnImGuiFlightUnit();

private:
	// シーンをまたいで残るプレイの状態（Game が持つ。参照のみ）
	GameSession* gameSession_ = nullptr;
	class PreviewHost;
	/// <summary>ビームシールドを出しているかを返す</summary>
	/// <returns>ビームの盾を付けていて本体が見えていれば true</returns>
	bool IsShieldBeamShown() const;

	ArcanaEngine::DirectXCore* dxCore_ = nullptr;
	ArcanaEngine::Object3DManager* object3DManager_ = nullptr;
	ArcanaEngine::Camera* camera_ = nullptr;
	ArcanaEngine::AnimatedObject3DInstance* body_ = nullptr;   // 最後に Update で受け取った体（参照のみ）

	std::unique_ptr<ArcanaEngine::Object3DInstance> weapon_;
	std::unique_ptr<ArcanaEngine::Object3DInstance> shield_;
	std::unique_ptr<ArcanaEngine::BeamShieldRenderer> beamShield_;
	ArcanaEngine::BoneSocket weaponSocket_;
	ArcanaEngine::BoneSocket shieldSocket_;
	// Rebuild の時点の定義（付け替えはノイズの山で入れ替えるので、LoadoutState が先に変わっても握りは今のモデルのまま）
	const MainWeaponDef* weaponDef_ = nullptr;
	const ShieldDef* shieldDef_ = nullptr;
	bool weaponShown_ = false;
	bool shieldShown_ = false;

	std::unique_ptr<PreviewHost> host_;
	std::unique_ptr<FlightUnitPart> flightUnit_;
	std::unique_ptr<PlayerWingUnit> wings_;
};
