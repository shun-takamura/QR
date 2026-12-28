#pragma once
#include "Vector3.h"
#include <string>
#include <unordered_set>
#include <vector>

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

class EnemyBallPart;
class EnemyBarrierPart;
class IEnemyRigHost;

/// <summary>
/// 吹っ飛ばし（31_RailAction.md §3）。強い近接の技（MeleeMove::blowAway > 0）でとどめを刺した小さい雑魚を、飛ぶ体にして飛ばす。
///   - 倒した敵そのものは今まで通り次のフレームで消える（スコア・撃破数・ドロップはそのまま）。死亡エフェクトだけ止め、
///     同じプレハブから当たりの無い「身代わり」を出して飛ばす。飛び終わった所で死亡エフェクトと爆発音を出す
///   - 向きは技の向き＋移動入力。向きから assistDeg 以内・assistRange 以内で角度がいちばん近い敵へ少しずつ曲がる
///   - 飛ぶ体は最初に当たった敵の所で止まって爆発する（何にも当たらなければ飛び終わった所で爆発）。爆発は範囲ダメージで、
///     連鎖の段が進むほどダメージ（chainDamageRate）と半径（explosionRadiusGrowth）が大きくなる
///   - 当たった敵が小さい雑魚なら HP に関係なく倒れて次の体になる（連鎖。maxChain 段まで）。爆発の範囲で倒れただけの敵は飛ばない
///   - 近接で打ち返した爆弾も同じ飛ぶ体にする（LaunchProp）。爆弾の爆発だけは、範囲の小さい雑魚も HP に関係なく飛ばす
///   - バリア（EnemyBarrierPart）には面で止まって爆発する。爆発はバリアの向こうの敵には届かない
/// 調整値は Resources/Json/Tuning/LaunchedEnemy.json
/// </summary>
class LaunchedEnemyPart {
public:
	/// <summary>飛び終わった体 1 つの結果（GetResults。33 番の緊張度が読む）</summary>
	struct Result {
		int chainDepth = 0;       // 何段目の体か（0＝近接で飛ばした体）
		int enemiesHit = 0;       // ダメージを入れた敵の数（当たった敵と爆発の範囲。ボスは数えない）
		int enemiesKilled = 0;    // そのうち倒した数
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f }; // 飛び終わった所
	};

	/// <summary>敵ではない物（打ち返した爆弾）を飛ばす時の指定</summary>
	struct PropLaunch {
		std::string prefab;                              // 見た目
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };    // 飛び始める所（ワールド）
		ArcanaEngine::Vector3 rotate{ 0.0f, 0.0f, 0.0f }; // 飛び始めの回転 [ラジアン]
		float scale = 1.0f;                              // 見た目の大きさ
		float hitRadius = 1.0f;                          // 当たりの半径 [m]
		float power = 1.0f;                              // 飛ばす強さ（speed × これが速さ）
		int damage = 0;                                  // 体のダメージ（爆発は × explosionDamageRate）
		std::string endEffect;                           // 爆発した所に出すエフェクト
	};

	/// <summary>シーンへの窓口を受け取り、調整値を読む</summary>
	/// <param name="host">シーンへの窓口</param>
	void Initialize(IEnemyRigHost* host);
	/// <summary>爆発で誘爆させる爆弾の部品と、体と爆発を遮るバリアの部品をつなぐ</summary>
	/// <param name="ball">打ち返せる弾の部品</param>
	/// <param name="barrier">バリアの敵の部品</param>
	void SetPartners(EnemyBallPart* ball, EnemyBarrierPart* barrier);
	/// <summary>打ち返した爆弾などを、吹っ飛ばした雑魚と同じ向きの決め方・寄せ・爆発・連鎖で飛ばす</summary>
	/// <param name="prop">飛ばす物</param>
	/// <returns>飛ばしたら true</returns>
	bool LaunchProp(const PropLaunch& prop);
	/// <summary>技の向きと移動入力の向きを受け取る（飛ぶ向き）。シーンが Update の前に呼ぶ</summary>
	/// <param name="forward">技の向き（ワールドの単位ベクトル）</param>
	/// <param name="moveDir">移動入力の向き（ワールド。長さ 0〜1。入力が無ければ 0）</param>
	void SetAttackDirection(const ArcanaEngine::Vector3& forward, const ArcanaEngine::Vector3& moveDir);
	/// <summary>
	/// 近接のとどめで倒した敵を飛ばす予約をする（当たり判定の中から呼ばれるので、身代わりは次の Update で出す）。
	/// 倒れていない・小さい雑魚でない・もう予約した敵は飛ばさない
	/// </summary>
	/// <param name="killed">倒した敵（ダメージの持ち主）</param>
	/// <param name="power">飛ばす強さ（技の blowAway）</param>
	/// <param name="damage">飛ぶ体が当たった敵に入れるダメージの元（とどめの技の威力）</param>
	/// <returns>予約したら true</returns>
	bool RequestLaunch(ArcanaEngine::IImGuiEditable* killed, float power, int damage);
	/// <summary>近接が敵に当たったことを記録する（飛ばない原因を ImGui で調べる用。何もしない時も呼んでよい）</summary>
	/// <param name="target">当たった敵（ダメージの持ち主）</param>
	/// <param name="blowAway">その時の技の blowAway</param>
	void NotifyMeleeHit(ArcanaEngine::IImGuiEditable* target, float blowAway);
	/// <summary>予約した体を出し、飛ぶ体を進め、当たった敵にダメージを入れ、飛び終わった体を消す</summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void Update(float dt);
	/// <summary>全部消す（シーンの終わり・やり直し・死亡演出）</summary>
	void Clear();
	/// <summary>この実体が飛ぶ体（身代わり）か（シーンの保存から外す）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>飛ぶ体なら true</returns>
	bool IsLaunchedEntity(const ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>この敵が飛ばした元の敵か（消える時の爆発音を鳴らさない。飛ぶ体の爆発で鳴らす）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>飛ばした元の敵なら true</returns>
	bool IsLaunchSource(const ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>
	/// 最後の Update で飛び終わった体の結果。次の Update の最初に空になるので、読む側は毎フレーム 1 回読む（何か所から読んでもよい）
	/// </summary>
	/// <returns>結果の一覧</returns>
	const std::vector<Result>& GetResults() const { return results_; }

	/// <summary>調整値を JSON から読む</summary>
	/// <returns>読めたら true（ファイルが無ければ既定値のまま false）</returns>
	bool LoadTuning();
	/// <summary>調整値を JSON へ書く</summary>
	void SaveTuning() const;
	/// <summary>LaunchedEnemy.json のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整値と飛んでいる数の ImGui（Debug だけ）</summary>
	void OnImGui();

private:
	/// <summary>身代わりを出す前の予約（当たり判定の中で写しておく。元の敵は直後に消える）</summary>
	struct Request {
		std::string prefab;
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 rotate{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 dir{ 0.0f, 0.0f, 1.0f };    // 飛ぶ向き（単位ベクトル。寄せる前）
		std::string deathEffect;                         // 元の敵の死亡エフェクト（飛び終わった所で出す）
		float hitRadius = 1.0f;                          // 元の敵の当たりの半径 [m]
		float power = 1.0f;
		int damage = 0;
		int chainDepth = 0;
		float scale = 0.0f;                              // 見た目の大きさ（0 以下ならプレハブのまま）
		bool blastLaunches = false;                      // 爆発の範囲の小さい雑魚も飛ばす（爆弾）
	};
	/// <summary>飛んでいる体 1 つ</summary>
	struct Body {
		ArcanaEngine::IImGuiEditable* entity = nullptr;  // 身代わり
		ArcanaEngine::IImGuiEditable* assistTarget = nullptr; // 寄せていく敵（いなければ nullptr）
		ArcanaEngine::Vector3 pos{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 velocity{ 0.0f, 0.0f, 0.0f };
		ArcanaEngine::Vector3 rotate{ 0.0f, 0.0f, 0.0f };
		std::string deathEffect;
		float hitRadius = 1.0f;
		float life = 0.0f;                               // 残りの時間 [秒]
		float traveled = 0.0f;                           // 飛んだ距離 [m]
		int damage = 0;
		int chainDepth = 0;
		bool blastLaunches = false;                      // 爆発の範囲の小さい雑魚も飛ばす（爆弾）
		std::unordered_set<ArcanaEngine::IImGuiEditable*> hitRoots; // もう当てた相手（ダメージの持ち主）
		Result result;
		bool dead = false;
	};

	/// <summary>倒した敵が飛ばせる小さい雑魚か（プレハブ名が smallPrefabs にある）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>飛ばせれば true</returns>
	bool IsSmallEnemy(ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>倒した敵を写して予約に積む（死亡エフェクトを止める）</summary>
	/// <param name="killed">倒した敵</param>
	/// <param name="dir">飛ぶ向き（単位ベクトル）</param>
	/// <param name="power">飛ばす強さ</param>
	/// <param name="damage">飛ぶ体のダメージ</param>
	/// <param name="chainDepth">何段目か</param>
	/// <returns>積んだら true</returns>
	bool PushRequest(ArcanaEngine::IImGuiEditable* killed, const ArcanaEngine::Vector3& dir, float power, int damage, int chainDepth);
	/// <summary>予約から身代わりを出して飛ばし始める</summary>
	/// <param name="req">予約</param>
	void Spawn(const Request& req);
	/// <summary>向きから assistDeg 以内・assistRange 以内で、角度がいちばん近い敵を探す</summary>
	/// <param name="from">飛び始める所</param>
	/// <param name="dir">飛ぶ向き（単位ベクトル）</param>
	/// <returns>見つけた敵（いなければ nullptr）</returns>
	ArcanaEngine::IImGuiEditable* FindAssistTarget(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& dir) const;
	/// <summary>
	/// 体の通った線分でいちばん手前の敵に当てる。当たったらその所で止まって爆発する（Finish）。
	/// 当たった敵が小さい雑魚なら HP に関係なく倒して連鎖で飛ばす
	/// </summary>
	/// <param name="b">体</param>
	/// <param name="from">線分の始点</param>
	/// <param name="to">線分の終点</param>
	void HitAlongSegment(Body& b, const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to);
	/// <summary>技の向き＋移動入力から飛ぶ向きを求める（寄せは体を出す時に決める）</summary>
	/// <returns>単位ベクトル</returns>
	ArcanaEngine::Vector3 LaunchDirection() const;
	/// <summary>小さい雑魚に当てるダメージ（連鎖で飛ばせるなら、HP に関係なく倒せる大きさにする）</summary>
	/// <param name="root">ダメージの持ち主</param>
	/// <param name="target">当たった判定の持ち主</param>
	/// <param name="damage">元のダメージ</param>
	/// <param name="chain">連鎖で飛ばせるか</param>
	/// <returns>入れるダメージ</returns>
	static int ChainKillDamage(ArcanaEngine::IImGuiEditable* root, ArcanaEngine::IImGuiEditable* target, int damage, bool chain);
	/// <summary>体に巻き込まれて倒れた小さい雑魚を、次の段の体として予約する</summary>
	/// <param name="b">巻き込んだ体</param>
	/// <param name="killed">倒れた雑魚</param>
	/// <param name="dir">飛ぶ向き（単位ベクトル）</param>
	void PushChain(const Body& b, ArcanaEngine::IImGuiEditable* killed, const ArcanaEngine::Vector3& dir);
	/// <summary>
	/// 体の爆発：半径の中の敵に範囲ダメージ、爆弾の誘爆、バリアへのダメージ。
	/// 倒れた敵は飛ばさないが、爆弾の体（blastLaunches）だけは小さい雑魚を HP に関係なく飛ばす
	/// </summary>
	/// <param name="b">体</param>
	void Explode(Body& b);
	/// <summary>飛び終わった体を消す（爆発・死亡エフェクト・爆発音を出し、結果を積む）</summary>
	/// <param name="b">体</param>
	void Finish(Body& b);
	/// <summary>まだ当てられる敵か（シーンにいて、倒れていない）</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>当てられれば true</returns>
	bool IsAliveTarget(ArcanaEngine::IImGuiEditable* e) const;

	IEnemyRigHost* host_ = nullptr;
	EnemyBallPart* ball_ = nullptr;       // 爆発で誘爆させる爆弾
	EnemyBarrierPart* barrier_ = nullptr; // 体と爆発を遮るバリア

	// ----- 調整値 -----
	std::vector<std::string> smallPrefabs_{ "drone", "HoverEnemy" }; // 飛ばせる雑魚のプレハブ名
	float speed_          = 45.0f;  // 飛ぶ速さ（強さ 1 の時）[m/秒]
	float life_           = 1.2f;   // 飛ぶ時間 [秒]
	float maxDistance_    = 60.0f;  // これだけ飛んだら終わる [m]
	float spinSpeed_      = 12.0f;  // 回る速さ [rad/秒]
	float inputBias_      = 0.5f;   // 技の向きに混ぜる移動入力の割合
	float assistDeg_      = 20.0f;  // この角度以内の敵へ寄せる [度]
	float assistRange_    = 40.0f;  // この距離以内の敵へ寄せる [m]
	float assistTurnRate_ = 4.0f;   // 寄せる敵へ曲がる速さ [rad/秒]
	float hitRadiusScale_ = 1.0f;   // 当たりの太さ＝元の敵の当たりの半径 × これ
	float damageRate_     = 2.5f;   // 飛ぶ体のダメージ＝とどめの技の威力 × これ
	int   maxChain_       = 3;      // 連鎖の段の上限（0 で連鎖しない）
	float chainPowerRate_ = 0.8f;   // 連鎖で飛ぶ体の強さ＝当てた体の強さ × これ
	float chainDamageRate_ = 1.3f;  // 連鎖で飛ぶ体のダメージ＝当てた体のダメージ × これ（1 より大きいと段ごとに強くなる）
	float explosionDamageRate_ = 1.0f;   // 爆発のダメージ＝体のダメージ × これ
	float explosionRadius_ = 4.0f;       // 爆発の半径（0 段目）[m]
	float explosionRadiusGrowth_ = 1.25f; // 連鎖 1 段ごとに爆発の半径を何倍にするか
	bool  followCamera_   = true;   // カメラ（レールの前進）と一緒に動かす
	std::string hitEffect_;         // 飛ぶ体が敵に当たった所に出すエフェクト
	std::string explosionEffect_;   // 爆発の所に足して出すエフェクト（空なら元の敵の死亡エフェクトだけ）
	std::string launchSound_;       // 飛ばした時の音（空なら鳴らさない）
	std::string finishSound_ = "se_explode"; // 飛び終わった時の音

	// ----- 状態 -----
	ArcanaEngine::Vector3 attackForward_{ 0.0f, 0.0f, 1.0f };
	ArcanaEngine::Vector3 attackMoveDir_{ 0.0f, 0.0f, 0.0f };
	std::vector<Request> requests_;
	std::vector<Body> bodies_;
	std::unordered_set<const ArcanaEngine::IImGuiEditable*> entities_;  // 身代わりの実体
	// 飛ばした元の敵（消えるまで覚えておき、消える前にもう一度当たっても二重に飛ばさない）
	std::unordered_set<ArcanaEngine::IImGuiEditable*> sources_;
	std::vector<Result> results_;
	ArcanaEngine::Vector3 prevCamPos_{ 0.0f, 0.0f, 0.0f };
	bool hasPrevCamPos_ = false;
	int launchedTotal_ = 0;                     // 飛ばした数（ImGui の確認用）
	// ----- 飛ばない原因を調べる回数（ImGui の確認用。31 番 §7）-----
	struct Diagnostics {
		int meleeHits = 0;          // 近接が敵に当たった回数
		int meleeHitsWithPower = 0; // そのうち技に blowAway があった回数
		int requests = 0;           // 飛ばす依頼（連鎖も含む）
		int rejectNoPower = 0;      // blowAway が 0
		int rejectNotDead = 0;      // 敵がまだ倒れていない
		int rejectNotSmall = 0;     // 飛ばす雑魚ではない（タグかプレハブ名が違う）
		int rejectDuplicate = 0;    // 同じ敵をもう飛ばした
		int rejectNoPos = 0;        // 位置が取れない
		float lastBlowAway = 0.0f;  // 最後に当たった時の技の blowAway
		std::string lastPrefab;     // 最後に当たった・断った敵のプレハブ名
		std::string lastTag;        // そのタグ
		int lastHp = 0;             // その HP（当たった後）
		bool lastHpEnabled = false; // その HP が有効か
	};
	Diagnostics diag_;
	/// <summary>敵のプレハブ名・タグ・HP を診断に写す</summary>
	/// <param name="e">敵</param>
	void RecordTarget(ArcanaEngine::IImGuiEditable* e);
};
