#pragma once
#include <string>
#include <vector>
#include "Vector3.h"

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

/// <summary>
/// BossRig がシーンに頼むこと（部位・破片の実体の出し入れ）。BossStagePart が取り次ぐ
/// </summary>
class IBossRigHost {
public:
	virtual ~IBossRigHost() = default;
	/// <summary>部位・破片の実体をシーンに出す</summary>
	/// <param name="prefab">出すプレハブ名</param>
	/// <param name="pos">出す位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	virtual ArcanaEngine::IImGuiEditable* SpawnRigPiece(const std::string& prefab, const ArcanaEngine::Vector3& pos) = 0;
	/// <summary>部位・破片の実体をシーンから消す</summary>
	/// <param name="entity">消す実体</param>
	virtual void DestroyRigPiece(ArcanaEngine::IImGuiEditable* entity) = 0;
};

/// <summary>
/// ボスの手足（モデル）と部位破壊（22_ItemDrop.md §7.1・27_EnemyModels.md §7）。
///   - 胴（ボス本体）の位置と向きに、腕 2 本（上腕＋前腕）と脚 2 本を毎フレーム付ける。
///     腕は「肩から拳の目標」への 2 関節 IK で解き、肘は少し遅れて付いてくる（なめらかに見せる）。
///     関節の角度はコードで振る（待機の揺れ・足踏み）。攻撃の行動は SetArmTarget で腕の構えを指示する
///   - 部位は「Boss」タグの別の実体なので、今の弾・近接の当たり判定がそのまま効く。
///     前腕が受けたダメージは上腕（腕の体力）へ、上腕が受けたダメージは本体へ入れる。
///     腕は上腕の体力が尽きると上腕・前腕ごと壊れる（外れて落ちる）、脚は壊れない
///   - 右の腕・脚のモデルを左右反転して左を作ってある（プレハブ boss_*_l / boss_*_r）
///   - 壊れた腕は PopBrokenArm で知らせる（ひるみ・ドロップはホスト側）
/// 腕の向き：構え raise（0 = 真下に垂らす、π/2 = 前へ水平、π = 真上）と振り swing（+ で体の内側へ薙ぐ）
/// </summary>
class BossRig {
public:
	enum class Side { kLeft = 0, kRight = 1 };

	/// <summary>部位・破片の出し入れを頼む相手を受け取る</summary>
	/// <param name="host">実体の出し入れを取り次ぐホスト（BossStagePart）</param>
	void Initialize(IBossRigHost* host);
	/// <summary>本体のそばに手足を作る（ボス戦の開始）</summary>
	/// <param name="body">手足を付ける本体（胴）の実体</param>
	void Spawn(ArcanaEngine::IImGuiEditable* body);
	/// <summary>
	/// 本体の動きに手足を付け直し、部位のダメージを本体へ回し、腕が壊れたか見る。
	/// 行動（AI）の後・死んだ実体の掃除（SweepDeadEntities）の前に呼ぶ
	/// </summary>
	/// <param name="dt">経過時間 [秒]</param>
	void Update(float dt);
	/// <summary>本体が倒れた：残りの部位を全部外して落とす</summary>
	void BreakAll();
	/// <summary>手足・破片を全部消す（ボス戦を抜ける・やり直す）。見た目の演出はしない</summary>
	void Clear();

