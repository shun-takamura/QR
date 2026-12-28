#pragma once
#include "Vector3.h"
#include "Vector4.h"
#include "Scene/EnemyBall/EnemyBallPart.h"
#include <string>
#include <unordered_set>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class IEnemyRigHost;

/// <summary>
/// バリアの敵（31_RailAction.md §7 S4）。enemyPrefab の敵の前（自機側）に、横長で敵の方へ曲がった長方形のバリアを張る。
///   - 形は「敵より後ろに中心がある大きな球」の一部を横長に切り出した面（真ん中が自機側へせり出し、端が敵の方へ曲がる）
///   - 自機側から通れるのは貫通射撃（ビーム）だけ。普通の弾・飛ぶ斬撃・打ち返した爆弾・吹っ飛んだ雑魚は面で止まる
///   - バリアへのダメージは射撃と貫通射撃が低く、近接・爆弾・爆発が高い（特攻）。割れたら戻らない
///   - 爆弾を敵のまわりに作り、画面の奥行きの軸で回してから一斉に自機へ飛ばす。バリアは縦に低いので、
///     敵の上下に来た爆弾は撃てる（爆発して敵に大きなダメージ。爆弾の動きと当たりは EnemyBallPart）
/// 面の当たりは式で求める（弾は 1 フレームに 10m 以上進むので、重なりの判定では抜ける）。板は見た目と近接の当たりに使う。
/// 敵の移動は画面内停止型（HoverStationCommand）に任せる。調整値は Resources/Json/Tuning/EnemyBarrier.json
/// </summary>
class EnemyBarrierPart {
public:
	/// <summary>バリアに当たった攻撃の種類（ダメージの倍率が変わる）</summary>
	enum class HitKind {
		kShot,   // 射撃（普通の弾・貫通する弾）
		kMelee,  // 近接・飛ぶ斬撃（特攻）
	};

	/// <summary>シーンへの窓口と、爆弾を撃つ相手を受け取り、調整値を読む</summary>
	/// <param name="host">シーンへの窓口</param>
	/// <param name="ball">爆弾を撃つ部品</param>
	void Initialize(IEnemyRigHost* host, EnemyBallPart* ball);
	/// <summary>いま出ている近接の技の威力を受け取る（近接がバリアに当たった時のダメージの元）。シーンが Update の前に呼ぶ</summary>
	/// <param name="damage">攻撃力 × 技の倍率</param>
	void SetMeleeDamage(int damage) { meleeDamage_ = damage; }
	/// <summary>バリアを敵に付けて動かし、近接の当たりを見て、割れたバリアを消し、爆弾を作る</summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void Update(float dt);
	/// <summary>全部消す（シーンの終わり・やり直し・死亡演出）</summary>
	void Clear();

