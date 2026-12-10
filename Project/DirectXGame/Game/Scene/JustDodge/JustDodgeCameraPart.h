#pragma once
#include "Vector3.h"

namespace ArcanaEngine {
class Camera;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// ジャスト回避の案 B のカメラ（24 番 §16.3。P3R の戦闘画面の考え方）。
/// 自機の後ろ・右・上へ回り、自機と敵を結ぶ線の途中を見る＝自機が画面の左・敵が右・空いた中央に UI。
/// 入る時は今のカメラから fadeIn で寄せ、出る時は最後の構図からその時のカメラ（通常・近接派生のカメラ）へ fadeOut で戻す。
/// 他のカメラの上書き（精密射撃・近接派生）の後に Apply を呼ぶ
/// </summary>
class JustDodgeCameraPart {
public:
	/// <summary>構図へ入り始める</summary>
	void Begin();
	/// <summary>構図から出始める（入っていなければ何もしない）</summary>
	void Release();
	/// <summary>すぐ止める（リトライ・Seek）</summary>
	void Reset();
	/// <summary>出入りの時間を進める</summary>
	/// <param name="dt">経過時間 [秒]（スローの影響を受けない UI の時間）</param>
	void Update(float dt);
	/// <summary>カメラに構図を重ねる（入っていなければ何もしない）</summary>
	/// <param name="camera">上書きするカメラ（ここまでの上書きが済んだ物）</param>
	/// <param name="playerPos">自機の位置（足元）</param>
	/// <param name="targetPos">右に置く相手（STG＝回避した攻撃の持ち主、ボス戦＝ボスの本体）。nullptr ならカメラの前の遠く</param>
	/// <param name="horizontal">地上（ボス戦）なら true：相手への向きを水平にそろえる</param>
	void Apply(ArcanaEngine::Camera* camera, const ArcanaEngine::Vector3& playerPos, const ArcanaEngine::Vector3* targetPos, bool horizontal);
	/// <summary>カメラを上書きしているか</summary>
	/// <returns>入る・保つ・出るのどれかなら true</returns>
	bool IsActive() const { return state_ != State::kIdle; }

	/// <summary>StagePlay.json の justDodge.camera を読む</summary>
	/// <param name="json">camera のオブジェクト</param>
	void LoadFromJson(const ArcanaEngine::JsonValue& json);
	/// <summary>StagePlay.json の justDodge.camera に書く物を作る</summary>
	/// <returns>camera のオブジェクト</returns>
	ArcanaEngine::JsonValue ToJson() const;
	/// <summary>調整 UI（Debug のみ中身あり）</summary>
	/// <returns>値を変えたら true（保存のきっかけ）</returns>
	bool OnImGui();

private:
	enum class State { kIdle, kIn, kHold, kOut };

	/// <summary>今の構図の重み（0＝元のカメラ, 1＝構図）</summary>
	/// <returns>重み</returns>
	float Weight() const;

	State state_    = State::kIdle;
	float timer_    = 0.0f;   // 今の状態に入ってからの時間 [秒]
	float outFrom_  = 1.0f;   // 出始めた時の重み（入る途中で出た時に跳ばないように）
	bool  hasLast_  = false;  // 最後の構図を覚えているか
	ArcanaEngine::Vector3 lastEye_{ 0.0f, 0.0f, 0.0f };  // 最後の構図の位置
	float lastPitch_ = 0.0f;               // 最後の構図の上下 [rad]
	float lastYaw_   = 0.0f;               // 最後の構図の左右 [rad]

	// ----- 調整値（StagePlay.json の justDodge.camera）-----
	float fadeIn_           = 0.2f;   // 構図へ寄せる時間 [秒]
	float fadeOut_          = 0.3f;   // 構図から戻す時間 [秒]
	float back_             = 5.0f;   // 自機から後ろ（相手と反対）へ [m]
	float side_             = 2.6f;   // 自機から右へ [m]（自機が画面の左に来る）
	float height_           = 1.6f;   // 自機の足元から上へ [m]
	float lookRatio_        = 0.35f;  // 見る点：自機→相手の距離のこの割合だけ先
	float lookMaxDistance_  = 8.0f;   // 見る点を先へ出す上限 [m]（相手が遠い STG で自機が画面から出ないように）
	float lookHeight_       = 1.2f;   // 見る点の高さ（自機の足元から）[m]
	float fovAdd_           = 0.0f;   // 構図の間に足す FovY [rad]
	float fallbackDistance_ = 30.0f;  // 相手がいない時、カメラの前のこの距離を相手にする [m]
};