	// ----- 行動から使う -----
	/// <summary>このフレームの腕の構えを指示する。呼ばれなかった腕は待機の構えへ戻る</summary>
	/// <param name="side">左右どちらの腕か</param>
	/// <param name="raise">構え [ラジアン]（0 = 真下に垂らす、π/2 = 前へ水平、π = 真上）</param>
	/// <param name="swing">振り [ラジアン]（+ で体の内側へ薙ぐ）</param>
	/// <param name="smoothTime">目標の構えへ寄る時間 [秒]</param>
	void SetArmTarget(Side side, float raise, float swing, float smoothTime = 0.06f);
	/// <summary>腕が残っているか</summary>
	/// <param name="side">左右どちらの腕か</param>
	/// <returns>腕があって壊れていなければ true</returns>
	bool IsArmAlive(Side side) const;
	/// <summary>腕が 1 本でも残っているか</summary>
	/// <returns>どちらかの腕が残っていれば true</returns>
	bool HasAnyArm() const { return IsArmAlive(Side::kLeft) || IsArmAlive(Side::kRight); }
	/// <summary>拳の中心のワールド位置を求める</summary>
	/// <param name="side">左右どちらの腕か</param>
	/// <returns>拳の中心（ワールド）。腕が無い・壊れていれば本体の中心</returns>
	ArcanaEngine::Vector3 GetFistPos(Side side) const;

	// ----- 部位破壊の知らせ -----
	/// <summary>壊れた腕の知らせを 1 本分取り出す（古い順）</summary>
	/// <param name="outSide">壊れた腕の左右</param>
	/// <param name="outPos">外れた所（拳の中心）のワールド位置</param>
	/// <returns>取り出せたら true。知らせが無ければ false（out は書かない）</returns>
	bool PopBrokenArm(Side& outSide, ArcanaEngine::Vector3& outPos);

	/// <summary>
	/// Shatterline の一撃で、この実体が死ぬ（胴）／壊れる（上腕・前腕）かを予測する（26_ShatterlineSlice.md §5）。
	/// ダメージはまだ入れない。胴は、自分が受ける分に線上の部位から回る分（damageToBody_）を足して見る。
	/// 上腕・前腕は、線上の上腕・前腕の分を足して腕の体力が尽きるとき壊れる扱い。脚は壊れない
	/// </summary>
	/// <param name="entity">予測する実体</param>
	/// <param name="damage">線上の実体 1 つずつに入るダメージ</param>
	/// <param name="hits">線上の実体すべて</param>
	/// <returns>死ぬ・壊れるなら true（手足でも胴でもなければ false）</returns>
	bool PredictShatterlineBreak(ArcanaEngine::IImGuiEditable* entity, int damage, const std::vector<ArcanaEngine::IImGuiEditable*>& hits) const;

