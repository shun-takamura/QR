#pragma once
#include "Vector3.h"
#include <string>
#include <unordered_set>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class IEnemyRigHost;

/// <summary>
/// 敵に付く部品（27_EnemyModels.md §1）。当たり判定と体力はコア（敵の実体）だけが持ち、部品は毎フレームコアに付いて動く。
///   - Turret     : 出た時に近くの地形・置物の面へ吸着し、三脚（turret_body）を面に付けてコアをその上に乗せる（§4）
///   - Rusher     : 頭骨（rusher_skull。外殻の判定 EnemyGuard）と顎（rusher_jaw）。溜め〜突進で口を開く（§5）
///   - CreateBall : 前のアームで抱えた球（createball_ball）。投げたら小さくなって消え、時間で抱え直す（§6）
/// 部品の姿勢は Object3D のオイラー角でなく、コアの向きから組んだ行列（SetWorldMatrixOverride）で渡す（回転順の罠を避ける）。
/// コアが消えたら部品も消す。どの敵に付けるかはプレハブ名で決まる（Tuning/EnemyRig.json）
/// </summary>
class EnemyRigPart {
public:
	/// <summary>シーンへの窓口を受け取り、調整値を読む</summary>
	/// <param name="host">シーンへの窓口（StagePlayScene）</param>
	void Initialize(IEnemyRigHost* host);
	/// <summary>
	/// 新しく出た敵に部品を付け、付いている部品をコアに合わせて動かし、消えた敵の部品を消す。
	/// 敵の行動（コントローラ）とビルボードの後に呼ぶ
	/// </summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void Update(float dt);
	/// <summary>部品を全部消す（シーンの終わり・やり直し）</summary>
	void Clear();

