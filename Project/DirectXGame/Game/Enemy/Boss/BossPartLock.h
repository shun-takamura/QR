#pragma once
#include <array>
#include "Vector2.h"
#include "Vector3.h"
#include "Enemy/Boss/BossRig.h"

namespace ArcanaEngine {
class Camera;
} // namespace ArcanaEngine

/// <summary>部位ロックの 1 フレーム分の入力（BossStagePart が集めて渡す）</summary>
struct BossPartLockInput {
	ArcanaEngine::Vector2 stick{ 0.0f, 0.0f }; // 右スティック（x=右, y=上。倒し具合込みで -1..1）
	ArcanaEngine::Vector2 mouse{ 0.0f, 0.0f }; // マウスの相対カウント（x=右, y=下）
	int wheel = 0;                             // マウスホイールの回転量（+ で奥へ回した）
};

/// <summary>部位ロックが見るボスの体（隠れているかの判定の遮り）</summary>
struct BossPartLockOccluder {
	ArcanaEngine::Vector3 center{ 0.0f, 0.0f, 0.0f }; // ボスの体の当たりの球の中心
	float radius = 0.0f;                             // 同・半径（0 なら遮らない）
};

/// <summary>
/// ボス戦の部位ロック（30_BossInteraction.md §3.1.2）と狙いの遅れ（案 F、§3.1.3）。
///   - カメラは触らない（ボスの中心をゆるく追うのは BossStagePart）。ここはレティクルの画面の位置だけを決める
///   - 部位の切り替え：右スティックの弾き（素早く倒してすぐ戻す）・マウスを動かした向き・ホイールで順に
///   - 狙いの調整：右スティックの倒し続け・マウスで部位からずらす。離すとゆっくり部位へ戻る（ロックは外れない）
///   - 選べるのは見えている部位だけ（画面の内側・ボスの体に隠れていない）。体に隠れたら少し待って胴へ、壊れたらすぐ胴へ。
///     画面の外に出ただけ（飛び越えなど）なら、ロックした部位のまま待つ
///   - レティクルは狙う点へ遅れて付いていく。止まっている時はすぐ、自機が速く動くほど遅れる（案 F）
///   - 扇状の移動の設定（ON/OFF・カメラが回る割合）もここで持つ（同じ BossPartLock.json に保存する）
/// </summary>
class BossPartLock {
public:
	/// <summary>調整値を BossPartLock.json から読む</summary>
	BossPartLock();

	/// <summary>ロックを始める（胴から。レティクルは今の位置から胴へ寄っていく）</summary>
	/// <param name="reticleStart">今のレティクルの画面の位置 [px]</param>
	void Begin(const ArcanaEngine::Vector2& reticleStart);
	/// <summary>ロックをやめる</summary>
	void End();
	/// <summary>ロック中か</summary>
	/// <returns>ロック中なら true</returns>
	bool IsActive() const { return active_; }

	/// <summary>このフレームの操作を渡す（次の Update で使う）</summary>
	/// <param name="input">右スティック・マウス・ホイール</param>
	void SetInput(const BossPartLockInput& input) { input_ = input; }
	/// <summary>
	/// 画面の向きを指定して隣の部位へ切り替える（十字キーなどへ移す設定の口。29 番 §4.8）。次の Update で処理する
	/// </summary>
	/// <param name="screenDir">画面の向き（x=右, y=下）</param>
	void RequestSwitch(const ArcanaEngine::Vector2& screenDir);

	/// <summary>部位の選択・ずらし・レティクルの遅れを進める。カメラが決まった後で呼ぶ</summary>
	/// <param name="dt">経過時間 [秒]（自機の時間）</param>
	/// <param name="rig">ボスの手足（部位があるか・狙う点）</param>
	/// <param name="camera">画面へ写すカメラ</param>
	/// <param name="occluder">ボスの体（部位が隠れているかの判定）</param>
	/// <param name="moveSpeedRatio">自機の地上の速さ ÷ 最大の速さ（0..1。遅れの長さを決める）</param>
	void Update(float dt, const BossRig& rig, const ArcanaEngine::Camera& camera,
		const BossPartLockOccluder& occluder, float moveSpeedRatio);