	/// <summary>形・動き・破片の調整値と部位の状態を ImGui に出す</summary>
	void OnImGui();
	/// <summary>調整値を JSON から読む（Resources/Json/Tuning/BossRig.json）</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;

private:
	/// <summary>部品 1 つの姿勢（描画の行列と当たり判定に使う）</summary>
	struct PiecePose {
		ArcanaEngine::Vector3 joint{};                  // 付け根（モデルの原点。モデルはここから −Y へ伸びる）
		ArcanaEngine::Vector3 right{ 1.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 up{ 0.0f, 1.0f, 0.0f };   // 付け根の向き（伸びる向きの逆）
		ArcanaEngine::Vector3 forward{ 0.0f, 0.0f, 1.0f };
		float length = 1.0f;              // 骨の長さ [m]（関節の位置・当たり判定の基準）
		float modelLength = 1.0f;         // モデルの縦の大きさ [m]（描画だけ）
		float thickness = 1.0f;           // 太さ（モデルの X・Z の拡大）
		ArcanaEngine::Vector3 modelRotate{};            // モデルの向きの補正（部品の右・上・前の軸まわり）[rad]。描画だけ
		ArcanaEngine::Vector3 modelOffset{};            // モデルの位置の補正（部品の右・上・前）[m]。描画だけ
		float colliderRadius = 0.7f;      // カプセルの半径 [m]
		float colliderLengthScale = 1.0f; // カプセルの全長 = 部品の長さ × これ
		float colliderShift = 0.0f;       // カプセルの中心を部品の中心から先の方へずらす [m]
	};
	/// <summary>部品の種類ごとの当たり判定（カプセル）の調整</summary>
	struct PieceCollider {
		float radius = 0.7f;       // 半径 [m]
		float lengthScale = 1.0f;  // 全長 = 部品の長さ × これ
		float shift = 0.0f;        // 中心を部品の中心から先の方へずらす [m]（負なら付け根の方へ）
	};
	/// <summary>部品の種類ごとのモデルの補正（右側の値。左は左右反転して使う）</summary>
	struct PieceAdjust {
		ArcanaEngine::Vector3 rotateDeg{};  // 向きの補正 [度]
		ArcanaEngine::Vector3 offset{};     // 位置の補正 [m]
		float   length = 1.0f; // モデルの縦の大きさ [m]（骨の長さとは別）
	};
	struct Arm {
		ArcanaEngine::IImGuiEditable* upper = nullptr; // 上腕：当たり判定・腕の体力を持つ（boss_upperarm_*）
		ArcanaEngine::IImGuiEditable* fore = nullptr;  // 前腕（拳込み）：当たり判定あり。受けた分は上腕へ（boss_forearm_*）
		int   lastHp = 0;                // 上腕の前回の体力
		int   foreLastHp = 0;            // 前腕の前回の体力
		bool  broken = false;
		float raise = 0.3f, swing = 0.0f;           // 今の構え
		float targetRaise = 0.3f, targetSwing = 0.0f;
		float smoothTime = 0.15f;
		bool  targetSet = false;
		bool  poseInit = false;          // 肘の位置を一度決めたか（最初は遅らせず置く）
		ArcanaEngine::Vector3 elbow{};                 // 肘（ワールド。遅れて付いてくる）
		ArcanaEngine::Vector3 fistPos{};               // 拳の中心（ワールド）
		PiecePose upperPose;
		PiecePose forePose;
	};
	struct Leg {
		ArcanaEngine::IImGuiEditable* leg = nullptr; // 当たり判定あり・壊れない（受けた分は本体へ）
		int lastHp = 0;
		PiecePose pose;
	};
	struct Debris {
		ArcanaEngine::IImGuiEditable* entity = nullptr;
		ArcanaEngine::Vector3 center{};          // 部品の中心（ワールド）
		ArcanaEngine::Vector3 velocity{};
		ArcanaEngine::Vector3 spinAxis{ 1.0f, 0.0f, 0.0f };
		float spin = 0.0f;         // 回る速さ [rad/秒]
		PiecePose pose;            // 向き・長さ・太さ（joint は center から毎フレーム求める）
		float life = 0.0f;
	};

