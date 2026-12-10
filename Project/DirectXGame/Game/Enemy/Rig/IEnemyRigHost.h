#pragma once
#include "Vector3.h"
#include "Scene/Beam/IPlayerBeamHost.h" // PlayerBeamHit
#include <functional>
#include <string>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

/// <summary>
/// 敵の部品（EnemyRigPart）・敵のビーム（EnemyBeamPart）・CreateBall の球（EnemyBallPart）がシーンへ頼むことだけを並べた窓口
/// （IPlayerBeamHost と同じ流儀。27_EnemyModels.md §1）。StagePlayScene が private に実装する
/// </summary>
class IEnemyRigHost {
public:
	virtual ~IEnemyRigHost() = default;

	/// <summary>部品・球の実体をプレハブから出す</summary>
	/// <param name="prefab">プレハブ名</param>
	/// <param name="pos">出す位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	virtual ArcanaEngine::IImGuiEditable* SpawnRigEntity(const std::string& prefab, const ArcanaEngine::Vector3& pos) = 0;
	/// <summary>部品・球の実体を消す</summary>
	/// <param name="e">消す実体</param>
	virtual void DestroyRigEntity(ArcanaEngine::IImGuiEditable* e) = 0;
	/// <summary>実体がまだシーンにいるか</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>いれば true</returns>
	virtual bool IsRigEntityAlive(ArcanaEngine::IImGuiEditable* e) const = 0;
	/// <summary>いま出ている敵（Enemy タグ）を集める</summary>
	/// <param name="out">追加する先</param>
	virtual void CollectRigEnemies(std::vector<ArcanaEngine::IImGuiEditable*>& out) = 0;
	/// <summary>近くの地形・置物の面のうち、いちばん近い点と面の向きを探す（Turret の吸着）</summary>
	/// <param name="pos">探す中心（ワールド）</param>
	/// <param name="maxDistance">これより遠い面は探さない [m]</param>
	/// <param name="outPoint">面の上のいちばん近い点</param>
	/// <param name="outNormal">その面の外向きの向き（単位ベクトル）</param>
	/// <returns>見つかれば true</returns>
	virtual bool FindNearestSurface(const ArcanaEngine::Vector3& pos, float maxDistance, ArcanaEngine::Vector3& outPoint, ArcanaEngine::Vector3& outNormal) = 0;
	/// <summary>自機の当たり判定の中心（敵が狙う所）</summary>
	/// <returns>ワールド位置。自機がいなければ原点</returns>
	virtual ArcanaEngine::Vector3 GetRigPlayerAimPoint() const = 0;
	/// <summary>カメラの位置（後ろへ抜けた球を消す判定に使う）</summary>
	/// <returns>ワールド位置</returns>
	virtual ArcanaEngine::Vector3 GetRigCameraPos() const = 0;
	/// <summary>カメラの前方向（後ろへ抜けた球を消す判定に使う）</summary>
	/// <returns>ワールドの単位ベクトル</returns>
	virtual ArcanaEngine::Vector3 GetRigCameraForward() const = 0;
	/// <summary>自機の近接（1 段目）が届く範囲の球。レティクルの「近接で届く」表示と同じもの</summary>
	/// <param name="outCenter">球の中心（ワールド）</param>
	/// <param name="outRadius">球の半径 [m]</param>
	/// <returns>求められたら true</returns>
	virtual bool GetRigPlayerMeleeReach(ArcanaEngine::Vector3& outCenter, float& outRadius) const = 0;
	/// <summary>出ている自機の近接の判定を 1 つずつ渡す</summary>
	/// <param name="fn">判定ごとに呼ぶ関数</param>
	virtual void ForEachRigPlayerMelee(const std::function<void(ArcanaEngine::IImGuiEditable* melee)>& fn) = 0;
	/// <summary>太さのある線分に重なっている敵（Enemy / Boss）を集める（打ち返した球の当たり）</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="out">当たった敵を追加する先</param>
	virtual void CollectRigEnemiesOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, std::vector<PlayerBeamHit>& out) = 0;
	/// <summary>自機の攻撃として敵にダメージを入れ、ヒットエフェクトを出す（打ち返した球）</summary>
	/// <param name="hit">当たった敵</param>
	/// <param name="damage">入れるダメージ</param>
	/// <param name="hitEffect">当たった所に出すエフェクト名（空なら出さない）</param>
	virtual void DamageRigEnemy(const PlayerBeamHit& hit, int damage, const std::string& hitEffect) = 0;
	/// <summary>あるプレハブから出た実体を 1 つずつ渡す（質感の調整をその場で見せる）</summary>
	/// <param name="prefab">プレハブ名</param>
	/// <param name="fn">実体ごとに呼ぶ関数</param>
	virtual void ForEachRigEntityOfPrefab(const std::string& prefab, const std::function<void(ArcanaEngine::IImGuiEditable* e)>& fn) = 0;
};