	/// <summary>ロックしている部位</summary>
	/// <returns>部位</returns>
	BossPart GetPart() const { return part_; }
	/// <summary>レティクルを置く画面の位置（遅れの後）</summary>
	/// <returns>UI の仮想解像度の画面座標 [px]</returns>
	const ArcanaEngine::Vector2& GetReticlePos() const { return reticlePos_; }
	/// <summary>部位を切り替えた知らせ（マーカーの出る動きをやり直す）</summary>
	/// <returns>切り替えた後の最初の 1 回だけ true</returns>
	bool ConsumeRetarget();

	/// <summary>遅れの長さに掛ける倍率（精密射撃で 3 割にする口。§3.1.4・S10）</summary>
	/// <param name="scale">倍率（0 で遅れなし）</param>
	void SetLagScale(float scale) { lagScale_ = scale; }

	/// <summary>部位ロックを使うか（false ならロックオン中もレティクルは中央・右スティックはカメラ）</summary>
	/// <returns>使うなら true</returns>
	bool IsEnabled() const { return enabled_; }
	/// <summary>扇状の移動をするか（設定の口。false ならまっすぐ動き、カメラも回らない）</summary>
	/// <returns>するなら true</returns>
	bool IsOrbitMoveEnabled() const { return orbitMoveEnabled_; }
	/// <summary>扇状の移動の ON/OFF（今後作る設定画面から呼ぶ）</summary>
	/// <param name="enabled">するなら true</param>
	void SetOrbitMoveEnabled(bool enabled) { orbitMoveEnabled_ = enabled; }
	/// <summary>扇状の移動で回った角度のうち、カメラが追う割合（案 F。目安 0.7）</summary>
	/// <returns>割合（0..1）</returns>
	float GetOrbitCameraFollowRatio() const { return orbitCameraFollowRatio_; }

	/// <summary>調整 UI（Debug のみ中身あり。Save / Load のボタンで BossPartLock.json に書く）</summary>
	void OnImGui();

private:
	/// <summary>部位ごとの、このフレームの画面の位置と選べるか</summary>
	struct PartView {
		ArcanaEngine::Vector2 screenPos{ 0.0f, 0.0f }; // 狙う点を画面に写した位置 [px]
		bool inFront = false;                         // カメラの前にあるか
		bool onScreen = false;                        // 画面の内側（端の余白を除く）にあるか
		bool available = false;                       // 部位があるか（壊れていない）
		bool visible = false;                         // 画面の内側にあって、ボスの体に隠れていないか
	};
	static constexpr int kPartCount = static_cast<int>(BossPart::kCount);

	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader / Writer の両方に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>調整値を読む</summary>
	void LoadTuning();
	/// <summary>調整値を書く</summary>
	void SaveTuning() const;

	/// <summary>部位ごとに画面の位置・選べるかを求める</summary>
	/// <param name="rig">ボスの手足</param>
	/// <param name="camera">カメラ</param>
	/// <param name="occluder">ボスの体</param>
	void BuildPartViews(const BossRig& rig, const ArcanaEngine::Camera& camera, const BossPartLockOccluder& occluder);
	/// <summary>カメラから部位までの間にボスの体があるか</summary>
	/// <param name="eye">カメラの位置</param>
	/// <param name="point">部位の狙う点</param>
	/// <param name="occluder">ボスの体</param>
	/// <returns>隠れていれば true</returns>
	bool IsOccluded(const ArcanaEngine::Vector3& eye, const ArcanaEngine::Vector3& point, const BossPartLockOccluder& occluder) const;
	/// <summary>右スティックの弾き（切り替え）と倒し続け（ずらし）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <returns>ずらしを動かしたら true（戻す動きを止める）</returns>
	bool UpdateStick(float dt);
	/// <summary>マウスのずらしと、ずらしが大きくなった時の切り替え・ホイールの切り替え</summary>
	/// <returns>ずらしを動かしたら true（戻す動きを止める）</returns>
	bool UpdateMouse();
	/// <summary>今の部位から画面の向きに一番近い部位へ切り替える</summary>
	/// <param name="screenDir">画面の向き（x=右, y=下）</param>
	/// <returns>切り替えたら true</returns>
	bool TrySwitchToward(const ArcanaEngine::Vector2& screenDir);
	/// <summary>決めた順（胴→右腕→足元→左腕）に、選べる部位へ進む</summary>
	/// <param name="step">+1 で次、-1 で前</param>
	void CycleParts(int step);
	/// <summary>部位を変える（ずらしを 0 に戻し、知らせを立てる）</summary>
	/// <param name="part">新しい部位</param>
	void ChangePart(BossPart part);
	/// <summary>今の部位が体に隠れた・壊れたら胴へ戻す（画面の外に出ただけなら戻さない）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateFallback(float dt);
	/// <summary>レティクルを狙う点（部位＋ずらし）へ遅れて寄せる</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="moveSpeedRatio">自機の地上の速さの割合（0..1）</param>
	void UpdateReticle(float dt, float moveSpeedRatio);
	/// <summary>ずらしを上限の長さに収める</summary>
	void ClampOffset();