	/// <summary>線分が自機側から敵の側へバリアの面を抜ける所を探す（いちばん手前のバリア）</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="outRatio">抜ける所の割合 0〜1（nullptr なら書かない）</param>
	/// <returns>抜けるなら true</returns>
	bool FindBlock(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, float* outRatio) const;
	/// <summary>線分が最初に抜けるバリアにダメージを入れ、弾かれた火花を出す</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="damage">攻撃のダメージ（種類ごとの倍率を掛ける前）</param>
	/// <param name="kind">攻撃の種類</param>
	void HitOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, int damage, HitKind kind);
	/// <summary>自機のビーム（貫通射撃）が抜けているバリアに、beamInterval おきに低いダメージを入れる。毎フレーム呼んでよい</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	void HitByBeam(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius);
	/// <summary>自機の攻撃の爆発が届くバリア全部にダメージを入れる（特攻）</summary>
	/// <param name="pos">爆心</param>
	/// <param name="radius">爆発の半径 [m]</param>
	/// <param name="damage">爆発のダメージ（倍率を掛ける前）</param>
	void HitByBlast(const ArcanaEngine::Vector3& pos, float radius, int damage);

	/// <summary>調整値を JSON から読む</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;
	/// <summary>EnemyBarrier.json のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整値とバリアの耐久の ImGui（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>バリア 1 つ（バリアの敵 1 体に 1 つ）</summary>
	struct Barrier {
		ArcanaEngine::IImGuiEditable* owner = nullptr;
		std::vector<ArcanaEngine::IImGuiEditable*> tiles;  // 面に並べた板（見た目）
		ArcanaEngine::Vector3 center{ 0.0f, 0.0f, 0.0f };   // 面を切り出した球の中心（敵より後ろ）
		ArcanaEngine::Vector3 right{ 1.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 up{ 0.0f, 1.0f, 0.0f };
		ArcanaEngine::Vector3 forward{ 0.0f, 0.0f, -1.0f }; // 自機の方
		float hp = 0.0f;
		bool broken = false;                               // 割れた（もう張らない）
		float beamTimer = 0.0f;                            // 次にビームのダメージを入れるまで [秒]
		float volleyTimer = 0.0f;                          // 次の爆弾を作るまで [秒]
		std::vector<EnemyBallPart::BallId> bombs;          // 作った爆弾（全部なくなるまで次を作らない）
		std::unordered_set<const ArcanaEngine::IImGuiEditable*> meleeHits; // もう当たった近接の判定（1 つの判定で 1 回）
	};

	/// <summary>新しく出たバリアの敵にバリアを付ける</summary>
	/// <param name="owner">バリアの敵</param>
	void Attach(ArcanaEngine::IImGuiEditable* owner);
	/// <summary>敵の位置と自機の方向から、面を切り出す球と向きを決め、板を並べる</summary>
	/// <param name="b">バリア</param>
	void Pose(Barrier& b);
	/// <summary>面の上の点の向き（球の中心から）を、横と縦の角度から求める</summary>
	/// <param name="b">バリア</param>
	/// <param name="yaw">横の角度 [ラジアン]</param>
	/// <param name="pitch">縦の角度 [ラジアン]</param>
	/// <returns>単位ベクトル</returns>
	static ArcanaEngine::Vector3 DirectionOnSurface(const Barrier& b, float yaw, float pitch);
	/// <summary>面の広がりの半分の角度（横・縦）を求める</summary>
	/// <param name="outYaw">横 [ラジアン]</param>
	/// <param name="outPitch">縦 [ラジアン]</param>
	void GetHalfAngles(float& outYaw, float& outPitch) const;
	/// <summary>線分が 1 つのバリアの面を外（自機側）から中へ抜ける所を求める</summary>
	/// <param name="b">バリア</param>
	/// <param name="from">線分の始点</param>
	/// <param name="to">線分の終点</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="outRatio">抜ける所の割合 0〜1</param>
	/// <returns>抜けるなら true</returns>
	bool Crosses(const Barrier& b, const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, float& outRatio) const;
	/// <summary>線分が最初に抜けるバリアの番号を探す</summary>
	/// <param name="from">線分の始点</param>
	/// <param name="to">線分の終点</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="outRatio">抜ける所の割合 0〜1</param>
	/// <returns>番号（barriers_ の添字）。無ければ -1</returns>
	int FindFirstCrossed(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, float& outRatio) const;
	/// <summary>面の上で、点にいちばん近い所を求める</summary>
	/// <param name="b">バリア</param>
	/// <param name="p">点</param>
	/// <returns>面の上の点</returns>
	ArcanaEngine::Vector3 ClosestPoint(const Barrier& b, const ArcanaEngine::Vector3& p) const;
	/// <summary>近接の判定が板に重なっていたらダメージを入れる（1 つの判定で 1 回）</summary>
	/// <param name="b">バリア</param>
	void HitByMelee(Barrier& b);
	/// <summary>爆弾が全部なくなってから間隔を数え、敵のまわりに爆弾を作る</summary>
	/// <param name="b">バリア</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateVolley(Barrier& b, float dt);
	/// <summary>板を消す</summary>
	/// <param name="b">バリア</param>
	void DestroyTiles(Barrier& b);
	/// <summary>板を必要な数だけ出し直す</summary>
	/// <param name="b">バリア</param>
	void SpawnTiles(Barrier& b);
	/// <summary>板の縦横の大きさ（すき間を引いた物）</summary>
	/// <returns>x＝横 / y＝縦 / z＝厚み [m]</returns>
	ArcanaEngine::Vector3 TileSize() const;

	IEnemyRigHost* host_ = nullptr;
	EnemyBallPart* ball_ = nullptr;
	std::vector<Barrier> barriers_;
	std::vector<ArcanaEngine::IImGuiEditable*> enemiesScratch_; // 敵を集める作業用
	int meleeDamage_ = 0;

	// ----- 調整値（Tuning/EnemyBarrier.json）-----
	std::string enemyPrefab_ = "barrier_enemy"; // バリアを張る敵のプレハブ名
	std::string bombPrefab_ = "enemy_bomb";     // 回して飛ばす爆弾のプレハブ名
	std::string shellPrefab_ = "barrier_shell"; // バリアの板のプレハブ名
	// 形
	float width_ = 14.0f;             // 横の長さ（面に沿って）[m]
	float height_ = 5.0f;             // 縦の長さ（面に沿って）[m]。低くすると上下の爆弾が撃ちやすい
	float frontDistance_ = 4.0f;      // 敵から面の真ん中までの距離 [m]
	float curveRadius_ = 12.0f;       // 曲がりの半径 [m]（小さいほど端が敵の方へ強く曲がる）
	int tileColumns_ = 5;             // 板の横の数
	int tileRows_ = 3;                // 板の縦の数
	float tileGap_ = 0.12f;           // 板のすき間 [m]
	float tileThickness_ = 0.12f;     // 板の厚み [m]
	ArcanaEngine::Vector4 fullColor_{ 0.25f, 0.8f, 1.0f, 0.35f }; // 耐久が満タンの色
	ArcanaEngine::Vector4 weakColor_{ 1.0f, 0.3f, 0.2f, 0.35f };  // 割れる寸前の色
	// 耐久
	float maxHp_ = 300.0f;            // 耐久
	float shotDamageRate_ = 0.2f;     // 射撃のダメージ × これ（低い）
	float meleeDamageRate_ = 2.0f;    // 近接・飛ぶ斬撃のダメージ × これ（特攻）
	float blastDamageRate_ = 4.5f;    // 爆発のダメージ × これ（特攻）
	float beamDamage_ = 3.0f;         // 貫通射撃（ビーム）の 1 回のダメージ（低い）
	float beamInterval_ = 0.1f;       // ビームのダメージの間隔 [秒]
	std::string guardEffect_ = "GuardSpark";   // 弾かれた所のエフェクト
	std::string guardSound_ = "se_hit";        // 弾かれた音
	std::string breakEffect_ = "Explosion_00"; // 割れた時のエフェクト（面の真ん中）
	std::string breakSound_ = "se_explode";    // 割れた時の音
	// 爆弾
	int bombCount_ = 5;               // 一度に作る数
	float firstVolleyDelay_ = 2.0f;   // 出てから最初の爆弾を作るまで [秒]
	float volleyInterval_ = 3.0f;     // 爆弾が全部なくなってから次を作るまで [秒]
	float attackMaxDistance_ = 60.0f; // カメラからこれより遠い時（逃げている時）は作らない [m]
	float orbitSec_ = 3.0f;           // 回してから最初の 1 個を飛ばすまで [秒]
	float launchInterval_ = 0.6f;     // 次の 1 個を飛ばすまで [秒]（待っている間は回り続ける）
	float launchStartDeg_ = 90.0f;    // 最初の 1 個が飛び出す向き [度]（画面の右が 0、上が 90）
	float launchStepDeg_ = -90.0f;    // 次の 1 個の向きをずらす角度 [度]
	float orbitRadius_ = 4.0f;        // 回る円の半径 [m]
	float orbitDegPerSec_ = 90.0f;    // 回る速さ [度/秒]
	float bombSpeed_ = 14.0f;         // 飛ばす速さ [m/秒]
	float bombCurveTurnRate_ = 2.8f;  // 外側へ飛び出してから自機の方へ曲がる速さ [rad/秒]（小さいほど大きくふくらむ。0 ならまっすぐ）
	float bombTurnRate_ = 1.2f;       // 曲がり終わった後に自機を追う速さ [rad/秒]
	int bombHp_ = 40;                 // 爆弾の射撃への耐久
	float bombScale_ = 1.5f;          // 爆弾の大きさ
	float bombBlastRadius_ = 4.2f;    // 撃って爆発させた時の爆風の半径 [m]（回る円の半径から敵に届く大きさにする）
	int bombBlastDamage_ = 150;       // 撃って爆発させた時に敵へ入るダメージ
};
