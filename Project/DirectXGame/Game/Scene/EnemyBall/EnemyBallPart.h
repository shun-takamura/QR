#pragma once
#include "Vector3.h"
#include "Scene/Beam/IPlayerBeamHost.h" // PlayerBeamHit
#include <cfloat>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class EnemyBarrierPart;
class IEnemyRigHost;
class EnemyRigPart;
class LaunchedEnemyPart;

/// <summary>
/// 打ち返せる弾（CreateBall の球・爆弾。27_EnemyModels.md §6、31_RailAction.md §2）。
///   Thrown    : 重力なしで、ゆっくり自機へ曲がりながら近づく（曲がる速さに上限があるので、動けば避けられる）
///   Reflected : 自機の近接が当たると打ち返され、速く飛ぶ（向きは ReflectAim）。敵に当たると大きなダメージ
/// 爆弾は fuseSec が尽きると爆発する（打ち返した後も時間は進む）。爆風は範囲の敵とほかの爆弾にも効く（誘爆）。
/// 打ち返す前の爆発は自機にだけ効き、打ち返した後（とそれが誘爆させた）爆発は敵にだけ効く。
/// shootable の爆弾は自機の射撃でも壊せる（その場で爆発して敵にだけ効く。打ち返しと違って雑魚は飛ばさない）。
/// orbitSec のある爆弾は、撃った敵のまわりを画面の奥行きの軸で回ってから自機へ飛ぶ（バリアの敵。31 番 §7）
/// 自機への当たりは StagePlayScene の被弾処理が FindPlayerHit で見る（ジャスト回避・ガード・バリアの対象）。
/// 処理された球（ConsumeHit）は砕けて消える（爆弾は爆発する）。寿命が尽きた・カメラから遠く離れた球も消える
/// </summary>
class EnemyBallPart {
public:
	using BallId = uint32_t;
	static constexpr BallId kInvalidBall = 0;
	// fuseSec がこの値なら爆発しない
	static constexpr float kNoFuse = -1.0f;
	// homingTurnRate がこの値なら調整値（turnRate）を使う
	static constexpr float kUseTuning = -1.0f;
	// aimAssistDeg の既定値 [度]
	static constexpr float kDefaultAimAssistDeg = 25.0f;

	/// <summary>打ち返せる弾の種類</summary>
	enum class BallKind { kBall, kBomb };
	/// <summary>打ち返した後の向きの決め方</summary>
	enum class ReflectAim {
		kOwner,         // 撃った敵へ曲がる（今の CreateBall）
		kPlayerFacing,  // 自機の攻撃の向きへ飛び、aimAssistDeg 以内の敵へ少し寄せる
		kLaunch,        // 吹っ飛ばした雑魚と同じく飛ぶ（LaunchedEnemyPart に渡す。当たった所で爆発し、爆風の雑魚も飛ばす）
	};
	/// <summary>打ち返した弾が最初に当たった物</summary>
	enum class ReflectTarget { kNone, kBoss, kEnemy, kBomb };