	/// <summary>胴の座標系（右・上・前）で表した点をワールドへ移す</summary>
	/// <param name="local">胴の中心からのローカル位置 [m]</param>
	/// <returns>ワールド位置</returns>
	ArcanaEngine::Vector3 ToWorldPoint(const ArcanaEngine::Vector3& local) const;
	/// <summary>胴の座標系（右・上・前）で表した向きをワールドへ回す（平行移動なし）</summary>
	/// <param name="local">ローカルの向き</param>
	/// <returns>ワールドの向き</returns>
	ArcanaEngine::Vector3 ToWorldDir(const ArcanaEngine::Vector3& local) const;
	/// <summary>構えと振りから、肩から拳への単位方向を胴の座標系で求める（待機の外への開きも含む）</summary>
	/// <param name="side">左右どちらの腕か</param>
	/// <param name="raise">構え [ラジアン]</param>
	/// <param name="swing">振り [ラジアン]</param>
	/// <returns>胴の座標系での単位方向</returns>
	ArcanaEngine::Vector3 ArmDirLocal(Side side, float raise, float swing) const;
	/// <summary>肩の位置を胴の座標系で求める</summary>
	/// <param name="side">左右どちらの肩か</param>
	/// <returns>胴の中心からのローカル位置 [m]</returns>
	ArcanaEngine::Vector3 ShoulderLocal(Side side) const;
	/// <summary>腕を IK で解き、上腕・前腕の姿勢と拳の位置を決める</summary>
	/// <param name="side">左右どちらの腕か</param>
	/// <param name="dt">経過時間 [秒]（肘の遅れ）</param>
	void SolveArm(Side side, float dt);
	/// <summary>付け根・伸びる向き・前の目安から部品の姿勢を作る</summary>
	/// <param name="joint">付け根（ワールド）</param>
	/// <param name="dir">伸びる向き（単位ベクトル）</param>
	/// <param name="frontHint">前の目安（伸びる向きに直交させて使う）</param>
	/// <param name="length">長さ [m]</param>
	/// <param name="thickness">太さ</param>
	/// <returns>姿勢</returns>
	PiecePose MakePiecePose(const ArcanaEngine::Vector3& joint, const ArcanaEngine::Vector3& dir, const ArcanaEngine::Vector3& frontHint, float length, float thickness) const;
	/// <summary>モデルの補正と当たり判定の調整を姿勢に入れる（左は右の値を左右反転：位置の X と、Y・Z 軸まわりの回転の向きを逆にする）</summary>
	/// <param name="pose">入れる先の姿勢</param>
	/// <param name="adjust">右側の補正</param>
	/// <param name="collider">当たり判定の調整</param>
	/// <param name="side">左右どちらの部品か</param>
	void ApplyAdjust(PiecePose& pose, const PieceAdjust& adjust, const PieceCollider& collider, Side side) const;
	/// <summary>本体の当たり判定（OBB）に調整値を当てる</summary>
	void ApplyBodyCollider();
	/// <summary>骨（付け根・関節・部品の右・上・前の軸）を DebugDraw で描く（Debug だけ）</summary>
	void DrawBones() const;
	/// <summary>部品に姿勢を当てる（描画の行列・位置・カプセルの当たり判定）</summary>
	/// <param name="e">部品の実体</param>
	/// <param name="pose">姿勢</param>
	/// <param name="withCollider">当たり判定も合わせるなら true（破片は false）</param>
	static void ApplyPiecePose(ArcanaEngine::IImGuiEditable* e, const PiecePose& pose, bool withCollider);
	/// <summary>前回から部位が受けたダメージを本体へ入れる</summary>
	/// <param name="part">部位の実体</param>
	/// <param name="lastHp">前回の部位の体力（読んで、今の体力へ書き換える）</param>
	/// <param name="keepAlive">true なら部位の体力を満タンへ戻す（壊れない脚）</param>
	/// <returns>部位の今の体力</returns>
	int ForwardDamage(ArcanaEngine::IImGuiEditable* part, int& lastHp, bool keepAlive);
	/// <summary>前回から前腕が受けたダメージを上腕（腕の体力）へ入れ、前腕の体力を満タンへ戻す</summary>
	/// <param name="a">腕</param>
	void ForwardForeArmDamage(Arm& a);
	/// <summary>腕を壊す：エフェクトと音を出し、上腕と前腕を破片に置き換え、壊れた知らせを積む。もう壊れていれば何もしない</summary>
	/// <param name="side">左右どちらの腕か</param>
	void BreakArm(Side side);
	/// <summary>弾かれて落ちる見た目だけの破片を出す（部位と同じプレハブを出し、タグ・当たり判定・体力を外す）</summary>
	/// <param name="prefab">破片のプレハブ名</param>
	/// <param name="pose">出す時の姿勢</param>
	/// <param name="kick">初速 [m/秒]</param>
	void SpawnDebris(const std::string& prefab, const PiecePose& pose, const ArcanaEngine::Vector3& kick);
	/// <summary>破片を重力で落として回し、足場で止め、寿命が尽きたら消す</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateDebris(float dt);

	IBossRigHost* host_ = nullptr;
	ArcanaEngine::IImGuiEditable* body_ = nullptr;
	Arm arms_[2];
	Leg legs_[2];
	std::vector<Debris> debris_;
	struct Broken { Side side; ArcanaEngine::Vector3 pos; };
	std::vector<Broken> brokenQueue_;

