#pragma once
#include "Vector3.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class IEnemyRigHost;

/// <summary>
/// 敵のビーム（Turret の赤黒のビーム。27_EnemyModels.md §4.2）。1 本は次の順に進む：
///   Aim   : 細い赤線（予兆）を出し、自機の当たり判定の中心を追いかけて狙う
///   Lock  : 向きを固定して予兆を点滅させる（ここで避ける）
///   Fire  : 赤黒のビームを撃つ。線分（カプセル）と自機の当たり判定が重なれば当たる（ジャスト回避・ガード・バリアの対象）
/// 撃つ所はコアの中心から前へ muzzle 出た所で、コアの向きをビームに合わせる（撃っている間はビルボードを止めている）。
/// 当たり・ジャスト回避・ガードで「処理された」ビームは、それ以降は当たらない（ConsumeHit）。撃った敵が消えたらビームも消える
/// </summary>
class EnemyBeamPart {
public:
	using BeamId = uint32_t;
	static constexpr BeamId kInvalidBeam = 0;

	/// <summary>自機に当たったビーム</summary>
	struct PlayerHit {
		BeamId id = kInvalidBeam;
		int damage = 0;
		ArcanaEngine::Vector3 sourcePos{ 0.0f, 0.0f, 0.0f };  // 撃った所（ガードの向き・ノックバックの元）
		ArcanaEngine::IImGuiEditable* attacker = nullptr;      // 撃った敵（ジャスト回避の演出の相手）
		bool guardable = true;
		bool dodgeable = true;
		bool justDodgeable = true;
	};

	/// <summary>撃ち方の上書き（ボスなど Turret 以外から撃つ時に使う。既定値は Turret と同じ動き）</summary>
	struct Options {
		/// <summary>撃っている間に自機を追う速さ [rad/秒]。負なら EnemyBeam.json の fireTurnRate を使う（0 なら向き固定）</summary>
		float fireTurnRate = -1.0f;
		/// <summary>予兆・追う間の速さ [rad/秒]。負なら EnemyBeam.json の aimTurnRate を使う</summary>
		float aimTurnRate = -1.0f;
		/// <summary>1 回のダメージ。負なら EnemyBeam.json の damage を使う</summary>
		int damage = -1;
		/// <summary>撃つ所の元になる位置を返す関数（ボスの口・手など）。空なら撃った敵の位置。false を返したらその間は前の位置のまま</summary>
		std::function<bool(ArcanaEngine::Vector3& outOrigin)> originProvider;
		/// <summary>true なら撃っている間、撃った敵の向きをビームに合わせる（Turret のコア）。ボスは false にする</summary>
		bool turnOwner = true;
	};

	/// <summary>シーンへの窓口を受け取り、調整値を読む</summary>
	/// <param name="host">シーンへの窓口</param>
	void Initialize(IEnemyRigHost* host);
	/// <summary>撃ち始める（予兆から）。Turret の撃ち方（撃っている間は向き固定）</summary>
	/// <param name="owner">撃つ敵</param>
	/// <returns>ビームの番号</returns>
	BeamId Start(ArcanaEngine::IImGuiEditable* owner);
	/// <summary>撃ち方を指定して撃ち始める（ボスから撃つ口。レールのカメラには依存しない。30 番 §2.8）</summary>
	/// <param name="owner">撃つ敵（消えたらビームも消える）</param>
	/// <param name="options">撃ち方の上書き</param>
	/// <returns>ビームの番号</returns>
	BeamId Start(ArcanaEngine::IImGuiEditable* owner, const Options& options);
	/// <summary>予兆か撃っている途中か</summary>
	/// <param name="id">ビームの番号</param>
	/// <returns>途中なら true</returns>
	bool IsActive(BeamId id) const;
	/// <summary>時間を進め、狙い・エフェクト・コアの向きを更新する</summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void Update(float dt);
	/// <summary>全部消す（シーンの終わり・やり直し・死亡演出の始まり）</summary>
	void Clear();