	/// <summary>弾を撃つときの指定（Throw はこれを既定値で呼ぶ）</summary>
	struct BallLaunchDesc {
		ArcanaEngine::IImGuiEditable* owner = nullptr;    // 撃った敵（kOwner のとき打ち返した弾が向かう先）
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };     // 出す位置（ワールド）
		ArcanaEngine::Vector3 velocity{ 0.0f, 0.0f, 0.0f }; // 初速（長さが自機へ迫る速さ）[m/秒]
		BallKind kind = BallKind::kBall;
		float fuseSec = kNoFuse;                           // 爆発までの時間 [秒]（kNoFuse で爆発しない。爆弾だけ見る）
		ReflectAim reflectAim = ReflectAim::kOwner;
		float aimAssistDeg = kDefaultAimAssistDeg;         // kPlayerFacing のとき、この角度以内の敵へ少し寄せる [度]
		std::string prefab;                                // 見た目（空なら調整値の ballPrefab / bombPrefab）
		float scale = 1.0f;                                // 見た目と当たりの大きさ
		float homingTurnRate = kUseTuning;                 // 打ち返す前に自機へ曲がる速さ [rad/秒]（kUseTuning で調整値）
		bool followCamera = true;                          // カメラ（レールの前進）と一緒に動かす（ボス戦は false）。調整値の followCamera も true のときだけ効く
		bool shootable = false;                            // 自機の射撃で壊せる（爆弾だけ見る。その場で爆発して敵に効く）
		float blastRadius = kUseTuning;                    // 自機の攻撃になった爆風の半径 [m]（kUseTuning で調整値）
		int blastDamage = -1;                              // 自機の攻撃になった爆風が敵に入れるダメージ（負なら調整値）
		float orbitSec = 0.0f;                             // 飛ぶ前に撃った敵のまわりを回る時間 [秒]（0 ならすぐ飛ぶ）
		float orbitRadius = 0.0f;                          // 回る円の半径 [m]
		float orbitAngle = 0.0f;                           // 回り始めの角度（画面の右が 0、上へ増える）[ラジアン]
		float orbitSpeed = 0.0f;                           // 回る速さ [rad/秒]
		float curveTurnRate = 0.0f;                        // 回り終わったら外側へ飛び出し、自機の方を向くまでこの速さで曲がる [rad/秒]（0 なら自機へまっすぐ）
		int shotHp = 0;                                    // 射撃への耐久（受けたダメージの合計がこれに届くと爆発する。0 なら 1 発）
		bool chainable = true;                             // ほかの弾の爆風で誘爆する（false でも吹っ飛んだ体の爆発では誘爆する）
	};

	/// <summary>打ち返した弾 1 つの結果（GetReflectHits。30 番のボスのダウン・33 番の緊張度が読む）</summary>
	struct ReflectHit {
		BallId id = kInvalidBall;
		BallKind kind = BallKind::kBall;
		ReflectTarget target = ReflectTarget::kNone;       // 最初に当たった物（寿命・遠すぎ・空中で爆発なら kNone）
		ArcanaEngine::IImGuiEditable* targetEntity = nullptr; // 当たった敵・ボスのダメージの持ち主（kBomb・kNone は nullptr）
		ArcanaEngine::IImGuiEditable* owner = nullptr;     // 撃った敵（もういなければ nullptr）
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };     // 終わった位置（当たった所・爆心）
		bool bossHit = false;                              // 直撃か爆風でボスにダメージを入れた
		int enemiesHit = 0;                                // ダメージを入れた雑魚の数（直撃＋爆風。ボスは数えない）
		int enemiesKilled = 0;                             // そのうち倒した数
		bool chained = false;                              // 打ち返した爆風で誘爆した爆弾（自分は打ち返されていない）
		bool launched = false;                             // kLaunch で飛ぶ体に渡した（倒した数は LaunchedEnemyPart::GetResults が数える）
	};

	/// <summary>自機に当たった球（爆風も含む）</summary>
	struct PlayerHit {
		BallId id = kInvalidBall;
		int damage = 0;
		ArcanaEngine::Vector3 sourcePos{ 0.0f, 0.0f, 0.0f };  // 球の位置・爆心（ガードの向き・ノックバックの元）
		ArcanaEngine::IImGuiEditable* attacker = nullptr;      // 投げた敵（ジャスト回避の演出の相手）
	};

	/// <summary>シーンへの窓口と、抱えた球の位置を聞く相手を受け取り、調整値を読む</summary>
	/// <param name="host">シーンへの窓口</param>
	/// <param name="rig">敵の部品（抱えた球の位置）</param>
	void Initialize(IEnemyRigHost* host, const EnemyRigPart* rig);
	/// <summary>打ち返した爆弾を飛ばす部品と、爆風を遮るバリアの部品をつなぐ（無ければ kLaunch は kPlayerFacing と同じ動き）</summary>
	/// <param name="launched">吹っ飛ばしの部品</param>
	/// <param name="barrier">バリアの敵の部品</param>
	void SetPartners(LaunchedEnemyPart* launched, EnemyBarrierPart* barrier);
	/// <summary>敵が抱えている球を投げる（抱えた球は小さくなり、EnemyRigPart が時間で抱え直す）。Launch を既定値で呼ぶ</summary>
	/// <param name="owner">投げる敵</param>
	/// <returns>投げたら true</returns>
	bool Throw(ArcanaEngine::IImGuiEditable* owner);
	/// <summary>打ち返せる弾を撃つ（ボスの爆弾・爆弾を撃つ雑魚など）</summary>
	/// <param name="desc">撃つ指定</param>
	/// <returns>撃った弾の番号。撃てなければ kInvalidBall</returns>
	BallId Launch(const BallLaunchDesc& desc);
	/// <summary>自機の攻撃の向きを受け取る（kPlayerFacing の打ち返しの向き）。シーンが Update の前に呼ぶ</summary>
	/// <param name="forward">攻撃の向き（ワールド）</param>
	void SetPlayerFacing(const ArcanaEngine::Vector3& forward);
	/// <summary>水面の高さを受け取る（敵のまわりを回ってから飛ぶ爆弾は、これより下へ潜らない）。シーンが Update の前に呼ぶ</summary>
	/// <param name="y">高さ（ワールド Y）。制限なしなら -FLT_MAX</param>
	void SetFloorY(float y) { floorY_ = y; }
	/// <summary>画面に映る広さを受け取る（外側へ飛び出した爆弾を画面の外へ出さない）。シーンが Update の前に呼ぶ</summary>
	/// <param name="tanHalfX">横の画角の半分の tan（0 なら抑えない）</param>
	/// <param name="tanHalfY">縦の画角の半分の tan（0 なら抑えない）</param>
	void SetViewExtent(float tanHalfX, float tanHalfY) {
		viewTanHalfX_ = tanHalfX;
		viewTanHalfY_ = tanHalfY;
	}
	/// <summary>球を進め、近接で打ち返す・打ち返した球を敵に当てる・爆弾を爆発させる・寿命で消す</summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void Update(float dt);
	/// <summary>全部消す（シーンの終わり・やり直し）</summary>
	void Clear();
	/// <summary>この番号の弾がまだ残っているか</summary>
	/// <param name="id">Launch が返した番号</param>
	/// <returns>残っていれば true</returns>
	bool IsBallAlive(BallId id) const;
	/// <summary>線分に重なっている、射撃で壊せる爆弾のうちいちばん手前を探す（自機の弾の当たり）</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="outRatio">当たる所の割合 0〜1</param>
	/// <returns>見つけた爆弾の番号。無ければ kInvalidBall</returns>
	BallId FindShootableOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, float& outRatio) const;
	/// <summary>爆弾に射撃のダメージを入れる（耐久が尽きたら次の Update で、自機の攻撃として爆発する）</summary>
	/// <param name="id">爆弾の番号</param>
	/// <param name="damage">射撃のダメージ</param>
	void Shoot(BallId id, int damage);
	/// <summary>線分に重なっている、射撃で壊せる爆弾の全部にダメージを入れる（貫通する弾・ビーム。同じ爆弾には一定の間隔でしか入れない）</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="damage">射撃のダメージ</param>
	void ShootAllOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, int damage);
	/// <summary>自機の攻撃の爆発に入った爆弾を誘爆させる（吹っ飛んだ体の爆発。chainDelay 後に自機の攻撃として爆発する）</summary>
	/// <param name="pos">爆心</param>
	/// <param name="radius">爆発の半径 [m]</param>
	void DetonateInRadius(const ArcanaEngine::Vector3& pos, float radius);
	/// <summary>この実体が球か（シーンの保存から外す）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>球なら true</returns>
	bool IsBallEntity(const ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>
	/// 最後の Update で終わった打ち返しの結果（打ち返した弾が当たった・爆発した・消えた）。
	/// 次の Update の最初に空になるので、読む側は毎フレーム 1 回読む（何か所から読んでもよい）
	/// </summary>
	/// <returns>結果の一覧</returns>
	const std::vector<ReflectHit>& GetReflectHits() const { return reflectHits_; }

	/// <summary>自機へ向かっている球と打ち返す前の爆風のうち、自機の当たり判定（カプセル）に重なっている最初の 1 つを探す</summary>
	/// <param name="capsuleCenter">自機のカプセルの中心</param>
	/// <param name="capsuleAxes">自機のカプセルの軸（[1] が長さの向き）</param>
	/// <param name="capsuleHeight">自機のカプセルの円柱部分の長さ [m]</param>
	/// <param name="capsuleRadius">自機のカプセルの半径 [m]</param>
	/// <param name="skipDodgeable">true なら見ない（ジャスト回避の無敵中。球は回避できる攻撃）</param>
	/// <param name="out">当たった球</param>
	/// <returns>当たっていれば true</returns>
	bool FindPlayerHit(const ArcanaEngine::Vector3& capsuleCenter, const ArcanaEngine::Vector3* capsuleAxes, float capsuleHeight, float capsuleRadius,
		bool skipDodgeable, PlayerHit& out) const;
	/// <summary>当たった・避けられた・守られた球を砕いて消す（爆弾はその場で爆発する。爆風は二度当たらない）</summary>
	/// <param name="id">球の番号</param>
	void ConsumeHit(BallId id);
	/// <summary>
	/// 自機のビーム（太さのある線分）が投げた球に重なっていたら、効かないことを見せる火花を出す（球は消えない）。
	/// 同じ球には guardSparkInterval_ おきにしか出さない
	/// </summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	void SparkOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius);
	/// <summary>投げた球（打ち返す前）のうち、この球の判定に届く一番近いものを探す（近接のレティクルの切り替え）</summary>
	/// <param name="center">判定の球の中心</param>
	/// <param name="reach">判定の球の半径 [m]</param>
	/// <param name="outPos">見つけた球の位置（nullptr なら書かない）</param>
	/// <param name="outRadius">見つけた球の当たりの半径 [m]（nullptr なら書かない）</param>
	/// <returns>届く球があれば true</returns>
	bool FindThrownBallInReach(const ArcanaEngine::Vector3& center, float reach, ArcanaEngine::Vector3* outPos, float* outRadius) const;

	/// <summary>調整値を JSON から読む</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;
	/// <summary>調整値の ImGui（Debug だけ）。テスト用の爆弾を撃つボタンもここ</summary>
	void OnImGui();

private:
	enum class State { kThrown, kReflected };

	struct Ball {
		BallId id = kInvalidBall;
		ArcanaEngine::IImGuiEditable* entity = nullptr;
		ArcanaEngine::IImGuiEditable* owner = nullptr;   // 投げた敵（kOwner で打ち返した球が向かう先）
		State state = State::kThrown;
		BallKind kind = BallKind::kBall;
		ReflectAim reflectAim = ReflectAim::kOwner;
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 velocity{ 0.0f, 0.0f, 0.0f };
		float speed = 0.0f;                // 打ち返す前の速さ [m/秒]
		float homingTurnRate = kUseTuning; // 打ち返す前に自機へ曲がる速さ [rad/秒]
		float aimAssistDeg = kDefaultAimAssistDeg;
		bool followCamera = true;
		bool holdsOwnerRig = false;        // Throw で出した（消えたら投げた敵に抱え直させる）
		bool hasFuse = false;              // 爆弾の時間が進んでいる
		float fuse = 0.0f;                 // 爆発までの残り [秒]
		bool playerOwned = false;          // 自機の攻撃（打ち返した・打ち返した爆風で誘爆した）
		bool chained = false;              // ほかの爆風で誘爆した
		ArcanaEngine::IImGuiEditable* assistTarget = nullptr; // kPlayerFacing で寄せる敵
		float life = 0.0f;
		float scale = 1.0f;
		ArcanaEngine::Vector3 spin{ 0.0f, 0.0f, 0.0f };  // 見た目の回転（オイラー角）[ラジアン]
		float guardSparkTimer = 0.0f;      // ビームの火花を次に出せるまで [秒]
		// 打ち返した結果（Break で ReflectHit にする）
		ReflectTarget target = ReflectTarget::kNone;
		ArcanaEngine::IImGuiEditable* targetEntity = nullptr;
		bool bossHit = false;
		int enemiesHit = 0;
		int enemiesKilled = 0;
		bool shootable = false;            // 自機の射撃で壊せる
		bool shot = false;                 // 射撃で壊した（その誘爆も。打ち返しより弱い爆風になる）
		bool launched = false;             // kLaunch で飛ぶ体に渡した
		float blastRadius = kUseTuning;    // 自機の攻撃になった爆風の半径 [m]
		int blastDamage = -1;              // 自機の攻撃になった爆風のダメージ
		float orbitTimer = 0.0f;           // 撃った敵のまわりを回る残り [秒]
		float orbitRadius = 0.0f;
		float orbitAngle = 0.0f;           // 今の角度 [ラジアン]
		float orbitSpeed = 0.0f;           // [rad/秒]
		float curveTurnRate = 0.0f;        // 外側へ飛び出した後、自機の方へ曲がる速さ [rad/秒]
		bool curving = false;              // 外側へ飛び出して曲がっている途中
		int shotHp = 0;                    // 射撃への残りの耐久
		float pierceTimer = 0.0f;          // 貫通する弾・ビームのダメージを次に入れるまで [秒]
		bool chainable = true;             // ほかの弾の爆風で誘爆する
		bool dead = false;
	};

	/// <summary>打ち返す前の爆弾の爆風（自機にだけ効く。この Update の間だけ残る）</summary>
	struct Blast {
		BallId id = kInvalidBall;
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };
		float radius = 0.0f;
		int damage = 0;
		ArcanaEngine::IImGuiEditable* attacker = nullptr;
		bool consumed = false;
	};

	/// <summary>球を砕いて消す（エフェクトを出す）。自機の攻撃だった球は ReflectHit を残す</summary>
	/// <param name="b">球</param>
	/// <param name="effect">出すエフェクト名（空なら出さない）</param>
	void Break(Ball& b, const std::string& effect);
	/// <summary>爆弾を爆発させる（範囲ダメージ・誘爆・エフェクト）して消す</summary>
	/// <param name="b">爆弾</param>
	/// <param name="directTarget">爆発のきっかけになった物（時間切れなら kNone）</param>
	/// <param name="directEntity">きっかけになった敵・ボスのダメージの持ち主（無ければ nullptr）</param>
	/// <param name="hurtsPlayer">打ち返す前の爆風を自機へ当てるか（自機に触れて爆発した時は false＝二度当てない）</param>
	void Explode(Ball& b, ReflectTarget directTarget, ArcanaEngine::IImGuiEditable* directEntity, bool hurtsPlayer);
	/// <summary>自機の攻撃として敵に入れたダメージを、球の結果に数える</summary>
	/// <param name="b">球</param>
	/// <param name="hit">ダメージを入れた敵</param>
	void RecordDamage(Ball& b, const PlayerBeamHit& hit);
	/// <summary>投げた敵に「球が残っていない」と伝え、抱え直しを始めさせる</summary>
	/// <param name="b">消える球</param>
	void ReleaseOwner(Ball& b);
	/// <summary>撃った敵のまわりを 1 フレーム回す。時間が来たら自機へ飛ばし始める</summary>
	/// <param name="b">回っている球（撃った敵が生きていること）</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateOrbit(Ball& b, float dt);
	/// <summary>カメラの右と上の向き（画面の奥行きの軸で回す円の面）を求める</summary>
	/// <param name="outRight">右（単位ベクトル）</param>
	/// <param name="outUp">上（単位ベクトル）</param>
	void GetCameraPlane(ArcanaEngine::Vector3& outRight, ArcanaEngine::Vector3& outUp) const;
	/// <summary>画面の端に近い時、外へ進む分の速度を弱める（端で 0。自機へ向かう分は残るので、端に沿って曲がる）</summary>
	/// <param name="b">曲がっている途中の爆弾</param>
	void DampTowardViewEdge(Ball& b) const;
	/// <summary>射撃で壊せる爆弾が線分に重なっているか</summary>
	/// <param name="b">球</param>
	/// <param name="from">線分の始点</param>
	/// <param name="d">線分の始点から終点（長さがあること）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="outRatio">いちばん近い所の割合 0〜1</param>
	/// <returns>重なっていれば true</returns>
	bool OverlapsShot(const Ball& b, const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& d, float radius, float& outRatio) const;
	/// <summary>射撃のダメージを入れる。耐久が残れば火花だけ、尽きたら次の Update で爆発させる</summary>
	/// <param name="b">射撃で壊せる爆弾</param>
	/// <param name="damage">射撃のダメージ</param>
	void DamageByShot(Ball& b, int damage);
	/// <summary>爆風の半径（打ち返す前・打ち返した・射撃で壊した、で変わる）</summary>
	/// <param name="b">爆弾</param>
	/// <returns>半径 [m]</returns>
	float BlastRadiusOf(const Ball& b) const;
	/// <summary>自機の攻撃になった爆風が敵に入れるダメージ</summary>
	/// <param name="b">爆弾</param>
	/// <returns>ダメージ</returns>
	int BlastDamageOf(const Ball& b) const;
	/// <summary>kLaunch の爆弾を飛ぶ体にして LaunchedEnemyPart へ渡す</summary>
	/// <param name="b">打ち返した爆弾</param>
	/// <returns>渡したら true（弾は消してよい）</returns>
	bool HandOverToLaunched(const Ball& b);
	/// <summary>近接の判定が球に重なっているか</summary>
	/// <param name="b">球</param>
	/// <returns>重なっていれば true</returns>
	bool TouchesPlayerMelee(const Ball& b) const;
	/// <summary>近接が当たった球を打ち返す（向き・寄せる敵を決め、エフェクトと音を出す）</summary>
	/// <param name="b">球</param>
	/// <param name="cur">打ち返す前の進む向き（単位ベクトル）</param>
	void Reflect(Ball& b, const ArcanaEngine::Vector3& cur);
	/// <summary>kPlayerFacing で寄せる敵を探す（向きから aimAssistDeg 以内・aimAssistRange_ 以内で、いちばん角度の近い敵）</summary>
	/// <param name="b">球</param>
	/// <param name="facing">飛ばす向き（単位ベクトル）</param>
	/// <returns>寄せる敵。いなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* FindAssistTarget(const Ball& b, const ArcanaEngine::Vector3& facing) const;
	/// <summary>線分に重なっている、打ち返す前の爆弾を探す（打ち返した弾が当たる）</summary>
	/// <param name="from">線分の始点</param>
	/// <param name="to">線分の終点</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="self">自分（探さない）</param>
	/// <returns>見つけた爆弾。無ければ nullptr</returns>
	Ball* FindThrownBombOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, BallId self);
	/// <summary>実体がまだいて、HP が尽きていないか</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>生きていれば true</returns>
	bool IsAliveTarget(ArcanaEngine::IImGuiEditable* e) const;