	// ----- 状態 -----
	bool active_ = false;
	BossPart part_ = BossPart::kCore;
	std::array<PartView, kPartCount> views_{};
	ArcanaEngine::Vector2 offset_{ 0.0f, 0.0f };      // 部位からずらした量 [px]
	ArcanaEngine::Vector2 reticlePos_{ 0.0f, 0.0f };  // レティクルの位置 [px]
	BossPartLockInput input_{};
	bool  switchRequested_ = false;                   // RequestSwitch が来た
	ArcanaEngine::Vector2 requestedDir_{ 0.0f, 0.0f };
	bool  retarget_ = false;                          // 部位を切り替えた知らせ
	float hiddenTimer_ = 0.0f;                        // 今の部位が画面の内側で体に隠れている時間 [秒]
	float lagScale_ = 1.0f;                           // 遅れの倍率（精密射撃）
	float lastLagSec_ = 0.0f;                         // 最後に使った遅れの時定数 [秒]（ImGui の表示）
	// 右スティックの弾きの判定
	bool  stickOut_ = false;                          // 休みの位置から出ている
	float stickOutTime_ = 0.0f;                       // 出てからの時間 [秒]
	float stickPeakMagnitude_ = 0.0f;                 // 出ている間の一番大きい倒し具合
	ArcanaEngine::Vector2 stickPeakDir_{ 0.0f, 0.0f }; // その時の向き（x=右, y=上）
	ArcanaEngine::Vector2 offsetAtStickOut_{ 0.0f, 0.0f }; // 出た時のずらし（弾きで切り替えられなかった時に戻す）

	// ----- 調整値（BossPartLock.json）-----
	bool  enabled_ = true;                 // 部位ロックを使うか
	// 弾き（切り替え）と倒し続け（ずらし）
	float flickThreshold_ = 0.75f;         // 弾きとみなす倒し具合
	float stickRestThreshold_ = 0.3f;      // これ未満を休みの位置とみなす（弾きの戻り）
	float flickMaxSec_ = 0.2f;             // 倒してから戻すまでがこれ以内なら弾き [秒]
	float switchConeDeg_ = 60.0f;          // 切り替え先を探す向きの幅（中心からの角度）[度]
	float adjustDeadzone_ = 0.2f;          // これ未満の倒し具合ではずらさない
	float adjustSpeedPx_ = 600.0f;         // 全倒しでずらす速さ [px/秒]
	float offsetMaxPx_ = 250.0f;           // ずらしの上限 [px]
	float offsetReturnSec_ = 0.6f;         // 離した後、部位へ戻る時定数 [秒]
	// マウス
	float mousePxPerCount_ = 1.0f;         // マウス 1 カウントでずらす量 [px]
	float mouseSwitchPx_ = 80.0f;          // マウスのずらしがこれを超えたら、その向きの部位へ切り替える [px]
	bool  wheelCycle_ = true;              // ホイールで部位を順に回すか
	// 見えているか
	float screenMarginPx_ = 40.0f;         // 画面の端からこれより内側を「画面の内側」とする [px]
	float occluderRadiusScale_ = 0.8f;     // ボスの体の当たりの球の半径に掛ける（遮りを少し甘くする）
	float hiddenGraceSec_ = 0.25f;         // 隠れてから胴へ戻すまで待つ時間 [秒]
	// 狙いの遅れ（案 F）
	float lagStillSec_ = 0.03f;            // 止まっている時の遅れ（時定数）[秒]
	float lagMovingSec_ = 0.35f;           // 最高速で動いている時の遅れ（時定数）[秒]
	// 扇状の移動
	bool  orbitMoveEnabled_ = true;        // 扇状の移動をするか（設定の口）
	float orbitCameraFollowRatio_ = 0.7f;  // 扇で回った角度のうちカメラが追う割合
};