	/// <summary>撃っている途中のビームのうち、自機の当たり判定（カプセル）に重なっている最初の 1 本を探す</summary>
	/// <param name="capsuleCenter">自機のカプセルの中心</param>
	/// <param name="capsuleAxes">自機のカプセルの軸（[1] が長さの向き）</param>
	/// <param name="capsuleHeight">自機のカプセルの円柱部分の長さ [m]</param>
	/// <param name="capsuleRadius">自機のカプセルの半径 [m]</param>
	/// <param name="skipDodgeable">true なら回避できるビームは見ない（ジャスト回避の無敵中）</param>
	/// <param name="out">当たったビーム</param>
	/// <returns>当たっていれば true</returns>
	bool FindPlayerHit(const ArcanaEngine::Vector3& capsuleCenter, const ArcanaEngine::Vector3* capsuleAxes, float capsuleHeight, float capsuleRadius,
		bool skipDodgeable, PlayerHit& out) const;
	/// <summary>当たった・避けられた・守られたビームを、それ以降は当たらないようにする</summary>
	/// <param name="id">ビームの番号</param>
	void ConsumeHit(BeamId id);

	/// <summary>調整値を JSON から読む</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;
	/// <summary>EnemyBeam.json のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整値の ImGui（Debug だけ）</summary>
	void OnImGui();

private:
	enum class Phase { kAim, kLock, kFire };

	struct Beam {
		BeamId id = kInvalidBeam;
		ArcanaEngine::IImGuiEditable* owner = nullptr;
		Phase phase = Phase::kAim;
		float timer = 0.0f;
		ArcanaEngine::Vector3 from{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 dir{ 0.0f, 0.0f, 1.0f };
		uint64_t telegraphHandle = 0;
		uint64_t beamHandle = 0;
		bool consumed = false;
		bool done = false;
		float fireTurnRate = 0.0f;   // 撃っている間に追う速さ [rad/秒]
		float aimTurnRate = 0.0f;    // 予兆で追う速さ [rad/秒]
		int damage = 0;
		bool turnOwner = true;
		std::function<bool(ArcanaEngine::Vector3&)> originProvider;
	};

	/// <summary>撃つ所を敵の位置と今の向きから求める</summary>
	/// <param name="b">ビーム</param>
	void UpdateMuzzle(Beam& b) const;
	/// <summary>ビームの元になる位置（originProvider があればその位置、無ければ撃った敵の位置）</summary>
	/// <param name="b">ビーム</param>
	/// <returns>ワールド位置</returns>
	ArcanaEngine::Vector3 GetOrigin(const Beam& b) const;
	/// <summary>エフェクトを今の位置・向き・長さに合わせる</summary>
	/// <param name="handle">エフェクト</param>
	/// <param name="b">ビーム</param>
	void ApplyEffectPose(uint64_t handle, const Beam& b) const;
	/// <summary>ビームのエフェクトを消す</summary>
	/// <param name="b">ビーム</param>
	void ReleaseEffects(Beam& b) const;

	IEnemyRigHost* host_ = nullptr;
	std::vector<Beam> beams_;
	BeamId nextId_ = 1;

	// ----- 調整値（Tuning/EnemyBeam.json）-----
	std::string telegraphEffect_ = "EnemyBeamTelegraph";
	std::string beamEffect_ = "EnemyBeamRedBlack";
	float aimTime_ = 1.0f;      // 予兆で自機を追う時間 [秒]
	float lockTime_ = 0.35f;    // 向きを固定してから撃つまで [秒]
	float fireTime_ = 0.6f;     // 撃っている時間 [秒]
	float length_ = 250.0f;     // 長さ [m]
	float radius_ = 0.9f;       // 判定の太さ（半径）[m]
	float muzzle_ = 0.6f;       // コアの中心から撃つ所までの距離 [m]
	float aimTurnRate_ = 3.5f;  // 予兆で自機を追う速さ [rad/秒]（瞬間で合わせず、遅れて付いてくる）
	float fireTurnRate_ = 0.0f; // 撃っている間に自機を追う速さ [rad/秒]（0 で向き固定＝Turret の今の動き）
	int damage_ = 20;           // 1 回のダメージ
	float lockBlinkRate_ = 18.0f; // 固定中の予兆の点滅の速さ [回/秒]
};