	// 胴の向き・歩き
	ArcanaEngine::Vector3 bodyPos_{};
	ArcanaEngine::Vector3 prevBodyPos_{};
	float bodyYaw_ = 0.0f;
	bool  hasPrevBody_ = false;
	float walkPhase_ = 0.0f;
	float walkAmount_ = 0.0f; // 0..1（動いている間だけ足踏み）
	float time_ = 0.0f;
	float groundY_ = 0.0f;    // 胴の中心 − bodyHeight_（スポーン時に決める）

	// ----- 形（胴の中心から。m）-----
	float bodyHeight_      = 3.4f;  // 胴の中心の接地高さ（BossStagePart の bossHeight_ と同じ）
	float shoulderX_       = 2.2f;
	float shoulderY_       = 0.5f;
	float upperArmLength_  = 2.3f;  // 上腕の長さ（モデルは長さ 1 なのでこれが縦の拡大）
	float foreArmLength_   = 2.6f;  // 前腕（拳込み）の長さ
	float fistAlong_       = 0.85f; // 前腕のどこが拳の中心か（肘 0 〜 先端 1）
	float upperArmThickness_ = 2.0f; // 上腕の太さ（モデルの X・Z の拡大）
	float foreArmThickness_  = 2.2f; // 前腕の太さ
	float fistOffset_      = 4.0f;  // 肩から拳の中心まで（IK の目標。上腕＋前腕より短いと肘が曲がる）
	float hipX_            = 1.0f;
	float hipY_            = -1.0f;
	float legLength_       = 2.4f;  // 腰から足元
	float legThickness_    = 2.2f;  // 脚の太さ
	float armSplay_        = 0.3f;  // 待機で腕を外へ開く量
	ArcanaEngine::Vector3 elbowPole_{ 0.6f, -0.3f, -1.0f }; // 肘が向く向きの目安（胴の座標系・右腕。左は X を反転）
	// ----- 動き -----
	float idleRaise_       = 0.6f;  // 拳が床に付くくらい（下げると床にめり込む）
	float idleSwayAmp_     = 0.08f;
	float strideLength_    = 2.5f;  // 足踏み 1 周で進む距離 [m]
	float walkSwingAmp_    = 0.45f; // 脚の振り [rad]
	float fullWalkSpeed_   = 6.0f;  // 足踏みが最大になる移動の速さ [m/s]
	float elbowLagTime_    = 0.06f; // 肘が IK の位置へ寄る時間 [秒]（大きいほど前腕がしなる）
	float damageToBody_    = 1.0f;  // 部位が受けたダメージを本体へ入れる割合
	// ----- モデルの補正（向き・位置。当たり判定には効かない）-----
	// モデルの縦の大きさの最初の値は骨の長さ（upperArmLength_ 等）と同じ
	PieceAdjust upperArmAdjust_{ {}, {}, 2.3f };
	PieceAdjust foreArmAdjust_{ {}, {}, 2.6f };
	PieceAdjust legAdjust_{ {}, {}, 2.4f };
	// ----- 当たり判定（プレハブの値より優先する）-----
	PieceCollider upperArmCollider_{ 0.65f, 1.0f, 0.0f };
	PieceCollider foreArmCollider_{ 0.7f, 1.0f, 0.0f };
	PieceCollider legCollider_{ 0.7f, 1.0f, 0.0f };
	ArcanaEngine::Vector3 bodyHalfExtents_{ 2.2f, 2.25f, 1.2f };  // 本体の OBB の半幅 [m]
	ArcanaEngine::Vector3 bodyColliderOffset_{};                   // 本体の OBB の中心のずれ [m]
	bool showBones_ = false;                         // 骨を描く（Debug）
	// ----- 破片 -----
	float debrisGravity_   = 25.0f;
	float debrisLife_      = 4.0f;
};
