#pragma once
#include "Vector3.h"
#include "Frustum.h"

#include <string>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class GameScene;

/// <summary>
/// コマンドの Update に渡すコンテキスト。
/// コマンドは out 系フィールドに書き込み、EnemyController が毎フレーム吸収する。
/// </summary>
struct EnemyContext {
	// --- in ---
	ArcanaEngine::IImGuiEditable* player        = nullptr;
	GameScene*      scene         = nullptr;
	float           stageTimeSec  = 0.0f;   // ステージ開始からの経過秒（スポーン/射撃判定の基準）
	bool            splineArrived = false;  // スプライン終端到達済み（Rusher の溜め開始判定用）
	float           triggerSec    = 0.0f;   // このエントリの出現秒（射撃間隔計算の起点）
	float           shootIntervalSec = 3.0f;// 射撃間隔 [秒]（0で射撃なし）
	float           spawnIntervalSec = 5.0f; // 子スポーン間隔 [秒]（Carrier 用）
	int             spawnLimit    = 4;      // 子スポーン上限（Carrier 用）
	std::string     childPrefab;            // 運び屋が生成する子プレハブ名
	std::string     childSplineId;          // 子スポーン先スプライン名

	// 画面内判定用の視錐台。毎フレーム1回だけ構築して全コントローラで使い回す。
	// 画面外の敵に撃たせないためのゲートに使う（ボスは対象外＝BossAttackCommand は見ない）。
	// 将来のフラスタムカリングも同じ Frustum を流用できる。
	ArcanaEngine::Frustum         viewFrustum;
	bool            hasViewFrustum = false;  // カメラが無い等で作れなかった場合は判定しない
	// 画面際で急に撃たなくなるのを防ぐ許容（敵の見かけ半径として扱う）
	float           onScreenMargin = 2.0f;

	// 偏差射撃用のプレイヤー速度（ワールド）。レールの前進分と、プレイヤー自身の移動分に分けて持つ。
	// レール分を先読みしないと弾が必ず後ろを通り過ぎる（弾速40m/s に対しレールは24〜70m/s）。
	ArcanaEngine::Vector3         playerRailVelocity{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3         playerOwnVelocity { 0.0f, 0.0f, 0.0f };
	float           shotLeadRate = 0.35f; // プレイヤー自身の移動をどれだけ先読みするか（0=今の位置 / 1=完全予測）

	// ScreenHover（画面内停止型）用
	ArcanaEngine::Vector3         hoverOffset{ 0.0f, 0.0f, 30.0f }; // カメラローカルの停止オフセット（右/上/前）
	float           hoverApproachSpeed = 30.0f;       // 飛来速度 [units/sec]
	float           hoverHoldDuration  = 6.0f;        // 停止して攻撃を続ける時間 [sec]
	bool            hoverTeleport      = false;       // 飛んで来ずに停止点へテレポートして現れる（27 番 §12）

	// --- out (コマンドが書き込み、EnemyController が読む) ---
	bool    requestDetach    = false;          // スプライン追従から切り離す
	ArcanaEngine::Vector3 freeVelocity     { 0.0f, 0.0f, 0.0f }; // 切り離し後の自由移動速度
	bool    useFreeVelocity  = false;
	bool    billboardToPlayer = true;          // false にするとビルボードを無効化
	// 突進など「攻撃判定を持つ接触」中のみ true（ただの移動接触はダメージ対象外にするため）。
	// EnemyController が毎フレーム false にリセットし、コマンドがそのフレームだけ true を立てる。
	bool    contactDamageActive = false;

	/// <summary>
	/// この位置の敵が攻撃してよいか（画面内にいるか）。
	/// 画面外から撃たれると理不尽なので、ボス以外の攻撃はこれを通す。
	/// 視錐台が作れていない場合は true（＝従来どおり撃つ）にして安全側に倒す。
	/// </summary>
	/// <param name="worldPos">攻撃する敵の位置（ワールド）</param>
	/// <returns>画面内（視錐台と onScreenMargin の球が交わる）なら true。視錐台が無ければ true</returns>
	bool CanAttackFrom(const ArcanaEngine::Vector3& worldPos) const {
		if (!hasViewFrustum) {
			return true;
		}
		return viewFrustum.IntersectsSphere(worldPos, onScreenMargin);
	}
};