#ifdef _DEBUG
	/// <summary>テスト用の爆弾をカメラの前から自機へ撃つ（Debug の ImGui のボタン）</summary>
	void LaunchTestBombs();
	/// <summary>テスト用の止まる爆弾を、自機の前に水平の円形に置く（ボスが周りに置く爆弾の形。Debug の ImGui のボタン）</summary>
	void LaunchTestRing();
#endif

	IEnemyRigHost* host_ = nullptr;
	const EnemyRigPart* rig_ = nullptr;
	LaunchedEnemyPart* launched_ = nullptr; // kLaunch で打ち返した爆弾を渡す
	EnemyBarrierPart* barrier_ = nullptr;   // 爆風・打ち返した弾を遮るバリア
	std::vector<Ball> balls_;
	std::vector<Blast> blasts_;
	std::vector<ReflectHit> reflectHits_;
	std::vector<PlayerBeamHit> blastHits_; // 爆風の当たりを集める作業用
	std::unordered_set<const ArcanaEngine::IImGuiEditable*> entities_;
	BallId nextId_ = 1;
	ArcanaEngine::Vector3 prevCamPos_ = { 0.0f, 0.0f, 0.0f }; // 前のフレームのカメラの位置（カメラが進んだ分を求める）
	bool hasPrevCamPos_ = false;
	ArcanaEngine::Vector3 playerFacing_ = { 0.0f, 0.0f, 1.0f }; // 自機の攻撃の向き（SetPlayerFacing）
	bool hasPlayerFacing_ = false;
	float floorY_ = -FLT_MAX; // 回ってから飛ぶ爆弾の高さの下限（SetFloorY）
	float viewTanHalfX_ = 0.0f; // 画角の半分の tan（SetViewExtent）
	float viewTanHalfY_ = 0.0f;

	// ----- 調整値（Tuning/EnemyBall.json）-----
	std::string ballPrefab_ = "createball_ball";
	float speed_ = 7.0f;             // 投げた球の速さ [m/秒]（followCamera_ なら画面の中で自機へ迫る速さ）
	bool followCamera_ = true;       // 投げた球をカメラ（レールの前進）と一緒に動かす。false だと前進の速さが迫る速さに足される
	float turnRate_ = 1.8f;          // 投げた球が自機へ曲がる速さ [rad/秒]（動けば避けられる程度）
	float behindCameraMargin_ = 2.0f; // 投げた球がカメラの後ろへこれだけ抜けたら消す [m]
	float radius_ = 0.6f;            // 当たりの半径 [m]（見た目の大きさに掛ける）
	int damage_ = 15;                // 自機に当たった時のダメージ
	float life_ = 12.0f;             // 寿命 [秒]
	float despawnDistance_ = 400.0f; // カメラからこれより離れたら消す [m]
	float reflectSpeed_ = 70.0f;     // 打ち返した球の速さ [m/秒]
	float reflectTurnRate_ = 10.0f;  // 打ち返した球が敵へ曲がる速さ [rad/秒]（kOwner）
	int reflectDamage_ = 400;        // 打ち返した球が敵に当たった時のダメージ
	float spinSpeed_ = 4.0f;         // 見た目の回る速さ [rad/秒]
	std::string reflectEffect_ = "MeleeHit_Heavy"; // 打ち返した瞬間
	std::string hitEnemyEffect_ = "Explosion_00";  // 打ち返した球が敵に当たった時
	std::string breakEffect_ = "Hit_Small";        // 自機に当たった・寿命で消えた時
	std::string guardEffect_ = "GuardSpark";       // ビームが当たっても効かない時（弾の時はプレハブの "guard" スロット）
	float guardSparkInterval_ = 0.25f;             // ビームの火花を同じ球に出す間隔 [秒]
	// 打ち返しの向きの寄せ（kPlayerFacing）
	float aimAssistRange_ = 80.0f;   // これより遠い敵へは寄せない [m]
	float assistTurnRate_ = 3.0f;    // 寄せる敵へ曲がる速さ [rad/秒]（kOwner の reflectTurnRate より弱く）
	// 爆弾
	std::string bombPrefab_ = "createball_ball"; // 爆弾の見た目（指定の無い時。ボス戦もこれ）
	float bombFuseSec_ = 4.0f;       // テストの爆弾の爆発までの時間 [秒]（撃つ側が fuseSec を決める）
	float explosionRadius_ = 4.0f;   // 爆風の半径 [m]
	int explosionDamage_ = 300;      // 打ち返した爆風が敵に入れるダメージ
	int explosionPlayerDamage_ = 25; // 打ち返す前の爆弾が自機に入れるダメージ（触れた時・爆風）
	std::string explodeEffect_ = "Explosion_00"; // 爆発のエフェクト
	std::string explodeSound_ = "se_explode";    // 爆発の音（空なら鳴らさない）
	float chainDelay_ = 0.1f;        // 爆風に入った爆弾が誘爆するまで [秒]（連なって見える）
	// CreateBall が投げる物（Throw）
	std::string throwBombPrefab_ = "enemy_bomb"; // 投げる爆弾の見た目（打ち返せる・撃てる合図の赤橙）
	bool throwBomb_ = true;          // 爆弾を投げる（false なら前の球。撃った敵へ曲がって打ち返る）
	bool throwLaunch_ = true;        // 投げた爆弾の打ち返しを kLaunch にする（false なら撃った敵へ曲がる kOwner）
	float launchPower_ = 1.5f;       // kLaunch の飛ぶ強さ（LaunchedEnemy.json の speed × これが速さ）
	int launchDamage_ = 120;         // kLaunch の体のダメージ（当たった敵と爆風。連鎖の元にもなる）
	int shotDamage_ = 40;            // 射撃で壊した爆風のダメージ（打ち返しより弱く）
	float shotRadius_ = 3.0f;        // 射撃で壊した爆風の半径 [m]

#ifdef _DEBUG
	// ----- テストの爆弾（ImGui だけ。保存しない）-----
	int testReflectAim_ = static_cast<int>(ReflectAim::kPlayerFacing);
	bool testShootable_ = false;    // テストの爆弾を射撃で壊せるようにする
	int testBombCount_ = 1;
	int testRingCount_ = 6;         // 円形に置く数
	float testRingRadius_ = 4.0f;   // 円の半径 [m]
	bool testRingFollowCamera_ = true; // カメラと一緒に動かす（レール中は前進で置いていかれないように ON）
	ReflectHit lastReflectHit_;     // 最後の打ち返しの結果（確認用の表示）
	bool hasLastReflectHit_ = false;
#endif
};