	/// <summary>この実体が部品か（シーンの保存から外す）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>部品なら true</returns>
	bool IsRigEntity(const ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>CreateBall が抱えている球の位置と大きさ（投げる球の出る所）</summary>
	/// <param name="owner">CreateBall</param>
	/// <param name="outPos">球の中心（ワールド）</param>
	/// <param name="outScale">球の大きさ（抱えた球の拡大）</param>
	/// <returns>CreateBall の部品が付いていれば true</returns>
	bool GetHeldBallPose(ArcanaEngine::IImGuiEditable* owner, ArcanaEngine::Vector3& outPos, float& outScale) const;
	/// <summary>撃つ所（コアの中心から前へ muzzle だけ出た所）と前の向き。Turret のビームが使う</summary>
	/// <param name="owner">敵</param>
	/// <param name="muzzle">コアの中心から前へ出す距離 [m]</param>
	/// <param name="outPos">撃つ所（ワールド）</param>
	/// <param name="outForward">前の向き（単位ベクトル）</param>
	/// <returns>実体の位置が取れれば true</returns>
	static bool GetMuzzle(ArcanaEngine::IImGuiEditable* owner, float muzzle, ArcanaEngine::Vector3& outPos, ArcanaEngine::Vector3& outForward);

	/// <summary>調整値を JSON から読む</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;
	/// <summary>調整値と付いている部品の数の ImGui（Debug だけ）</summary>
	void OnImGui();

private:
	enum class Kind { kTurret, kRusher, kCreateBall, kCount };

	/// <summary>敵 1 体分の部品</summary>
	struct Rig {
		ArcanaEngine::IImGuiEditable* owner = nullptr;
		std::string prefab;                          // 付けた時のコアのプレハブ名（同じ番地に別の敵が出た時の見分け）
		Kind kind = Kind::kTurret;
		ArcanaEngine::IImGuiEditable* pieceA = nullptr;            // Turret = 三脚 / Rusher = 頭骨 / CreateBall = 抱えた球
		ArcanaEngine::IImGuiEditable* pieceB = nullptr;            // Rusher = 顎
		// Turret の吸着先
		ArcanaEngine::Vector3 mountPoint{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 mountNormal{ 0.0f, 1.0f, 0.0f };
		ArcanaEngine::Vector3 mountForward{ 0.0f, 0.0f, 1.0f };
		float spin = 0.0f;                           // CreateBall の抱えた球の回転 [ラジアン]
	};

	/// <summary>Turret の調整値</summary>
	struct TurretTuning {
		std::string bodyPrefab = "turret_body";
		float bodyScale    = 2.6f;  // 三脚の大きさ（モデルは高さ 1m）
		float coreHeight   = 2.3f;  // 面からコアの中心までの高さ [m]
		float snapDistance = 40.0f; // これより遠い面には吸着しない [m]
	};
	/// <summary>Rusher の調整値（位置はコアの中心からの右・上・前 [m]、角度は前が上へ向く方が −）</summary>
	struct RusherTuning {
		std::string skullPrefab = "rusher_skull";
		std::string jawPrefab = "rusher_jaw";
		float skullScale = 3.0f;
		float jawScale = 3.0f;
		ArcanaEngine::Vector3 skullHinge{ 0.0f, -0.45f, -1.26f }; // 頭骨の蝶番（モデルの原点）
		ArcanaEngine::Vector3 jawHinge{ 0.0f, -0.55f, -1.35f };   // 顎の蝶番（モデルの原点）
		float skullClosedPitch = 0.0f;
		float skullOpenPitch = -0.55f;
		float jawClosedPitch = -0.5f;   // モデルの顎は前が 31° 下がっているので、閉じる時は前を上げる
		float jawOpenPitch = 0.25f;
		float openSmoothTime = 0.12f;   // 口の開きが目標へ寄る時間 [秒]
		float armoredBelow = 0.5f;      // 開きがこれより小さい間は外殻が守る
		ArcanaEngine::Vector3 shellCenter{ 0.0f, 0.0f, 0.2f }; // 外殻の判定（球）の中心
		float shellRadius = 1.9f;       // 外殻の判定の半径 [m]
	};
	/// <summary>CreateBall の調整値</summary>
	struct CreateBallTuning {
		std::string ballPrefab = "createball_ball";
		ArcanaEngine::Vector3 ballOffset{ 0.0f, -0.1f, 1.5f }; // 抱えた球の中心（コアの中心からの右・上・前）[m]
		float ballScale = 1.1f;       // 抱えた球の大きさ（モデルは直径 1m）
		float regrowTime = 1.2f;      // 投げてから抱え直すまでの時間 [秒]
		float spinSpeed = 1.5f;       // 抱えた球の回る速さ [rad/秒]
	};

	/// <summary>プレハブ名から部品の種類を引く</summary>
	/// <param name="prefab">コアのプレハブ名</param>
	/// <param name="out">種類</param>
	/// <returns>部品を付ける敵なら true</returns>
	bool KindOf(const std::string& prefab, Kind& out) const;
	/// <summary>敵に部品を付ける（Turret はここで吸着する）</summary>
	/// <param name="owner">敵</param>
	/// <param name="kind">部品の種類</param>
	/// <param name="prefab">敵のプレハブ名</param>
	void Attach(ArcanaEngine::IImGuiEditable* owner, Kind kind, const std::string& prefab);
	/// <summary>部品を消す</summary>
	/// <param name="rig">敵 1 体分の部品</param>
	void DestroyPieces(Rig& rig);
	/// <summary>部品をコアに合わせて動かす</summary>
	/// <param name="rig">敵 1 体分の部品</param>
	/// <param name="dt">経過時間 [秒]</param>
	void Pose(Rig& rig, float dt);
	/// <summary>敵のプレハブの質感（look）を選んで調整し、出ている敵へその場で当てる ImGui（Debug だけ）</summary>
	void LookImGui();

	IEnemyRigHost* host_ = nullptr;
	std::vector<Rig> rigs_;
	std::unordered_set<const ArcanaEngine::IImGuiEditable*> owners_;  // 部品を付けた敵（毎フレームの探しを速くする）
	std::unordered_set<const ArcanaEngine::IImGuiEditable*> pieces_;  // 部品の実体（保存から外す）
	std::vector<ArcanaEngine::IImGuiEditable*> enemiesScratch_;
	std::string turretPrefab_ = "turret";
	std::string rusherPrefab_ = "rusher";
	std::string createBallPrefab_ = "createball";
	std::string lookPrefab_ = "drone";  // ImGui で質感を調整しているプレハブ
	TurretTuning turret_;
	RusherTuning rusher_;
	CreateBallTuning createBall_;
};
