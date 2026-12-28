#pragma once
#include "Effect/BladeTrailAppearance.h"
#include "GameScene.h"
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "Wave/WaveDef.h"
#include "Effect/EffectManager.h"
#include "Transform.h"
#include "BoneSocket.h"
#include "RailStagePart.h"
#include "BossStagePart.h"
#include "BossClearSequence.h"
#include "BossIntroPart.h"
#include "Enemy/Boss/BossFinisher.h"
#include "StageStart/StageStartPart.h"
#include "StageStart/MechThrusters.h"
#include "PlayerDeath/PlayerDeathPart.h"
#include "FlightUnit/FlightUnitPart.h"
#include "Beam/PlayerBeamPart.h"
#include "EnemyBeam/EnemyBeamPart.h"
#include "EnemyBall/EnemyBallPart.h"
#include "EnemyBarrier/EnemyBarrierPart.h"
#include "LaunchedEnemy/LaunchedEnemyPart.h"
#include "Enemy/Rig/EnemyRigPart.h"
#include "Enemy/Rig/IEnemyRigHost.h"
#include "Melee/MeleeComboPart.h"
#include "JustDodge/JustDodgeMenuPart.h"
#include "JustDodge/JustDodgeCameraPart.h"
#include "Pacing/PacingPart.h"
#include "PlayerAnim/PlayerAnimPart.h"
#include "Special/ISpecialMoveHost.h"
#include "Special/ShatterlinePart.h"
#include "Special/StormLockPart.h"
#include "Loot/LootPickupLog.h"
#include "StageEnvironment.h"
#include "StageStreaming.h"
#include "VerticalMenu.h"
#include "ControlGuide.h"
#include "AttractMode.h"
#include "Enemy/Boss/Special/BossGravityOrb.h"
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include <unordered_set>
#include <utility>
#include <cstdint>

namespace ArcanaEngine {
class InputActionMap;
class Camera;
class Skybox;
class AnimatedObject3DInstance;
class Object3DInstance;
class SpriteInstance;
class LightningRuntime;
class BeamShieldRenderer;
class BeamBladeRenderer;
class BladeTrailRenderer;
} // namespace ArcanaEngine

struct DamageDealer;
class SplineCurveActor;
class Reticle;
class RailStagePart;
class BossStagePart;
class BossLockOnMarker;
class BossStunBar;
class BossCounterRing;
class BossArenaWater;
class RiverWater;
class CloudTopIntro;
class PlayerWingUnit;

/// <summary>
/// ステージプレイシーン
/// 道中レールSTG(2-3分) → 着地遷移 → ボス戦3Dアクション(3-5分) をシームレスに繋ぐ。
/// Rail 専用ロジック（レールカメラ駆動・Wave/敵スポーン・Seek再構築）は RailStagePart に切り出し、
/// StagePlayScene は IRailStageHost 経由でのみそれを操作する（公開APIは増やさない）。
/// </summary>
class StagePlayScene : public GameScene, private IRailStageHost, private IBossStageHost, private IStageStartHost,
	private IPlayerDeathHost, private IStageStreamingHost, private IFlightUnitHost, private ISpecialMoveHost,
	private IPlayerBeamHost, private IBossGravityOrbHost, private IMeleeComboHost, private IEnemyRigHost {
public:
	enum class Phase {
		kRail,       // レールシューティング道中
		kLanding,    // 着地遷移（カメラ補間）
		kBoss,       // ボス戦3Dアクション
		kStageStart, // スタート演出（16_StageStart.md。Rail の前。名前の表の都合で最後に置く）
	};

	StagePlayScene();
	~StagePlayScene() override;

	/// <summary>
	/// カメラ・空・環境・レール・ボス戦・スタート演出・UI・自機などを作り、調整値と配置を読んでステージを始める。
	/// HUB の降下の続き（③IN）から始める時は、降下に要らない物の初期化を後回しの段に積む
	/// </summary>
	void Initialize() override;
	/// <summary>画面の水滴・必殺技の GPU リソース・各パートを片付ける（GPU の完了を待ってから解放する）</summary>
	void Finalize() override;
	/// <summary>
	/// 1 フレームの更新（ポーズ → 後回しの初期化 → 段階の遷移 → カメラ・自機 → 照準・射撃・戦闘 → UI）。
	/// トランジションで覆われている間は止める（最初の 1 回だけは行列を書くために通す）
	/// </summary>
	void Update() override;
	/// <summary>水面のシミュレーション・反射 → 空 → 不透明物 → 水面・雲海 → 半透明・エフェクトの順に描く（スタート演出の間は演出を描く。HUD・ポーズは DrawUI）</summary>
	void Draw() override;
	/// <summary>ポストエフェクト（崩壊リビールの色反転）の後の最終 RT に Shatterline の破片を重ねて描く</summary>
	/// <param name="commandList">描画先のコマンドリスト</param>
	void DrawAfterPostEffect(ID3D12GraphicsCommandList* commandList) override;
	/// <summary>UI パス：HUD・レティクル・ロックオン表示・ボスの HP・スコア・ポーズを、ポストエフェクトの後に描く</summary>
	void DrawUI() override;

	/// <summary>シーンタイムラインのシーク。RailCamera の progress を経過秒から再計算する（Boss/Landing 中なら Rail へ戻す）</summary>
	/// <param name="seconds">飛ぶ先のステージ経過秒</param>
	void Seek(float seconds) override;
	/// <summary>レールカメラの進行度</summary>
	/// <returns>進行度 t（0〜1。レールが無ければ -1）</returns>
	float GetCameraProgressT() const override;
	/// <summary>Rail 終了（Landing 遷移）トリガー秒。ImGuiManager の Scene Timeline パネルの Seek Max 表示に使う</summary>
	/// <returns>トリガー秒 [秒]</returns>
	float GetSeekMaxSeconds() const override;

	/// <summary>シーンのカメラを取得</summary>
	/// <returns>シーンのカメラ</returns>
	ArcanaEngine::Camera* GetCamera() override;

	/// <summary>発光パス（スタート演出の照明の帯・ネオン・コクピットの灯り、羽根のディゾルブの縁、死亡演出の光）があるか</summary>
	/// <returns>発光させる物があれば true</returns>
	bool HasBloomSources() const override;
	/// <summary>発光する物をブルームのマスクへ描く</summary>
	void DrawBloomSources() override;

	/// <summary>
	/// Wave Editor 有効時、ビューポートへのプレハブドロップをウェーブエントリ追加として処理する。Debug ビルドのみ機能。
	/// </summary>
	/// <param name="prefabName">ドロップしたプレハブ名</param>
	/// <param name="relX">ビューポート内の横の位置（0〜1）</param>
	/// <param name="relY">ビューポート内の縦の位置（0〜1）</param>
	/// <returns>true でドロップを消費（通常の InstantiatePrefab を抑止）</returns>
	bool OnViewportPrefabDrop(const std::string& prefabName, float relX, float relY) override;

	/// <summary>ボスの必殺技 GravityOrb の段取りを返す（ボス戦の間だけ）</summary>
	/// <returns>段取り。ボス戦でなければ nullptr</returns>
	BossGravityOrb* GetBossGravityOrb() override;
	/// <summary>打ち返せる弾（球・爆弾）の部品を返す（31_RailAction.md §2。ボスの行動が爆弾を撃つ）</summary>
	/// <returns>部品</returns>
	EnemyBallPart* GetEnemyBallPart() override { return enemyBall_.get(); }
	/// <summary>敵のビーム（レーザー）の部品を返す（31_RailAction.md §7 S9）</summary>
	/// <returns>部品</returns>
	EnemyBeamPart* GetEnemyBeamPart() override { return enemyBeam_.get(); }

protected:
	// シーン配置（プレハブ・スプライン等）の保存/復元。
	// 本体は GameScene 側に集約済みで、ここは StagePlay 固有の差分だけを差し込む。
	// 呼ぶのは基底なので public にはしない（シーンの公開APIを増やさない流儀）。
	/// <summary>JSON の "scene" に書く名前</summary>
	/// <returns>"StagePlayScene"</returns>
	std::string GetSceneJsonName() const override;
	/// <summary>保存から外すエンティティか（プレイヤーはプレハブから復元するので外す。弾・攻撃判定・敵・ボス・崩れた部品・落とし物・HP/必殺ゲージの UI はランタイム実体）</summary>
	/// <param name="entity">調べるエンティティ</param>
	/// <param name="tag">そのエンティティのタグ</param>
	/// <returns>true なら保存しない</returns>
	bool ShouldSkipOnSave(const ArcanaEngine::IImGuiEditable* entity, EntityTag tag) const override;
	/// <summary>復元しないエントリか（過去の汚れた save 対策：一時オブジェクト・ランタイム敵が混ざっていても復元しない）</summary>
	/// <param name="desc">読んだエントリ</param>
	/// <returns>true なら復元しない</returns>
	bool ShouldSkipOnLoad(const SceneEntityDesc& desc) const override;
	/// <summary>読み込みでは作らず取っておくエントリか（ストリーミングの時刻表にあるグループだけ後で作る）</summary>
	/// <param name="desc">読んだエントリ（streamGroup 付き）</param>
	/// <returns>時刻表にあるグループなら true</returns>
	bool ShouldStreamOnLoad(const SceneEntityDesc& desc) const override;
	/// <summary>全エンティティが消えるので、それを指す参照とゲーム状態（敵のコントローラ・回避など）を落とす</summary>
	void OnBeforeSceneLoad() override;
	/// <summary>復元が終わった後に自機の貼り直し・レールの走行スプラインの取り直し・UI の建て直しをする</summary>
	void OnAfterSceneLoad() override;

private:
	// ----- 1 フレームの更新の手順（Update がこの順に呼ぶ。中身は StagePlayScene.cpp の各関数のコメント）-----
	/// <summary>Pause アクションでポーズを開閉し、ポーズ中はメニューだけを動かす</summary>
	/// <param name="actions">アクションの入力</param>
	/// <returns>ポーズを開閉したフレーム・ポーズ中は true（ゲームを進めない）</returns>
	bool HandlePauseInput(ArcanaEngine::InputActionMap* actions);
	/// <summary>後回しにした初期化：③IN の降下の間だけ 1 フレーム数 ms ずつ進め、それ以外の段階へ進んだら残りを全部済ませる</summary>
	void AdvanceDeferredInit();
#ifdef _DEBUG
	/// <summary>DEBUG 専用ショートカット（F2=リザルト / F3=HUB / F4=段階送り）</summary>
	/// <returns>シーンを切り替えたら true</returns>
	bool HandleDebugShortcuts();
#endif
	/// <summary>ステージ進行ステートマシン（Rail → Landing → Boss）。遷移の条件だけを見る（入った時の処理は OnStagePhaseChanged）</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdateStagePhase(ArcanaEngine::InputActionMap* actions);
	/// <summary>段階が変わったフレームに 1 回：前の段階の片付けと、次の段階に入る処理</summary>
	void OnStagePhaseChanged();
	/// <summary>ボス戦の毎フレーム（ボス AI・HP バー・撃破 → STAGE CLEAR の段取り）</summary>
	void UpdateBossBattle();
	/// <summary>ボスの登場ムービーを進め、咆哮の音を鳴らす（再生中でなければ何もしない）</summary>
	/// <param name="actions">入力アクション（スキップの長押しを読む。入力を止める前の本物）</param>
	void UpdateBossIntro(ArcanaEngine::InputActionMap* actions);
	/// <summary>自機を置く前の基準カメラ（精密射撃の FOV・カメラ行列・デバッグカメラ）</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdateBaseCamera(ArcanaEngine::InputActionMap* actions);
	/// <summary>自機の移動（ボス戦は地上、それ以外はカメラ空間のオフセット）と、自機を置いた後で上書きするカメラ</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdatePlayerMovement(ArcanaEngine::InputActionMap* actions);
	/// <summary>移動入力（WASD / 左スティック）を読む</summary>
	/// <returns>移動入力（x=右, y=上。-1..1）</returns>
	ArcanaEngine::Vector2 ReadMoveInput() const;
	/// <summary>ボス戦：地上の移動・回避・分身カウンター → 向き → カメラ</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="moveDelta">移動入力（-1..1）</param>
	/// <param name="dt">経過時間 [秒]（Player グループ）</param>
	void UpdateBossPlayerMovement(ArcanaEngine::InputActionMap* actions, ArcanaEngine::Vector2 moveDelta, float dt);
	/// <summary>
	/// ボス戦：必殺技の間はボスの体の高さまで浮き、終わったら床へ降りる（2026-11-30 ユーザー）。
	/// 自機の高さは地上の移動が毎フレーム床に戻すので、その後で浮く分を足す
	/// </summary>
	/// <param name="dt">経過時間 [秒]（Player グループ）</param>
	void ApplySpecialBossLift(float dt);
	/// <summary>
	/// ボス戦の自機の向き（yaw のみ）を更新する。ジャスト回避スロー中は攻撃元（ボス）方向、射撃中・精密射撃中はカメラの向き、
	/// 通常時は移動入力方向（入力が無ければ保持）。実際の SetRotate は後段の照準（UpdateAimTarget）で適用する
	/// </summary>
	/// <param name="moveDelta">移動入力（-1..1）</param>
	/// <param name="playerPos">自機の位置</param>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="aimFacing">true ならカメラの向き（弾の飛ぶ向き）へ回す</param>
	void UpdateBossPlayerFacing(ArcanaEngine::Vector2 moveDelta, const ArcanaEngine::Vector3& playerPos, float dt, bool aimFacing);
	/// <summary>ボス戦の移動の入力（カメラから見た右・奥）を、地上の向き（yaw）にする</summary>
	/// <param name="moveDelta">移動入力（-1..1）</param>
	/// <param name="outYaw">向き [rad]（入力がある時だけ書く）</param>
	/// <returns>入力があれば true</returns>
	bool MoveInputToBossYaw(ArcanaEngine::Vector2 moveDelta, float& outYaw) const;
	/// <summary>自機をボスの体（球の判定）の外へ水平に押し出す（大技のスーパーアーマー中、吹き飛ばずにめり込むのを防ぐ）</summary>
	void PushPlayerOutOfBoss();
	/// <summary>ジャスト回避の派生で向く先（ボスの本体、いなければ回避した攻撃の持ち主）への地上の向き</summary>
	/// <param name="outYaw">向き [rad]（求まった時だけ書く）</param>
	/// <returns>求まったら true</returns>
	bool CounterTargetYaw(float& outYaw) const;
	/// <summary>ジャスト回避の派生で狙う相手（ボス戦はボスの本体、それ以外は回避した攻撃の持ち主）</summary>
	/// <returns>相手（いなければ nullptr）</returns>
	ArcanaEngine::IImGuiEditable* CounterFocusEntity() const;
	/// <summary>ボス戦のカメラ（右スティック・マウスの look、L1 の短押し/長押し）と、その上に重ねる演出カメラ</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="playerPos">自機の位置</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateBossCamera(ArcanaEngine::InputActionMap* actions, const ArcanaEngine::Vector3& playerPos, float dt);
	/// <summary>レール：慣性付きの移動 → 回避 → 画面端・床で止める → ワールドに置く → 演出カメラ</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="moveDelta">移動入力（-1..1）</param>
	/// <param name="dt">経過時間 [秒]（Player グループ）</param>
	void UpdateRailPlayerMovement(ArcanaEngine::InputActionMap* actions, ArcanaEngine::Vector2 moveDelta, float dt);
	/// <summary>
	/// 速度で動かした候補のオフセットを、コライダーが画面端（+ マージン）と水面の床を越えない軸だけ採用する。
	/// 拒否した軸は速度もゼロに（壁にぶつかった扱い）
	/// </summary>
	/// <param name="dt">経過時間 [秒]</param>
	void MoveRailPlayerInsideScreen(float dt);
	/// <summary>
	/// 追加回避の戻り：コライダー 8 角の最大 NDC で軸ごとに判定し、通常マージンを超えている軸だけ内側へ押し戻す
	/// （ダッシュで取った別軸位置は維持）。全体が枠内に戻ったら派生を終える
	/// </summary>
	/// <param name="dt">経過時間 [秒]</param>
	void PushRailPlayerBackAfterDodge(float dt);
	/// <summary>
	/// オフセットから自機のワールド位置を出す。近接派生中は敵の手前まで詰め寄る位置で上書きし、
	/// 体の中心まわりに回ったように足元の位置をずらす
	/// </summary>
	/// <returns>自機の足元のワールド位置</returns>
	ArcanaEngine::Vector3 ComputeRailPlayerWorldPos();
	/// <summary>自機を置いた後に上書きするカメラ（精密射撃・ジャスト回避・必殺技・雲の上・死亡演出）</summary>
	/// <param name="worldPos">自機のワールド位置</param>
	void ApplyRailOverrideCameras(const ArcanaEngine::Vector3& worldPos);
	/// <summary>道中の環境（空・ライト・フォグのセクション、大河、画面の水滴、区間ごとのストリーミング）</summary>
	void UpdateStageEnvironment();
	/// <summary>Skybox の演出（必殺技の暗転・ボス戦の空）と更新。カメラが確定した後に呼ぶ</summary>
	void UpdateSkyboxAfterCamera();
	/// <summary>自機のスケルトンが更新された後に、骨に付ける物（武器・盾・飛行ユニット・羽根・スラスター）と死亡演出を進める</summary>
	void UpdatePlayerAttachments();
	/// <summary>レティクルの位置（ボス戦・雲の上は中央固定、それ以外はマウス/スティック）</summary>
	void UpdateReticle();
	/// <summary>照準（狙う敵・発射先・自機の向き・ロックオン表示）</summary>
	// Update の中身
	/// <summary>雲の上の回り込み・死亡演出・着陸・ボスの登場ムービー・撃破の間は入力を止める</summary>
	/// <param name="actions">本物の入力</param>
	/// <returns>操作を受け付ける間は actions、止める間は何も押されていない入力</returns>
	ArcanaEngine::InputActionMap* FilterInputForCutscenes(ArcanaEngine::InputActionMap* actions);
	/// <summary>闘技場の水（足場の床・海）を World 時間で進める（闘技場が見える間だけ）</summary>
	void UpdateBossArenaWater();
	/// <summary>カメラ・盾・移動・環境・空・動的エンティティ・自機の付属物・エフェクトを進める</summary>
	/// <param name="actions">入力</param>
	void UpdateWorldAndEntities(ArcanaEngine::InputActionMap* actions);
	/// <summary>ジャスト回避・回復・照準・射撃・戦闘と必殺技・自機のアニメ・Wave と敵を進める</summary>
	/// <param name="actions">入力</param>
	void UpdatePlayerActionsAndEnemies(ArcanaEngine::InputActionMap* actions);
	void UpdateAimTarget();
	// UpdateAimTarget で敵を調べた結果
	struct AimScan {
		bool hitEnemy = false;
		// 最も近い候補までの距離（aimPlaneDistance_ は target 用なので使わない）
		float bestT = (std::numeric_limits<float>::max)();
		float hitEnemyRadius = 0.0f;
		// 軽ホーミング用：レティクル中心から最近の敵（画面距離）
		ArcanaEngine::IImGuiEditable* nearestLocal = nullptr;
		float nearestPx = (std::numeric_limits<float>::max)();
		float nearestDist = 0.0f;               // nearestLocal までのカメラ距離（非ロック射撃の収束深度）
		ArcanaEngine::IImGuiEditable* lockedLocal = nullptr;  // ロックオン対象（強ホーミング用）
		ArcanaEngine::Vector3 desiredTarget{};                // 自機が向く点
	};
	/// <summary>1 体の敵（Enemy / Boss、球のコライダーだけ）がレティクルに重なるかを調べ、結果を更新する</summary>
	/// <param name="e">調べる物（敵でなければ何もしない）</param>
	/// <param name="pos">その物の位置</param>
	/// <param name="camPos">カメラの位置</param>
	/// <param name="scan">更新する結果</param>
	void ScanAimEnemy(ArcanaEngine::IImGuiEditable* e, const ArcanaEngine::Vector3& pos, const ArcanaEngine::Vector3& camPos, AimScan& scan) const;
	/// <summary>弾の発射先を決める（非ロック時は近くの敵の深さへ収束、ボス戦はカメラ前方）</summary>
	/// <param name="scan">敵を調べた結果</param>
	/// <param name="camPos">カメラの位置</param>
	/// <param name="rayDir">レティクルの ray の向き（正規化済み）</param>
	void ResolveFiringTarget(const AimScan& scan, const ArcanaEngine::Vector3& camPos, const ArcanaEngine::Vector3& rayDir);
	/// <summary>自機の向き：狙う点をなめらかに追い、段階・演出ごとの決まった向きを優先する</summary>
	/// <param name="desiredTarget">狙う点（ワールド）</param>
	void UpdatePlayerFacing(const ArcanaEngine::Vector3& desiredTarget);
	/// <summary>ロックオン中の見た目：敵を囲む大きさと、弱近接 1 段目が届くか（届くなら近接用の絵）</summary>
	/// <param name="hitEnemy">レティクルが敵に掛かっているか</param>
	/// <param name="distToEnemy">カメラから敵の中心までの距離 [m]</param>
	/// <param name="enemyRadius">敵のコライダーの半径 [m]</param>
	/// <param name="enemyCenter">敵の中心（ワールド）</param>
	void UpdateReticleLockDisplay(bool hitEnemy, float distToEnemy, float enemyRadius, const ArcanaEngine::Vector3& enemyCenter);
	/// <summary>
	/// 近接 1 段目のプレハブの判定球（半径・オフセット）を、今の狙いの向きで自機の前に置いた「近接が届く範囲」。
	/// レティクルの近接表示と、CreateBall の球を打ち返す判定の両方が使う
	/// </summary>
	/// <param name="outCenter">球の中心（ワールド）</param>
	/// <param name="outRadius">球の半径 [m]</param>
	/// <returns>求められたら true（プレハブが無い・自機がいない時は false）</returns>
	bool ComputeMeleeReachSphere(ArcanaEngine::Vector3& outCenter, float& outRadius) const;
	/// <summary>射撃とチャージ（必殺技・行動ロック・被弾後の射撃禁止の間は撃たない）</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="gameFrozen">World が止まっているか（エディタの一時停止など）</param>
	void UpdateShooting(ArcanaEngine::InputActionMap* actions, bool gameFrozen);
	/// <summary>射撃ボタンを離している間にチャージを進める（1 段目＝外側のレティクルとエフェクト、2 段目＝差し替え）</summary>
	/// <param name="dtP">経過時間 [秒]（Player グループ）</param>
	void UpdateChargeLevel(float dtP);
	/// <summary>1 発撃つ（チャージ段階で弾を選び、メイン武器・精密射撃の補正を掛ける）。撃ったらチャージを戻す</summary>
	void FirePlayerShot();
	/// <summary>銃のチャージを無しに戻す（段階・レティクルの外側・溜めのエフェクト）</summary>
	void ResetGunCharge();
	/// <summary>近接・弾・飛行ユニット・被弾・必殺技（射撃より後。弾はこのフレームに撃った物も進める）</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="worldDt">世界の経過時間 [秒]</param>
	/// <param name="gameFrozen">World が止まっているか</param>
	void UpdateCombatAndSpecial(ArcanaEngine::InputActionMap* actions, float worldDt, bool gameFrozen);
	/// <summary>state.log：ArcanaAutoPlayer のハング検知・スタック判定の基準（フレーム末尾の位置・HP・シーン）を書く</summary>
	void WriteFrameStateLog();

	/// <summary>雲海の降下の縦穴をレールの降下区間から拾い直す（シーン読み込みでレールが差し替わった後に呼ぶ）</summary>
	void RebuildCloudShaft();

	std::unique_ptr<ArcanaEngine::Camera> camera_;
	std::unique_ptr<ArcanaEngine::Skybox> skybox_;

	// STG（Rail）専用ロジック一式（レールカメラ駆動・Wave/敵スポーン・Seek再構築）。
	// StagePlayScene は IRailStageHost 経由でのみこれを操作する。
	std::unique_ptr<RailStagePart> railStage_;

	// 道中の環境演出（セクションごとの空・平行光源・フォグ）を経過秒で駆動する。
	// Rail フェーズ中だけ Update される。セクション0件なら何もしない＝従来動作。
	std::unique_ptr<StageEnvironment> stageEnv_;

	// ----- IRailStageHost 実装（private override。外部からは呼べない。RailStagePart 経由のみ）-----
	/// <summary>指定プレハブから敵を1体スポーンし、指定スプラインに沿って進ませる（GameScene::SpawnEnemyOnSpline の委譲）</summary>
	/// <param name="prefabName">敵のプレハブ名</param>
	/// <param name="spline">沿わせるスプライン</param>
	/// <param name="speed">スプラインの進み [t/秒]</param>
	/// <param name="removeAtEnd">終端に着いたら破棄するなら true</param>
	/// <param name="initialT">スプラインの始めの位置（0〜1）</param>
	/// <param name="waveEntryIndex">Wave のエントリ番号</param>
	/// <returns>出した敵。出せなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* SpawnEnemyOnSpline(const std::string& prefabName, SplineCurveActor* spline,
		float speed, bool removeAtEnd, float initialT, int waveEntryIndex) override {
		return GameScene::SpawnEnemyOnSpline(prefabName, spline, speed, removeAtEnd, initialT, waveEntryIndex);
	}
	/// <summary>指定プレハブをスプラインなしで指定座標に直接スポーンする（GameScene::SpawnEnemyAt の委譲）</summary>
	/// <param name="prefabName">プレハブ名</param>
	/// <param name="pos">置く位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* SpawnEnemyAt(const std::string& prefabName, const ArcanaEngine::Vector3& pos) override {
		return GameScene::SpawnEnemyAt(prefabName, pos);
	}
	/// <summary>
	/// 敵コントローラを登録する（GameScene::RegisterEnemyController の委譲。IBossStageHost も満たす）。
	/// unique_ptr<EnemyController> の値渡し（デストラクタ実体化）に完全型が要るため定義は .cpp
	/// </summary>
	/// <param name="ctrl">登録するコントローラ（所有権を移す）</param>
	void RegisterEnemyController(std::unique_ptr<EnemyController> ctrl) override;
	/// <summary>スプラインに沿う敵を進める（GameScene::UpdateMovingEnemies の委譲）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateMovingEnemies(float dt) override { GameScene::UpdateMovingEnemies(dt); }
	/// <summary>敵コントローラを更新する（GameScene::UpdateEnemyControllers の委譲。IBossStageHost も満たす）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="player">自機</param>
	/// <param name="stageTimeSec">ステージの経過時間 [秒]</param>
	void UpdateEnemyControllers(float dt, ArcanaEngine::IImGuiEditable* player, float stageTimeSec) override {
		GameScene::UpdateEnemyControllers(dt, player, stageTimeSec);
	}
	/// <summary>HP が尽きた動的エンティティを死亡エフェクト付きで破棄する（GameScene::SweepDeadEntities の委譲。IBossStageHost も満たす）</summary>
	void SweepDeadEntities() override {
		// 消す前に、倒れた敵を道中の緊張度へ知らせる（33 番）
		NotifyPacingKills();
		GameScene::SweepDeadEntities();
	}
	/// <summary>シーンをまたいで残るプレイの状態を取得する（GameScene の物。IRailStageHost / IBossStageHost / IFlightUnitHost を満たす）</summary>
	/// <returns>プレイの状態</returns>
	GameSession* GetGameSession() const override { return GameScene::GetGameSession(); }
	// ResetDodgeState() の override 宣言は下方の既存宣言（回避まわりのセクション）に付与済み。
	/// <summary>
	/// 自機を取得する（IRailStageHost / IBossStageHost / IFlightUnitHost / ISpecialMoveHost を 1 つで満たす）。
	/// player_ は AnimatedObject3DInstance*（ヘッダでは前方宣言のみ＝IImGuiEditable への
	/// アップキャストができない）ため、定義は .cpp（完全型あり）に置く。
	/// </summary>
	/// <returns>自機。いなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* GetPlayer() const override;
	/// <summary>時間グループの進む速さの倍率を返す（IRailStageHost / IFlightUnitHost を満たす）</summary>
	/// <param name="g">対象の時間グループ</param>
	/// <returns>倍率（1 で通常）</returns>
	float GetTimeScale(ArcanaEngine::TimeGroup g) const override { return ArcanaEngine::Scene::GetTimeScale(g); }
	/// <summary>時間グループの進む速さの倍率を設定する（IRailStageHost / IFlightUnitHost / ISpecialMoveHost を満たす）</summary>
	/// <param name="g">対象の時間グループ</param>
	/// <param name="scale">倍率（0 で停止、1 で通常）</param>
	void SetTimeScale(ArcanaEngine::TimeGroup g, float scale) override { ArcanaEngine::Scene::SetTimeScale(g, scale); }
	/// <summary>movingEnemies_ の中から (entity, waveEntryIndex) を列挙する（キー記録用）</summary>
	/// <param name="fn">敵と Wave のエントリ番号を受け取る関数</param>
	void ForEachMovingEnemy(const std::function<void(ArcanaEngine::IImGuiEditable*, int)>& fn) override { ForEachMovingEnemyEntry(fn); }
	/// <summary>カメラ相対（ScreenHover/Static）敵を movingEnemies_ へ登録する（spline=null/speed=0固定）</summary>
	/// <param name="entity">敵</param>
	/// <param name="waveEntryIndex">Wave のエントリ番号</param>
	void RegisterStationaryMovingEnemy(ArcanaEngine::IImGuiEditable* entity, int waveEntryIndex) override { AddStationaryMovingEnemy(entity, waveEntryIndex); }
	/// <summary>対応する movingEnemies_ エントリへコントローラを紐付ける</summary>
	/// <param name="entity">敵</param>
	/// <param name="ctrl">その敵のコントローラ</param>
	void LinkEnemyController(ArcanaEngine::IImGuiEditable* entity, EnemyController* ctrl) override { AttachControllerToMovingEnemy(entity, ctrl); }
	/// <summary>
	/// waveEntryIndex_ が一致するコントローラへ退避を指示する。
	/// EnemyController の完全型が必要なため定義は .cpp（Enemy/EnemyController.h を include 済み）
	/// </summary>
	/// <param name="waveEntryIndex">Wave のエントリ番号</param>
	void TriggerRetreatForWaveEntry(int waveEntryIndex) override;
	/// <summary>動的スプラインを名前で検索する（GameScene::FindDynamicSplineByName の委譲）</summary>
	/// <param name="name">スプラインの名前</param>
	/// <returns>見つかったスプライン。無ければ nullptr</returns>
	SplineCurveActor* FindDynamicSplineByName(const std::string& name) override {
		return GameScene::FindDynamicSplineByName(name);
	}
	/// <summary>動的スプラインの一覧（Wave Editor のスプライン選択コンボ用）</summary>
	/// <returns>スプラインの一覧（読むだけ）</returns>
	const std::vector<std::unique_ptr<SplineCurveActor>>& GetDynamicSplines() const override {
		return GetDynamicSplineList();
	}
	/// <summary>
	/// レールカメラの走行スプラインをシーンから取得する。CameraPathSpline タグのものが
	/// 無ければ defaultPoints を種にして新規作成する（シーン JSON に載り、エンジン内エディタ / Blender から編集できる）。
	/// 所有はシーン側、戻り値は参照のみ
	/// </summary>
	/// <param name="defaultPoints">無い時に作るスプラインの制御点</param>
	/// <returns>走行スプライン</returns>
	SplineCurveActor* EnsureCameraPathSpline(const std::vector<ArcanaEngine::Vector3>& defaultPoints) override;
	/// <summary>Seek() 用：既存 STG エンティティ（弾/近接判定/敵/コントローラ）を一括破棄する</summary>
	void ClearWaveRuntimeState() override;
	/// <summary>谷の障害物が崩れた部品・落とし物・ボスの手足を消す（GameScene::DestroyDynamicEntity の委譲。IBossStageHost も満たす）</summary>
	/// <param name="entity">消す実体</param>
	void DestroyEntity(ArcanaEngine::IImGuiEditable* entity) override { DestroyDynamicEntity(entity); }

	// ----- IBossStageHost 実装（RegisterEnemyController/UpdateEnemyControllers/SweepDeadEntities/
	//        GetPlayer は IRailStageHost と同一シグネチャのため上の override 1つで両方を満たす）-----
	/// <summary>プレハブをスプラインなしで指定座標にスポーンする（ボス本体・手足・落とし物に流用）</summary>
	/// <param name="prefabName">プレハブ名</param>
	/// <param name="pos">置く位置（ワールド）</param>
	/// <returns>出した実体。出せなければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* SpawnPrefabAt(const std::string& prefabName, const ArcanaEngine::Vector3& pos) override {
		return GameScene::SpawnEnemyAt(prefabName, pos);
	}
	/// <summary>Enemy/Boss/Terrain タグの動的エンティティ＋敵コントローラを一括破棄（Reset/シーン再入用。定義は .cpp）</summary>
	void ClearBossRuntimeState() override;
	/// <summary>必殺技ゲージを溜める（上限で止める）。ボスの隙の弱点に当てた時（30_BossInteraction.md §3.1.4。定義は .cpp）</summary>
	/// <param name="amount">溜める量</param>
	void AddSpecialGauge(float amount) override;

	// ----- IStageStartHost 実装（private override。StageStartPart 経由のみ）-----
	/// <summary>ゲームの自機（player_）を隠す。演出の間は演出専用の機体（新モデル）を描くので隠しておく</summary>
	/// <param name="hidden">隠すなら true</param>
	void SetPlayerHidden(bool hidden) override;
	/// <summary>スタート演出を終えてレールへ渡す：フォグ・空・平行光源・IBL・カメラのクリップ面・自機の表示をステージの値に戻す</summary>
	void RestoreStageEnvironment() override;
	/// <summary>
	/// 雲の上の場面（S4、F6）を始める：RestoreStageEnvironment の後に呼ぶ。レールを t=0 から進めながら、
	/// ゲームの自機を右上前方から見るカメラで回り込んでレールのカメラへ合流させ、羽根を展開する（CloudTopIntro / PlayerWingUnit）
	/// </summary>
	void BeginCloudTop() override;

	// ----- IStageStreamingHost 実装（private override。StageStreaming 経由のみ）-----
	/// <summary>取っておいた group の配置を今すぐ作り（GameScene::LoadStreamGroup の委譲）、地形の吸着の索引を裏で作り始める</summary>
	/// <param name="group">streamGroup 名</param>
	/// <returns>作った配置の数</returns>
	size_t CreateStreamGroup(const std::string& group) override;
	/// <summary>まだ作っていない group の配置の数（GameScene::GetPendingStreamCount の委譲）</summary>
	/// <param name="group">streamGroup 名</param>
	/// <returns>まだ作っていない配置の数</returns>
	size_t GetPendingStreamEntityCount(const std::string& group) const override { return GetPendingStreamCount(group); }
	/// <summary>作った group の配置を消して「まだ作っていない」へ戻す（GameScene::UnloadStreamGroup の委譲）</summary>
	/// <param name="group">streamGroup 名</param>
	/// <returns>消した配置の数</returns>
	size_t DestroyStreamGroup(const std::string& group) override { return UnloadStreamGroup(group); }
	/// <summary>プレハブのモデルを読んでおく（GameScene::PreloadPrefabModels の委譲）</summary>
	/// <param name="prefabs">モデルを読んでおくプレハブ名の一覧</param>
	void WarmPrefabModels(const std::vector<std::string>& prefabs) override { PreloadPrefabModels(prefabs); }

	// 区間ごとのストリーミングの時刻表（11 番 L9）。streamGroup 付きの配置を雲の中で裏で読み、決めた秒に作る
	std::unique_ptr<StageStreaming> streaming_;

	// スタート演出（③IN〜雲の上。16_StageStart.md）。StagePlayScene は IStageStartHost 経由でのみこれを操作する。
	std::unique_ptr<StageStartPart> stageStart_;
	/// <summary>スタート演出を進める（演出中はレール・HUD は動かさない）</summary>
	/// <returns>演出中は true（終わってレールへ渡したフレームは false）</returns>
	bool UpdateStageStart();
	/// <summary>スタート演出の場面（縦穴・カタパルト・表示板・機体）を描く</summary>
	void DrawStageStart();
	// 雲の上の場面（S4、16_StageStart.md F6）：自機の右上前方からレールのカメラへ回り込むカメラ（この間は操作を止める）と、自機の羽根
	std::unique_ptr<CloudTopIntro> cloudTopIntro_;
	std::unique_ptr<PlayerWingUnit> playerWings_;
	// 自機のスラスター 4 基（カタパルトと同じ部品・同じポイント制。16_StageStart.md §2.7）。
	// 値で持つのは Initialize の前に LoadTuningFromJson が読むため。playerMoveInput_ はそのフレームの移動の入力（-1..1）
	MechThrusters playerThrusters_{ MechThrusters::Preset::kPlayer };
	ArcanaEngine::Vector2 playerMoveInput_{ 0.0f, 0.0f };
	/// <summary>雲の上の回り込み（CloudTopIntro）の途中か（この間は操作を止める）</summary>
	/// <returns>途中なら true</returns>
	bool IsCloudTopIntroActive() const;
	/// <summary>闘技場の水（足場の床・海）を動かして描くか。谷の出口から海が見えるので、ボス戦の前から</summary>
	/// <returns>着陸・ボス戦の間か、レールで谷の出口に近づいていれば true</returns>
	bool IsBossArenaVisible() const;

	// ----- IPlayerDeathHost 実装（private override。PlayerDeathPart 経由のみ）-----
	/// <summary>羽根（PlayerWingUnit）を開いた形のまま seconds 秒で焼け落とす（シューティング）</summary>
	/// <param name="seconds">焼け落ちるまで [秒]</param>
	void BurnPlayerWings(float seconds) override;
	/// <summary>羽根の関節のワールド位置（焼け落ちの粒子を出す所）を集める。羽根が見えていなければ空</summary>
	/// <param name="out">位置を追加する先</param>
	void CollectWingBurnPoints(std::vector<ArcanaEngine::Vector3>& out) override;
	/// <summary>死亡演出を終えた：ゲームオーバー画面へ</summary>
	void FinishPlayerDeath() override;
	/// <summary>自機をいまのフェーズの姿勢（クリップ）へ戻す（プレビューの終わり・途中で打ち切ったとき。ボス戦の膝つきの後始末）</summary>
	void RestorePlayerPose() override;
	// 自機の死亡演出（19_GameOverAndDifficulty.md §1）。HP0 → 演出 → GAMEOVER。StagePlayScene は IPlayerDeathHost 経由でのみ操作される
	std::unique_ptr<PlayerDeathPart> playerDeath_;
	/// <summary>死亡演出の間か（操作を受け付けない・被弾しない・射撃しない）</summary>
	/// <returns>演出中なら true</returns>
	bool IsPlayerDying() const { return playerDeath_ && playerDeath_->IsActive(); }
	/// <summary>Shatterline の発動中か（ボス戦ではカメラ入力を止め、レティクルで線を選べるようにする）</summary>
	/// <returns>発動中なら true</returns>
	bool IsShatterlineActive() const { return specialActive_ && equippedSpecial_ == SpecialKind::kShatterline; }
	/// <summary>死亡演出を始める（被弾・回避の点滅を止め、レールなら羽根も焼く種類で）</summary>
	/// <param name="preview">true＝調整用。終わってもゲームオーバーへ行かない</param>
	void BeginPlayerDeath(bool preview);

	// ----- IFlightUnitHost 実装（private override。FlightUnitPart 経由のみ。GetPlayer/GetTimeScale/SetTimeScale は上の override で満たす）-----
	/// <summary>自機の体の中心（ファンネル・バリアの基準）を返す</summary>
	/// <returns>ワールド座標</returns>
	ArcanaEngine::Vector3 GetFlightUnitAnchor() const override { return SpecialPlayerCenter(); }
	/// <summary>レティクルが重なっている敵を返す</summary>
	/// <returns>ロックオン中の生きている敵。無ければ nullptr</returns>
	ArcanaEngine::IImGuiEditable* GetReticleTarget() const override { return IsSpecialTargetAlive(lockedEnemy_) ? lockedEnemy_ : nullptr; }
	/// <summary>レティクルの狙いの点を返す</summary>
	/// <returns>弾の発射先（ワールド座標）</returns>
	ArcanaEngine::Vector3 GetReticleAimPoint() const override { return firingTarget_; }
	/// <summary>画面に映っている敵（Enemy / Boss。敵弾は含めない）を集める</summary>
	/// <param name="out">敵を追加する先</param>
	void CollectOnScreenEnemies(std::vector<ArcanaEngine::IImGuiEditable*>& out) override;
	/// <summary>敵がまだ生きているかを返す（IFlightUnitHost / ISpecialMoveHost を満たす）</summary>
	/// <param name="e">調べる敵</param>
	/// <returns>生きていれば true</returns>
	bool IsEnemyAlive(ArcanaEngine::IImGuiEditable* e) const override { return IsSpecialTargetAlive(e); }
	/// <summary>自機の通常弾と同じ弾を撃つ</summary>
	/// <param name="from">撃ち出す位置（ワールド）</param>
	/// <param name="dir">撃つ向き（ワールド）</param>
	/// <param name="homingTarget">強ホーミングで追う敵。nullptr ならまっすぐ飛ぶ</param>
	/// <param name="damageScale">自機の攻撃力に掛ける倍率</param>
	void FireSupportBullet(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& dir, ArcanaEngine::IImGuiEditable* homingTarget, float damageScale) override;
	/// <summary>球の中の敵弾を消し、そのダメージの合計を返す（IFlightUnitHost / ISpecialMoveHost を満たす）</summary>
	/// <param name="center">球の中心（ワールド）</param>
	/// <param name="radius">球の半径 [m]</param>
	/// <returns>消した敵弾のダメージの合計（難易度の倍率の前）</returns>
	int AbsorbEnemyBulletsInSphere(const ArcanaEngine::Vector3& center, float radius) override;
	/// <summary>ファンネル大のビームを撃ち始める</summary>
	/// <param name="from">根元（ワールド）</param>
	/// <param name="dir">向き（ワールド）</param>
	/// <param name="damageScale">自機の攻撃力に掛ける倍率（ビームの 1 回のダメージは更に damageScale を掛ける）</param>
	/// <returns>ビームの番号（0 なら撃てなかった）</returns>
	uint32_t FireSupportBeam(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& dir, float damageScale) override;
	/// <summary>ファンネル大のビームの根元と向きを付け直す</summary>
	/// <param name="id">FireSupportBeam が返した番号</param>
	/// <param name="from">根元（ワールド）</param>
	/// <param name="dir">向き（ワールド）</param>
	void SetSupportBeamPose(uint32_t id, const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& dir) override;
	/// <summary>ファンネル大のビームが撃っている途中かを返す</summary>
	/// <param name="id">FireSupportBeam が返した番号</param>
	/// <returns>途中なら true</returns>
	bool IsSupportBeamActive(uint32_t id) const override;

	// ----- IPlayerBeamHost 実装（private override。PlayerBeamPart 経由のみ）-----
	/// <summary>太さのある線分に重なっている敵を集める（GameScene::CollectEnemiesOnSegment）</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">線分の太さ（半径）[m]</param>
	/// <param name="out">当たった敵を追加する先</param>
	void CollectBeamHits(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, std::vector<PlayerBeamHit>& out) override;
	/// <summary>ビームが敵に当たった（GameScene::ApplyPlayerBeamHit）</summary>
	/// <param name="hit">当たった敵</param>
	/// <param name="damage">入れるダメージ</param>
	/// <param name="hitEffect">当たった所に出すエフェクト名</param>
	/// <param name="firstHit">このビームがこの敵に初めて当たったか</param>
	void ApplyBeamHit(const PlayerBeamHit& hit, int damage, const std::string& hitEffect, bool firstHit) override {
		ApplyPlayerBeamHit(hit, damage, hitEffect, firstHit);
	}
	// ----- 敵の部品・ビーム・球（27_EnemyModels.md）-----
public:
	/// <summary>Turret がビームを撃ち始める（予兆から）</summary>
	/// <param name="owner">撃つ敵</param>
	/// <returns>ビームの番号（撃てなければ 0）</returns>
	uint32_t StartEnemyBeam(ArcanaEngine::IImGuiEditable* owner) override;
	/// <summary>敵のビームが予兆か撃っている途中か</summary>
	/// <param name="id">StartEnemyBeam が返した番号</param>
	/// <returns>途中なら true</returns>
	bool IsEnemyBeamActive(uint32_t id) const override;
	/// <summary>CreateBall が抱えている球を投げる</summary>
	/// <param name="owner">投げる敵</param>
	/// <returns>投げたら true</returns>
	bool ThrowEnemyBall(ArcanaEngine::IImGuiEditable* owner) override;
	/// <summary>この実体が CreateBall の投げた球か</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>球なら true</returns>
	bool IsEnemyBallEntity(const ArcanaEngine::IImGuiEditable* e) const override;
private:
	// ----- IEnemyRigHost 実装（private override。EnemyRigPart / EnemyBeamPart / EnemyBallPart 経由のみ）-----
	ArcanaEngine::IImGuiEditable* SpawnRigEntity(const std::string& prefab, const ArcanaEngine::Vector3& pos) override { return SpawnPrefabAt(prefab, pos); }
	void DestroyRigEntity(ArcanaEngine::IImGuiEditable* e) override { DestroyDynamicEntity(e); }
	bool IsRigEntityAlive(ArcanaEngine::IImGuiEditable* e) const override { return IsSpecialTargetAlive(e); }
	void CollectRigEnemies(std::vector<ArcanaEngine::IImGuiEditable*>& out) override;
	bool FindNearestSurface(const ArcanaEngine::Vector3& pos, float maxDistance, ArcanaEngine::Vector3& outPoint, ArcanaEngine::Vector3& outNormal) override;
	ArcanaEngine::Vector3 GetRigPlayerAimPoint() const override;
	ArcanaEngine::Vector3 GetRigCameraPos() const override;
	ArcanaEngine::Vector3 GetRigCameraForward() const override;
	bool GetRigPlayerMeleeReach(ArcanaEngine::Vector3& outCenter, float& outRadius) const override;
	void ForEachRigPlayerMelee(const std::function<void(ArcanaEngine::IImGuiEditable* melee)>& fn) override;
	void CollectRigEnemiesOnSegment(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to, float radius, std::vector<PlayerBeamHit>& out) override {
		CollectEnemiesOnSegment(from, to, radius, out);
	}
	void DamageRigEnemy(const PlayerBeamHit& hit, int damage, const std::string& hitEffect) override {
		ApplyPlayerBeamHit(hit, damage, hitEffect, true);
	}
	void ForEachRigEntityOfPrefab(const std::string& prefab, const std::function<void(ArcanaEngine::IImGuiEditable* e)>& fn) override;
	/// <summary>敵の部品・ビーム・球を進める（敵の動きの後・弾の前）</summary>
	/// <param name="dt">経過時間 [秒]（World）</param>
	void UpdateEnemyRigs(float dt);
	/// <summary>敵の部品・ビーム・球を全部消す（やり直し・フェーズの切り替え・死亡演出・シーンの終わり）</summary>
	void ClearEnemyRigs();
	/// <summary>時間を進めずに敵の部品とボスの手足を付け直す（ポーズ中も ImGui の調整を見せる）</summary>
	void RefreshRigPosesWhileFrozen();
	// 敵の見た目の部品（Turret の三脚・Rusher の頭骨と顎・CreateBall の抱えた球）
	std::unique_ptr<EnemyRigPart> enemyRig_;
	// Turret の赤黒のビーム
	std::unique_ptr<EnemyBeamPart> enemyBeam_;
	// CreateBall の投げる球
	std::unique_ptr<EnemyBallPart> enemyBall_;
	// 強い近接のとどめで倒した雑魚を飛ばす（31_RailAction.md §3）
	std::unique_ptr<LaunchedEnemyPart> launchedEnemy_;
	// バリアの敵（31_RailAction.md §7 S4）
	std::unique_ptr<EnemyBarrierPart> enemyBarrier_;

	// 自機のビーム（チャージ射撃・ファンネル大）。撃っている間はレティクルへ付いていき、線分の上の敵へ間隔ごとにダメージ
	std::unique_ptr<PlayerBeamPart> playerBeam_;
	// 撃っているチャージビーム（0 なら撃っていない）
	PlayerBeamPart::BeamId chargeBeamId_ = PlayerBeamPart::kInvalidBeam;
	// 技の飛び道具（24 番 §15）。delay の間は溜めのエフェクトを出して待ち、ビームは撃ち終わったら収束のエフェクトを出す。
	// STG はレールで自機が進むので、溜め・ビーム・収束は毎フレーム自機（刃の根元）とレティクルに付けていく
	struct PendingMeleeLaunch {
		MeleeLaunch launch;
		int attackPower = 0;
		float timer = 0.0f;                  // 判定が出てから [秒]（自機の時間）
		bool fired = false;
		ArcanaEngine::Vector3 origin{ 0.0f, 0.0f, 0.0f };  // 放つ所（刃の根元）
		ArcanaEngine::Vector3 dir{ 0.0f, 0.0f, 1.0f };     // 飛ぶ向き（レティクルへ）
		ArcanaEngine::Vector3 span{ 1.0f, 0.0f, 0.0f };    // 斬撃の三日月の幅（刃の向き）
		PlayerBeamPart::BeamId beamId = PlayerBeamPart::kInvalidBeam;
		uint64_t chargeHandle = 0;           // 溜めのエフェクト（付いていかせる）
		uint64_t endHandle = 0;              // 収束のエフェクト（付いていかせ、消えたらこの飛び道具を終える）
		bool ended = false;                  // ビームを撃ち終わった（収束のエフェクトを出した）
	};
	std::vector<PendingMeleeLaunch> meleeLaunches_;
	float meleeLaunchChargeOffset_ = 2.0f;   // 溜め・収束のエフェクトを放つ所からどれだけ前に出すか [m]
	/// <summary>技の飛び道具の放つ所・向き・三日月の幅を、今の刃の根元とレティクルから取り直す</summary>
	/// <param name="l">飛び道具</param>
	void AimMeleeLaunch(PendingMeleeLaunch& l) const;
	/// <summary>技の飛び道具の溜め・収束のエフェクトを置く所（放つ所の meleeLaunchChargeOffset_ 前）</summary>
	/// <param name="l">飛び道具</param>
	/// <returns>ワールド座標</returns>
	ArcanaEngine::Vector3 MeleeLaunchFront(const PendingMeleeLaunch& l) const;
	/// <summary>技の飛び道具を放つ（Wave＝飛ぶ斬撃、Beam＝MeleeB4 のビーム）</summary>
	/// <param name="l">放つ物</param>
	void FireMeleeLaunch(PendingMeleeLaunch& l);
	/// <summary>技の飛び道具の待ち（溜め）と、ビームの撃ち終わり（収束）を進める</summary>
	/// <param name="dt">経過時間 [秒]（自機の弾と同じ時間）</param>
	void UpdateMeleeLaunches(float dt);
	/// <summary>自機のビームを進める（チャージビームの根元と向きをレティクルへ付け直してから）</summary>
	/// <param name="dt">自機の弾と同じ時間 [秒]</param>
	void UpdatePlayerBeams(float dt);
	/// <summary>自機のビームを全部止める（フェーズの切り替え・死亡演出・シーンの終わり）</summary>
	void StopAllPlayerBeams();
	// 飛行ユニット（サブ武器。20_Loadout.md §3）。付けている系統は LoadoutState。シューティングとボス戦の両方で RB の技を使う
	std::unique_ptr<FlightUnitPart> flightUnit_;
	// 拾ったアイテムとエーテルを右下に出す（22_ItemDrop.md。落とす・拾うのは RailStagePart の LootDrops）
	LootPickupLog lootLog_;
	/// <summary>飛行ユニットの毎フレーム（RB の入力・技・クールタイム。時間を握る演出・World 停止の間は止める）</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdateFlightUnit(ArcanaEngine::InputActionMap* actions);
	/// <summary>自機の攻撃力（メイン武器の加算・攻撃系の補正込み）。射撃・近接・支援射撃で使う</summary>
	/// <returns>攻撃力</returns>
	int ScaledPlayerAttack() const;
	/// <summary>右手のモデルを付けているメイン武器（LoadoutState）で作り直す。武器にモデルが無ければプレハブの weapon</summary>
	void RebuildMainWeaponModel();
	/// <summary>左手のモデルを付けている盾（LoadoutState）で作り直す。盾にモデルが無ければ描かない</summary>
	void RebuildShieldModel();
	/// <summary>付けている盾の移動速度の倍率（盾を構えている間は構えの倍率も掛ける）</summary>
	/// <returns>倍率（盾なし・構えていない時は 1）</returns>
	float ShieldMoveSpeedScale() const;
	/// <summary>盾を構えるボタン（ShieldGuard）を見て、このフレームに構えるかを決める（回避・近接・必殺技・ジャスト回避の間は構えない）</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdateShieldGuard(ArcanaEngine::InputActionMap* actions);
	/// <summary>付けている盾がビームシールドで、いま描くか</summary>
	/// <returns>描くなら true</returns>
	bool IsShieldBeamVisible() const;
	/// <summary>メイン武器のビームの刃をいま描くか（近接の間だけ伸びる）</summary>
	/// <returns>描くなら true</returns>
	bool IsWeaponBladeVisible() const;
	/// <summary>刃の軌跡をいま描くか（刃をしまった後も消え切るまで描く）</summary>
	/// <returns>描くなら true</returns>
	bool IsBladeTrailVisible() const;
	/// <summary>STG の自機を照準へ向ける（上の基準はカメラの上。体の中心まわりのずらしは位置を作るときに掛ける）</summary>
	/// <param name="toAim">自機から狙う点への向き（ワールド）</param>
	void ApplyRailAimRotation(const ArcanaEngine::Vector3& toAim);
	/// <summary>自機の判定の姿勢（中心＝体の中心・軸＝自機の回転。STG の移動状態は前傾）を Gameplay に入れる。敵弾・接触・デバッグ描画が同じものを使う</summary>
	void UpdatePlayerColliderPose();

	/// <summary>自機（新モデル PlayerModel）の姿勢：レールは射出口のけり出し（Launch）の最後のコマ＝飛ぶ姿勢、ボス戦（着陸で足場に着いた後も）は Stand</summary>
	void ApplyPlayerPose();

	// STG（Boss）専用ロジック一式（ボス生成・ボスAI・地上移動・ロックオン追従カメラ）。
	// StagePlayScene は IBossStageHost 経由でのみこれを操作する。
	std::unique_ptr<BossStagePart> bossStage_;
	// ボス撃破からリザルトまでの段取り（ヒットストップ→スロー→寄るカメラ→崩壊→STAGE CLEAR。23_StageClear.md §4 B）
	BossClearSequence clearSeq_;
	// ----- 致命の一撃（30 番 §3.1.7）。段取りとカメラは BossFinisher、ここは配線だけ -----
	BossFinisher bossFinisher_;
	/// <summary>致命の一撃を始められるか（ダウン中のボスに届き、自機がほかの演出・溜め・回避の途中でない）</summary>
	/// <returns>始められるなら true</returns>
	bool CanBeginBossFinisher() const;
	/// <summary>Y が押されたら致命の一撃を始める（B も押していれば溜めを優先）。近接の更新より前に呼ぶ</summary>
	/// <param name="actions">入力</param>
	void TryBeginBossFinisher(const ArcanaEngine::InputActionMap* actions);
	/// <summary>致命の一撃を進める（自機の位置と向き・ダメージ・世界の時間・ボスの起き上がり）</summary>
	void UpdateBossFinisher();
	/// <summary>致命の一撃を途中で止め、世界の時間を戻す（ボス戦を抜ける・自機やボスが倒れた時）</summary>
	void AbortBossFinisher();
	BossIntroPart bossIntro_;   // ボス戦の始まりの登場ムービー（普段の流れもリトライも Phase::kBoss に入った時に始める）
	/// <summary>撃破の瞬間の 1 枚が撮れたら、名前を付けて登録し直してリザルトへ渡す（StageClearRecord::SetCapture）</summary>
	void UpdateStageClearCapture();
	// ボス戦の床（石畳＋薄い水）。Boss フェーズ中だけ更新・描画する
	std::unique_ptr<BossArenaWater> bossWater_;
	// ボスの必殺技 GravityOrb の岩と演出（攻撃のステートが GetBossGravityOrb で受け取って始める）
	std::unique_ptr<BossGravityOrb> gravityOrb_;
	// GravityOrb で空を暗くしているか（Skybox の着色の切り替えを 1 回だけ出す）
	bool gravityOrbSkyDark_ = false;
	// IBossGravityOrbHost
	ArcanaEngine::IImGuiEditable* GetGravityOrbPlayer() const override;
	float GetGravityOrbGroundY() const override;
	void OnGravityOrbPlayerHit(float damageRatio) override;
	void ShakeGravityOrbCamera(float intensity, float duration) override;
	void SetGravityOrbSkyDark(bool dark) override;
	// 低空飛行の大河の水面。PSO はシーン初期化で作り、川のデータは雲の中で読む（13_RiverWater.md）
	std::unique_ptr<RiverWater> riverWater_;

	// プレイヤー：シーンの動的な一覧（GetDynamicAnimated）が所有、ここは参照用ポインタ
	// カメラのローカル空間で playerLocalOffset_ の位置に毎フレ配置する
	ArcanaEngine::AnimatedObject3DInstance* player_ = nullptr;

	// 武器（ソケット追従）：プレイヤーの手ボーンに毎フレ追従させる。
	// シーンの動的な一覧には入れず、順序制御のため明示的に Update/Draw する。
	std::unique_ptr<ArcanaEngine::Object3DInstance> weapon_;
	// 武器のランタイム追従ヘルパ。追従先ボーン/オフセット/enabled は毎フレ
	// player の WeaponParams コンポーネント（Inspector 編集・プレハブ保存）から同期する。
	// メイン武器（MainWeapon.json）がモデルを持つときは、オフセットはその武器の grip を使う。
	ArcanaEngine::BoneSocket weaponSocket_;
	// 銃口のワールド座標（UpdatePlayerAttachments で武器の行列から求める。武器のモデルが無ければ hasWeaponMuzzle_ = false）
	ArcanaEngine::Vector3 weaponMuzzle_{ 0.0f, 0.0f, 0.0f };
	bool hasWeaponMuzzle_ = false;
	/// <summary>弾・チャージビームを撃ち出す所（銃口。武器のモデルが無ければ自機の位置）</summary>
	/// <returns>ワールド座標</returns>
	ArcanaEngine::Vector3 PlayerShotOrigin() const;
	// 盾（左手のソケット追従、20 番 §2）。構成は付けている盾（Shield.json）の model / grip
	std::unique_ptr<ArcanaEngine::Object3DInstance> shield_;
	ArcanaEngine::BoneSocket shieldSocket_;
	// ビームシールドの本体（発生装置のモデルは shield_。ビームの盾を初めて付けたときに作る）
	std::unique_ptr<ArcanaEngine::BeamShieldRenderer> beamShield_;
	// メイン武器のビームの刃（20 番 §1.2。刃のある武器を初めて付けたときに作る）。近接の間だけ伸びる
	std::unique_ptr<ArcanaEngine::BeamBladeRenderer> weaponBlade_;
	// 刃の軌跡（24 番 §12。刃と一緒に作る）。自機の時間で進むので、ヒットストップ中は振った弧が止まって残る
	std::unique_ptr<ArcanaEngine::BladeTrailRenderer> bladeTrail_;
	ArcanaEngine::BladeTrailAppearance bladeTrailLook_;   // StagePlay.json "melee"."bladeTrail"
	// 飛ぶビームの刃（24 番 §14）：刃に判定を付けた振りのたびに、振った面の傾きの三日月の刃をレティクルへ飛ばす。
	// 射撃弾との違い：遅い（80m/s）・曲がらない・大きい・威力が高い。近くでは近接の判定と両方入る。StagePlay.json "melee"."bladeWave"
	std::string bladeWavePrefab_ = "PlayerBladeWave";
	float bladeWaveDamageScale_  = 1.5f;   // 近接の技の威力に掛ける倍率（技の倍率 1 なら通常弾の 1.5 倍）
	float bladeWaveSpeed_        = 80.0f;  // 速さ [m/秒]（通常弾よりずっと遅い）
	float bladeWaveDelayAfterSwing_ = 0.0f; // 振り切った（判定が消えた）後、さらにこれだけ待って撃つ [秒]
	// 撃つのを待っている飛ぶビームの刃（振り切ってから撃つ。近接のとどめを先に入れて吹っ飛ばしを起こすため。31 番 §3）
	struct PendingBladeWave {
		float wait = 0.0f;    // 撃つまでの残り [秒]（自機の弾と同じ時間）
		int attackPower = 0;  // 近接の技の威力
		float blowAway = 0.0f; // 撃った技の blowAway（強い範囲のとどめで吹っ飛ばす強さ）
	};
	std::vector<PendingBladeWave> pendingBladeWaves_;
	/// <summary>待ちが明けた飛ぶビームの刃を撃つ</summary>
	/// <param name="dt">経過時間 [秒]（自機の弾と同じ時間）</param>
	void UpdatePendingBladeWaves(float dt);
	float bladeWaveDistance_     = 40.0f;  // これだけ飛んだら消える [m]
	bool  bladeWaveRail_         = true;   // STG で飛ばす
	bool  bladeWaveBoss_         = true;   // ボス戦で飛ばす
	// 飛ぶ斬撃の強さの距離での変化（31 番 §3）。出てから strongDistance までは強い（威力 × strongDamageScale・見た目を
	// strongSizeScale 倍・strongEffect を付ける・とどめで吹っ飛ばす）。その後は威力が下がっていき、distance で falloffMinScale 倍
	float bladeWaveStrongDistance_    = 10.0f; // 強い範囲 [m]（撃った所から）
	float bladeWaveStrongDamageScale_ = 1.5f;  // 強い範囲の威力の倍率
	float bladeWaveFalloffMinScale_   = 0.4f;  // 届く距離の端での威力の倍率
	float bladeWaveStrongSizeScale_   = 1.5f;  // 強い範囲の見た目の大きさの倍率（当たりは変えない）
	std::string bladeWaveStrongEffect_;        // 強い範囲の間だけ付いていくエフェクト（空なら出さない）
	/// <summary>撃った飛ぶ斬撃 1 枚の状態</summary>
	struct BladeWaveRuntime {
		ArcanaEngine::Vector3 origin{ 0.0f, 0.0f, 0.0f }; // 撃った所（飛んだ距離を測る）
		float blowAway = 0.0f;   // 撃った技の blowAway
		int attackPower = 0;     // 近接の技の威力（吹っ飛ばした体のダメージの元）
		bool strong = true;      // まだ強い範囲か
		uint64_t effectHandle = 0; // 強い範囲のエフェクト
	};
	// キーは弾の見た目のプリミティブ（消えたら UpdateBladeWaves で忘れる）
	std::unordered_map<ArcanaEngine::PrimitiveInstance*, BladeWaveRuntime> bladeWaves_;
	/// <summary>飛ぶ斬撃の強い範囲の見た目とエフェクトを進め、消えた斬撃を忘れる</summary>
	void UpdateBladeWaves();
	/// <summary>飛ぶ斬撃が撃った所から飛んだ距離</summary>
	/// <param name="bullet">弾の見た目のプリミティブ</param>
	/// <param name="wave">斬撃の状態</param>
	/// <returns>距離 [m]</returns>
	float BladeWaveTraveled(ArcanaEngine::PrimitiveInstance* bullet, const BladeWaveRuntime& wave) const;
	/// <summary>飛ぶ斬撃の強い範囲を終える（見た目の大きさを戻し、エフェクトを止める）</summary>
	/// <param name="bullet">弾の見た目のプリミティブ</param>
	/// <param name="wave">斬撃の状態</param>
	void EndBladeWaveStrong(ArcanaEngine::PrimitiveInstance* bullet, BladeWaveRuntime& wave);
	bool weaponBladePreview_ = false; // Debug：近接でなくても出して調整する

	// シーン停止中（エディタ Pause = SceneTimeScale==0）だけレティクル照準追従を止め、
	// この向きで固定する。武器ソケットの確認・編集をしやすくする。再生中は通常照準。
	// 位置（クリップ追従）には影響しない。
	ArcanaEngine::Vector3 fixedPlayerFacing_{ 0.0f, 0.0f, 0.0f }; // 停止中の固定向き（rad, +Z正面）

	// ----- ImGui で編集可能な調整値（Resources/Json/Tuning/StagePlay.json に自動同期） -----
	ArcanaEngine::Vector3 playerLocalOffset_{ 0.0f, -0.5f, 6.0f };  // カメラローカルの中心位置（無入力時）
	// 攻撃中（最後の射撃/近接から moveStateDelay_ 秒以内）の移動速度倍率。STG・ボス戦共通。撃ちながらだと避けにくくする。
	// それ以外は「移動状態」＝全速・STG は当たり判定のカプセルをモデルと同じ角度に前へ傾ける。チャージだけなら移動状態のまま
	float   attackMoveSpeedScale_ = 0.6f;
	float   moveStateDelay_ = 1.0f;          // 最後の攻撃から移動状態になるまで [sec]
	float   moveStateLeanDeg_ = 70.0f;       // STG の滑空中の当たり判定の前傾 [deg]（滑空のクリップ RailGlide の体の角度に合わせる）
	float   timeSinceAttack_ = 1000.0f;      // 最後の攻撃からの経過（Player の時間）
	float   timeSinceShot_ = 1000.0f;        // 最後に撃ってからの経過（Player の時間。近接は数えない。ボス戦で moveStateDelay_ 秒以内はカメラの向きを向く）
	/// <summary>攻撃中か（最後に撃つ／近接を出してから moveStateDelay_ 秒以内と、近接の発生〜後隙中。チャージだけなら数えない）</summary>
	/// <param name="actions">アクションの入力</param>
	/// <returns>攻撃中なら true（移動速度を attackMoveSpeedScale_ 倍にする）</returns>
	bool    IsPlayerAttacking(ArcanaEngine::InputActionMap* actions) const;
	/// <summary>攻撃した印を付ける（最後の攻撃からの経過を 0 に戻す）</summary>
	void    MarkPlayerAttack() { timeSinceAttack_ = 0.0f; }
	int     playerBaseMaxHP_ = -1;           // 飛行ユニットの HP 上限の補正を掛ける前（プレハブの値。-1＝未取得）
	ArcanaEngine::Vector2 playerMoveSpeed_{ 5.0f, 5.0f };            // 入力1秒あたりのオフセット移動量（カメラ空間X/Y）
	ArcanaEngine::Vector2 playerClipMargin_{ 0.1f, 0.1f };           // クリップ空間で許す画面外マージン（X/Y）
	float   playerSmoothTime_ = 0.15f;                 // 慣性の指数減衰時定数（秒）：小さい=反応速い

	// ----- 射撃チューニング -----
	// 弾パラメータは弾プレハブの BulletParams、連射間隔はプレイヤープレハブの ChargeParams.fireRate に移行済み。
	float fireTimer_      = 0.0f;    // 次に撃てるまでの残り秒（ランタイム）
	float fireChordTimer_ = 0.0f;    // チャージ中に RT を押した後、Y+B を待って射撃を遅らせる残り秒（RT+Y+B の大技の見分け）

	// ----- 照準（aim）チューニング -----
	// カメラからの「狙いの面」までの距離。弾速・寿命とは独立。
	// 非ロックオン時、レティクル方向のレイがこの面と交わる点を target にする。
	// 値を増やすほど画面外の敵にもレティクルが効く（弾は当然そこまで届くとは限らない）。
	float aimPlaneDistance_ = 80.0f;
	float aimSmoothTime_   = 0.08f;   // Lerp 時定数（プレイヤー回転用、0.0=即時）
	float aimAssistPixelScale_ = 1.4f; // 見かけ半径×倍率＝スクリーン上のロックオン許容ピクセル
	float aimReticleOverlapRate_ = 0.5f; // レティクル半径×率をロックオン許容ピクセルに加算（輪が敵に掛かればロック）
	// ----- カメラ idle sway（Rail 中、止まって見えないよう微小に揺らす）-----
	bool    idleSwayEnabled_ = true;
	ArcanaEngine::Vector3 idleSwayRotAmp_ = { 0.0052f, 0.0070f, 0.0122f }; // pitch/yaw/roll 振幅 [rad]（≒0.3°/0.4°/0.7°）
	float   idleSwayPosAmp_ = 0.12f;                          // カメラ上方向の上下振幅 [m]
	float   idleSwaySpeed_ = 1.0f;                            // 揺れの速さ倍率
	float   idleSwayTime_ = 0.0f;
	/// <summary>Rail 中のカメラを、軸ごとに周期と位相をずらした sin で微小に揺らす（World 停止中は揺らさない）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void ApplyCameraIdleSway(float dt);
	float aimConvergePx_ = 160.0f;        // 非ロック時、画面上この距離内の敵がいれば弾の収束点をその敵の深さに合わせる（視差で外れるのを防ぐ）
	// レティクル外側パーツの中心からのオフセット範囲（pixel）
	float reticleOuterMinPx_ = 32.0f;
	float reticleOuterMaxPx_ = 128.0f;
	// レティクル外側パーツのスプライトサイズ範囲（pixel）
	float reticleOuterSizeMinPx_ = 32.0f;
	float reticleOuterSizeMaxPx_ = 64.0f;
	// ランタイム状態
	ArcanaEngine::Vector3 aimTarget_{ 0.0f, 0.0f, 0.0f };       // Lerp 済み（プレイヤー回転用）
	ArcanaEngine::Vector3 firingTarget_{ 0.0f, 0.0f, 0.0f };    // 即時（弾の発射方向用）
	ArcanaEngine::IImGuiEditable* lockedEnemy_ = nullptr;        // 現フレームのロックオン対象（ホーミング元・強）
	ArcanaEngine::IImGuiEditable* nearestEnemy_ = nullptr;       // 画面上で最近の敵（軽ホーミング先）
	bool    aimInitialized_ = false;

	// 入力で加算するオフセット / 慣性用速度（ランタイムのみ、JSON 非保存）
	ArcanaEngine::Vector2 playerInputOffset_{ 0.0f, 0.0f };
	ArcanaEngine::Vector2 playerVelocity_{ 0.0f, 0.0f };

	// 移動阻止(壁押し戻し)の前フレーム状態。立ち上がりエッジで MOVE_BLOCKED を出すため軸ごとに保持。
	bool prevMoveBlockedX_ = false;
	bool prevMoveBlockedY_ = false;

	// state.log 用のフレーム番号（このシーン開始からの経過フレーム。ArcanaAutoPlayer のハング/スタック判定の基準）。
	uint64_t stateFrame_ = 0;

	// レティクル
	std::unique_ptr<Reticle> reticle_;

	// ----- 精密射撃モード（PrecisionAim：LT / 右クリック ホールド）-----
	// 射撃間隔・チャージ・マルチロックは通常と同一仕様（ここでは何も変えない）。
	// FOV ズーム + エイム感度低下 + 周辺ぼかし/減光（PrecisionBlurEffect）で精密射撃を演出する。
	float precisionFovY_ = 0.30f;              // ズーム後の FovY（rad）。base より小さい＝寄る
	// プレイヤー位置を基準にしたカメラのローカルオフセット（右肩越し）。R(+X)/U(+Y)/F(+Z=前方)
	ArcanaEngine::Vector3 precisionCamOffset_{ 0.6f, 0.4f, -2.0f };
	float precisionFadeSpeed_ = 6.0f;          // モード ON/OFF 補間速度（/秒）
	float precisionStickScale_ = 0.4f;         // モード中のレティクル感度倍率（右スティック）
	float precisionVignette_ = 0.5f;           // 周辺減光の最大強度
	float precisionBlurIntensity_ = 1.0f;      // 周辺ぼかしの最大効き
	float precisionBlurInnerRadius_ = 0.30f;   // くっきり範囲（中央からの正規化距離）
	float precisionBlurFalloff_ = 0.40f;       // くっきり→最大ぼかしへの遷移幅
	float precisionBlurMaxPx_ = 10.0f;         // 周辺の最大ぼかし量（pixel）
	// ランタイム
	float precisionBlend_ = 0.0f;              // 0=通常, 1=精密モード全開（補間値）
	float baseFovY_ = 0.45f;                   // 通常時 FovY（Initialize でカメラから取得）

	// ----- クリップ面（JSON "camera.nearClip" / "camera.farClip"）-----
	// Camera の既定は near=0.1 / far=100 で、SetFarClip はプロジェクト内で一度も呼ばれていなかった
	// ＝100m より遠くが一切描画されていなかった。遠景・フォグ・広いレールには全く足りないので
	// StagePlay 側で明示的に設定する。near を上げているのは far を伸ばした分の深度精度確保のため。
	float cameraNearClip_ = 0.5f;
	float cameraFarClip_  = 5000.0f;
	float reticleBaseStickSpeed_ = 1200.0f;    // 通常時レティクル感度（Initialize で取得）

	/// <summary>精密射撃モード（LT / 右クリックのホールド）の補間値を進め、FOV・レティクル感度・周辺ぼかし/減光に反映する</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdatePrecisionAim(ArcanaEngine::InputActionMap* actions, float dt);
	/// <summary>
	/// プレイヤーのワールド位置を基準に、表示カメラを肩越し位置へ寄せる（向きは維持）。
	/// プレイヤー配置（基準カメラ）後に呼ぶ。precisionBlend_ で補間。
	/// </summary>
	/// <param name="playerWorldPos">自機のワールド位置</param>
	void ApplyPrecisionCamera(const ArcanaEngine::Vector3& playerWorldPos);

	// ----- チャージシステム -----
	float playerChargeLevel_ = -1.0f;       // -1=チャージなし, 0.0=未達成, 1=stage1達成, 2=stage2達成
	float chargeStage1Time_ = 3.0f;         // 1段階目完了までの秒数
	float chargeStage2Time_ = 6.0f;         // 2段階目完了までの秒数（合計時間）
	float chargeTimer_ = 0.0f;              // 現在のチャージ経過時間
	ArcanaEngine::EffectHandle chargeStartEffectHandle_ = ArcanaEngine::kInvalidEffectHandle; // charge_start エフェクト
	ArcanaEngine::EffectHandle chargeHoldEffectHandle_ = ArcanaEngine::kInvalidEffectHandle;   // charge_hold エフェクト（ループ）
	bool chargeStage1Triggered_ = false;    // 1段階目発動済みフラグ
	bool chargeStage2Triggered_ = false;    // 2段階目発動済みフラグ
	// チャージアニメーション用レティクル設定
	float outerChargeStartRadius_ = 150.0f;
	float outerChargeEndRadius_ = 60.0f;
	float outerChargeEasingDuration_ = 0.3f;
	float outerRotationSpeed_ = 90.0f;        // チャージ 1 段階目の外枠の回る速さ [度/秒]
	float outerRotationSpeedStage2_ = 120.0f; // チャージ 2 段階目の外枠の回る速さ [度/秒]（速いとチカチカする）

	// ----- 近接攻撃（コンボ）-----
	// B/Y どちらでも段が進む 4 段コンボと Y+B の溜め攻撃（24 番）。技の表は Resources/Json/Tuning/MeleeCombo.json。
	// 各技の発生/持続/後隙・受付猶予は技のプレハブの MeleeParams から読む。
	MeleeComboPart meleeCombo_;
	// ----- 道中の緩急（33 番）-----
	// 緊張度の計算・記録と Debug の「Pacing」ウィンドウ。シーンは入力（HP・画面内の数・撃破・ジャスト回避）を渡すだけ
	PacingPart pacing_;
	// ----- 自機のアニメ（25 番）-----
	// どのクリップをどう鳴らすかは Resources/Json/Tuning/PlayerAnim/*.json。シーンは行動の始まり・終わりを伝えるだけ
	PlayerAnimPart playerAnim_;
	ArcanaEngine::Vector2 playerAnimGroundMove_{ 0.0f, 0.0f };   // 地上の移動（自機の向きから見た向き。走りの向きを選ぶ）
	bool precisionHeld_ = false;                  // 精密射撃のボタンを押しているか
	bool  shieldGuarding_ = false;                // 盾を構えているか（UpdateShieldGuard が毎フレーム決める）
	float shieldGuardTime_ = 0.0f;                // 盾を構えてからの時間 [秒]（ジャストガードの判定。構えていない間は 0）
	float shieldGuardAngleDeg_ = 60.0f;           // 盾の構えで守る正面の角度（片側）[度]（StagePlay.json shieldGuard）
	float shieldGuardMoveSpeedScale_ = 0.5f;      // 盾を構えている間の移動速度の倍率（StagePlay.json shieldGuard）
	/// <summary>自機のアニメのモード（ボス戦・着陸で足場に着いた後は地上、それ以外は STG）</summary>
	/// <returns>モード</returns>
	PlayerAnimMode CurrentPlayerAnimMode() const;
	/// <summary>毎フレーム：押している間の状態（チャージ・精密射撃・必殺技）と移動を自機のアニメへ伝えて進める</summary>
	/// <param name="dt">経過時間 [秒]（自機のアニメと同じ時間）</param>
	void SyncPlayerAnim(float dt);
	/// <summary>地上の移動入力を、自機の向きから見た向き（x=右、y=前）にする</summary>
	/// <param name="moveDelta">移動入力（カメラから見た向き）</param>
	/// <returns>自機から見た移動</returns>
	ArcanaEngine::Vector2 GroundMoveToPlayerLocal(ArcanaEngine::Vector2 moveDelta) const;
	/// <summary>回避を始めた：入力の向きから回避のアニメの状態を選んで鳴らす</summary>
	/// <param name="moveDelta">移動入力</param>
	/// <param name="startClipTime">始めるコマの時刻 [秒]（ジャスト回避の分身の続きから。0 なら最初から）</param>
	void TriggerDodgeAnim(ArcanaEngine::Vector2 moveDelta, float startClipTime = 0.0f);
	/// <summary>回避のアニメ（STG・地上の全部の向き）をやめる。ジャスト回避の派生を選んだ時、元の回避の続きを出さない</summary>
	void StopDodgeAnim();
	// 近接判定の生成をプレイヤー原点（足元）から world-up にこの高さ持ち上げる（体の中心へ）。
	// 足元原点のままだと地上戦で攻撃が地面にめり込むため。StagePlay.json "melee" に保存。
	float meleeOriginHeight_ = 1.0f;
	// 近接判定＋見た目のサイズ倍率。STG は当てづらいのでプレハブ基準(=1.0)、ボス戦は当てやすすぎるので縮小。
	// SpawnComboMelee が phase_ で使い分ける。StagePlay.json "melee" に保存。
	float meleeBossSizeScale_ = 0.5f;
	// 近接が当たった時の手応え（24 番 §12・§13）。止める長さは技ごとの段階（MeleeCombo.json の hitStop と hitStopSeconds）、
	// ここは止め方と揺れ。ジャスト回避の反撃は「長」以上
	// StagePlay.json "melee" に保存
	float meleeHitStopPlayerScale_ = 0.0f;   // ヒットストップ中の自機の時間の倍率（0＝当てた姿勢で止まる）
	float meleeHitStopWorldScale_  = 0.1f;   // ヒットストップ中の敵・世界の時間の倍率
	float meleeHitShakePerSecond_  = 0.6f;   // カメラの揺れの強さ＝ヒットストップの長さ × これ
	float meleeHitShakeTail_       = 0.08f;  // カメラの揺れの長さ＝ヒットストップの長さ ＋ これ [秒]

	// ----- IMeleeComboHost 実装（private override。MeleeComboPart 経由のみ）-----
	/// <summary>近接の判定を出す（足元から meleeOriginHeight_ 持ち上げ、ボス戦は小さく）</summary>
	/// <param name="prefab">判定のプレハブ名</param>
	/// <param name="damageScale">攻撃力に掛ける倍率</param>
	/// <param name="rehitInterval">同じ相手にもう一度当たれるまでの実時間 [秒]（0 以下なら 1 回だけ）</param>
	/// <param name="durationScale">判定の当たっている時間に掛ける倍率（技の tempo の逆数）</param>
	/// <param name="maxHits">多段の判定が同じ相手に当たる回数の上限（0 で上限なし）</param>
	void SpawnComboMelee(const std::string& prefab, float damageScale, float rehitInterval, float durationScale, int maxHits) override;
	/// <summary>技の飛び道具をレティクルへ飛ばす（delay があれば溜めてから）</summary>
	/// <param name="launch">飛ばす物</param>
	/// <param name="damageScale">技の威力の倍率</param>
	void LaunchComboProjectile(const MeleeLaunch& launch, float damageScale) override;
	/// <summary>自機のクリップを再生する</summary>
	/// <param name="clip">.anim のパス</param>
	/// <param name="speed">再生速度</param>
	/// <param name="fade">フェードの時間 [秒]</param>
	/// <param name="loop">繰り返すか</param>
	void PlayComboClip(const std::string& clip, float speed, float fade, bool loop, float startClipTime) override;
	/// <summary>攻撃・溜めが終わったので、自機の姿勢をいつもの姿勢へ戻す（ApplyPlayerPose）</summary>
	void RestoreComboPose() override;
	/// <summary>
	/// 攻撃・溜めを出した（MarkPlayerAttack）。技は始まった時の向きで出すので、ボス戦はスティックが倒れていればその方へすぐ向き直り、
	/// この技の判定を出す向き（meleeBasis*）をここで決める（ボス戦＝自機の向き / STG・ジャスト回避の派生＝ComputeAimBasis）
	/// </summary>
	void OnComboAttackStarted() override;
	/// <summary>銃のチャージを使い切る（RT+Y+B の大技）</summary>
	/// <returns>使う前のチャージの段階（0＝無し, 1, 2）</returns>
	int ConsumeGunCharge() override;
	/// <summary>aim 基底（前=自機→firingTarget、右=worldUp×前、上=前×右）を求める。近接派生中は対象敵を直接向く</summary>
	/// <param name="right">右の向き</param>
	/// <param name="up">上の向き</param>
	/// <param name="forward">前の向き</param>
	void ComputeAimBasis(ArcanaEngine::Vector3& right, ArcanaEngine::Vector3& up, ArcanaEngine::Vector3& forward) const;

public:
	/// <summary>
	/// 近接攻撃の発生〜後隙中・回避の行動ロック・分身の選択中・必殺技中・雲の上の回り込み中で、
	/// 他の行動（射撃/回避/近接）が禁止されているか。
	/// </summary>
	/// <returns>禁止されていれば true</returns>
	bool IsActionLocked() const { return meleeCombo_.IsLocked() || dodgeActionLockTimer_ > 0.0f || jdSelecting_ || specialActive_ || IsCloudTopIntroActive(); }
private:

	// ----- ジャスト回避演出 -----
	bool  justDodgeActive_ = false;
	float justDodgeTimer_ = 0.0f;
	float justDodgeDuration_ = 1.5f;
	float justDodgeFadeIn_ = 0.15f;
	float justDodgeFadeOut_ = 0.3f;
	ArcanaEngine::IImGuiEditable* justDodgeTarget_ = nullptr;

	// ----- 回避 / ジャスト回避メカニクス -----
	// 無敵の点滅色は「無敵の発生源」で出し分ける（被弾=赤/白・回避=水色・ジャスト=点滅なし）。
	bool  wasInvincible_ = false;        // 前フレーム無敵だったか（無敵終了時に通常色へ戻す用）

	// 通常回避（ダッシュ＋無敵窓）。タイマー類は実時間（UI グループ dt）で進める。
	bool  dodgeActive_ = false;          // 回避無敵が有効か
	float dodgeTimer_ = 0.0f;            // 回避開始からの経過 [sec]
	float dodgeJustWindow_ = 0.15f;      // ジャスト成立窓：入力後この秒数以内に被弾接触すると成立（StagePlay.json の dodge.justWindow。機動系の延長は判定の所で足す）
	float dodgeIFrameDuration_ = 0.4f;   // 回避無敵：入力後この秒数まで被弾無効（justWindow を内包）
	float dodgeCooldown_ = 0.6f;         // 回避クールダウン [sec]
	float dodgeCooldownTimer_ = 0.0f;    // クールダウン残り
	float dodgeActionLock_ = 0.25f;      // 回避中の行動ロック秒（IsActionLocked に合流）
	float dodgeActionLockTimer_ = 0.0f;  // 行動ロック残り
	ArcanaEngine::Vector2 dodgeImpulse_{ 22.0f, 18.0f }; // ダッシュ初速（画面平面 X/Y, units/sec、playerVelocity_ に加算）

	// ジャスト回避スロー（受付期限モデル：将来の分身カウンターで延長/短縮できる構造）
	float justDodgeSlowWorld_ = 0.3f;       // 成立中の World 時間倍率（Player/UI は等速）
	float justDodgeReceiptWindow_ = 3.0f;   // 追加入力の受付期間（=基本スロー長）[sec]
	bool  justDodgeCounterActive_ = false;  // 追加入力アクション進行中フック（true の間は受付終了を保留）
	float justDodgeFadeOutTimer_ = -1.0f;   // フェードアウト経過（-1=未フェード）

	// 回復
	// デフォルトHeal(R/X) = 大回復・固定回数制（STG/ボスごとに上限）。
	// 左派生（分身カウンター）= 小回復・回数無制限（ジャスト回避できる限り何度でも）。
	int   healUsedStg_     = 0;  // STG で使った回復回数（デフォルトHealのみカウント）
	int   healUsedBoss_    = 0;  // ボスで使った回復回数（同上）
	int   healMaxStg_      = 2;  // STG 回復上限（デフォルトHeal用、小さめ）
	int   healMaxBoss_     = 2;  // ボス 回復上限
	int   healAmount_      = 20; // デフォルトHealの回復量（大）
	int   healSmallAmount_ = 5;  // 左派生の小回復量

	// 必殺技の種別（装備制：Storm Lock or Shatterline の2択、片方のみ持込）。
	// 本来は発動ボタン共通（L3/F=Ultimate）だが、デバッグでは別キーで両方試せるよう分離する。
	enum class SpecialKind { kStormLock, kShatterline };
	SpecialKind equippedSpecial_ = SpecialKind::kStormLock; // 現在装備中の必殺技

	// 必殺技ゲージ（UI 未実装。ゲージ本体だけ先に持つ）
	float specialGauge_         = 0.0f;   // 現在値（0..specialGaugeMax_）
	float specialGaugeMax_      = 100.0f; // 装備中種別の実効上限（種別切替でミラー更新）
	float specialGaugeMaxStormLock_   = 100.0f; // Storm Lock のゲージ上限
	float specialGaugeMaxShatterline_ = 120.0f; // Shatterline のゲージ上限
	float dodgeSpecialGaugeGain_ = 8.0f;  // 追加回避1回ぶんの加算量
	// 近接ヒットでの加算は技ごと（MeleeCombo.json の gaugeGain）。持続あて（出だし以外）はこの倍率を掛ける
	float meleeLateGaugeRate_   = 0.5f;
	/// <summary>プレイヤー近接が敵/ボスに当たった直後に、技のゲージ量と本あて・持続あてに応じて必殺技ゲージを足す</summary>
	/// <param name="target">当たった相手</param>
	/// <param name="prefabName">近接のプレハブ名（使わない）</param>
	/// <param name="clean">本あて（出てから cleanWindow 以内）なら true</param>
	void OnPlayerMeleeHit(ArcanaEngine::IImGuiEditable* target, const std::string& prefabName, bool clean, int hitIndex) override;
	/// <summary>飛ぶ斬撃のダメージを飛んだ距離で決め直す（強い範囲は上げ、その後は下げていく）。ほかの弾はそのまま</summary>
	/// <param name="bullet">弾の見た目のプリミティブ</param>
	/// <param name="target">当たった相手</param>
	/// <param name="damage">弾のダメージ</param>
	/// <returns>入れるダメージ</returns>
	int AdjustPlayerBulletDamage(ArcanaEngine::PrimitiveInstance* bullet, ArcanaEngine::IImGuiEditable* target, int damage) override;
	/// <summary>飛ぶ斬撃が強い範囲でとどめを刺したら、倒した雑魚を吹っ飛ばす（31 番 §3）</summary>
	/// <param name="bullet">弾の見た目のプリミティブ</param>
	/// <param name="target">当たった相手</param>
	void OnPlayerBulletHit(ArcanaEngine::PrimitiveInstance* bullet, ArcanaEngine::IImGuiEditable* target) override;
	/// <summary>自機の弾の線分を、撃てる爆弾とバリアに当てる（31 番 §7）。バリアを通るのは飛ぶ斬撃でない貫通弾だけ</summary>
	/// <param name="from">線分の始点（ワールド）</param>
	/// <param name="to">線分の終点（ワールド）</param>
	/// <param name="radius">弾の当たりの半径 [m]</param>
	/// <param name="damage">弾のダメージ</param>
	/// <param name="penetrate">貫通する弾か</param>
	/// <param name="blade">近接から出た飛ぶ斬撃か</param>
	/// <returns>弾が止まって消える所の割合 0〜1。止まらなければ負</returns>
	float OnPlayerBulletSweep(const ArcanaEngine::Vector3& from, const ArcanaEngine::Vector3& to,
		float radius, int damage, bool penetrate, bool blade) override;
	/// <summary>吹っ飛ばした元の敵は消える時に爆発音を鳴らさない（飛ぶ体の爆発で鳴らす。31 番 §3）</summary>
	/// <param name="dead">消す敵</param>
	/// <returns>鳴らすなら true</returns>
	bool ShouldPlayDeathSound(ArcanaEngine::IImGuiEditable* dead) const override;
	/// <summary>近接の判定を刃に付ける時の、刃の根元と刃先（メイン武器のビームの刃。伸び切った長さ＋reach）</summary>
	/// <param name="reachRail">STG で刃先より先へ伸ばす長さ</param>
	/// <param name="reachBoss">ボス戦で刃先より先へ伸ばす長さ</param>
	/// <param name="outRoot">根元（ワールド）</param>
	/// <param name="outTip">伸ばした刃先（ワールド）</param>
	/// <returns>刃のある武器なら true</returns>
	bool GetMeleeBladeSegment(float reachRail, float reachBoss, ArcanaEngine::Vector3& outRoot, ArcanaEngine::Vector3& outTip) const override;
	/// <summary>
	/// 飛ぶビームの刃を 1 枚撃つ。射撃弾と同じく刃の根元からレティクル（firingTarget_）へ飛ぶが、曲がらない。
	/// 刃の向きを三日月の幅にして傾ける
	/// </summary>
	/// <param name="attackPower">近接の技の威力（これに bladeWaveDamageScale_ を掛ける）</param>
	/// <param name="blowAway">撃った技の blowAway（強い範囲のとどめで吹っ飛ばす強さ。0 なら飛ばさない）</param>
	void FireBladeWave(int attackPower, float blowAway);

	// クールタイム（両必殺技共通）。発動終了でタイマー開始、>0 の間は再発動不可。
	float specialCooldown_      = 30.0f;  // クールタイム長（秒）
	float specialCooldownTimer_ = 0.0f;   // クールタイム残り（秒、ランタイム）

	// 必殺技中の無敵フラグ（後隙では false にして被弾可能にする）。既定 true。
	// 入力ロックは specialActive_ で別途継続するので、後隙=「入力不可だが無敵なし」を実現する。
	bool specialInvincible_ = true;

	// 必殺技中の固定の構え向き（レティクル追従を止めて正面＝+Z で構える）。両必殺技共通。
	ArcanaEngine::Vector3 specialFirmFacing_{ 0.0f, 0.0f, 0.0f };

	// スコア
	int   justDodgeScore_ = 200; // ジャスト回避 1 回の加点（調整可）

	// ----- 分身カウンター（ジャスト回避派生）-----
	// 方向→アクション割当: 上=近接強 / 右=近接弱 / 下=追加回避 / 左=回復（Phase2 で各アクション実装）。
	enum class CounterDir { kNone, kUp, kRight, kDown, kLeft };
	bool       jdSelecting_ = false;               // 分身プレビュー表示中（方向入力待ち）
	CounterDir jdChosen_    = CounterDir::kNone;     // 確定した派生方向（Phase2 で参照）
	ArcanaEngine::IImGuiEditable* jdCounterTarget_ = nullptr;    // カウンター対象敵（ジャストした攻撃の発生元）
	std::vector<ArcanaEngine::IImGuiEditable*> jdClones_;        // 分身ビジュアル（AnimatedObject3D。index=CounterDir-1）
	// 各方向の分身モデルパス（スキニングのモデル。方向ごとに持つ）。2026-10-19 自機と同じ新モデルに
	std::string jdClonePath_[4] = {
		"Resources/Models/Player/PlayerModel/PlayerModel.mesh", // Up
		"Resources/Models/Player/PlayerModel/PlayerModel.mesh", // Right
		"Resources/Models/Player/PlayerModel/PlayerModel.mesh", // Down
		"Resources/Models/Player/PlayerModel/PlayerModel.mesh", // Left
	};
	// 分身は方向ごとの次の行動のクリップの序盤をスローで見せる（上＝Y4 の後の溜めの構え・右＝B4 の後の溜めの構え・
	// 下＝回避・左＝回復。24 番 §11）。選んだら本体は分身のコマの続きから鳴らす
	float   jdClonePreviewSpeed_ = 0.2f;           // 分身の再生速度（クリップの速さに掛ける倍率。UI の時間で進む）
	float   jdClonePreviewEnd_[4] = { 0.5f, 0.5f, 0.5f, 0.5f }; // 分身を止めるコマ（クリップの長さに対する割合 0〜1。Up/Right/Down/Left）
	float   jdCloneHoldTime_[4]   = {};            // 今の分身を止めるコマの時刻 [秒]（出す時に決める）
	float   jdCloneOffset_     = 4.0f;             // 分身の表示オフセット距離（画面平面 units）
	ArcanaEngine::Vector4 jdCloneColor_{ 0.4f, 0.8f, 1.0f, 0.45f }; // 分身の半透明色
	float   jdSpreadTimer_     = 0.0f;            // 分裂アニメ経過（中心→各方向へ広がる）
	float   jdSpreadDuration_  = 0.15f;           // 分裂アニメ時間（秒）
	bool    jdMerging_         = false;           // 集合アニメ中（無選択で受付終了→中心へ戻る）
	float   jdMergeTimer_      = 0.0f;            // 集合アニメ経過
	float   jdMergeDuration_   = 0.2f;            // 集合アニメ時間（秒）
	float   jdSelectThreshold_ = 0.5f;            // (未使用・互換のため温存) 方向確定に必要な入力量

	// ----- ジャスト回避の見せ方（24 番 §16）-----
	// 案 A＝分身（clones）／案 B＝分身なし・カメラで自機左／UI 中央／敵右（camera）。StagePlay.json の justDodge.presentation
	enum class JdPresentation { kClones, kCamera };
	// 既定は案 B（2026-12-06 ユーザー決定：月次提出は B。どちらにするかは他の人に遊んでもらって決める）
	JdPresentation jdPresentation_ = JdPresentation::kCamera;
	// 近接派生中の世界の速さ。0＝止める（前からの動き）／0 より大きい＝止めずに進める（自機はジャスト回避中の無敵のまま）。
	// 止めない時は詰め寄り・ワープの行き先を毎フレームの敵の位置で取り直す
	float   jdMeleeWorldScale_ = 0.0f;
	ArcanaEngine::Vector3 jdApproachDir_{ 0.0f, 0.0f, 0.0f };   // STG の詰め寄り：敵から見た詰め寄る先の向き（行き先を取り直す時に使う）
	JustDodgeMenuPart   jdMenu_;                  // ひし形・残り時間の輪・ボタン表示・成功の文字（両案共通）
	JustDodgeCameraPart jdCameraPart_;            // 案 B のカメラ
	bool    jdStanceActive_   = false;            // 案 B：自機がその場で構えのクリップをスローで流しているか
	float   jdStanceHoldTime_ = 0.0f;             // 案 B：構えを止めるコマの時刻 [秒]

	/// <summary>案 B（カメラ）の見せ方か</summary>
	/// <returns>camera なら true</returns>
	bool IsJdCameraPresentation() const { return jdPresentation_ == JdPresentation::kCamera; }
	/// <summary>案 B：自機に上の分身と同じ構え（Y4 の後の溜めの構え）をスローで流し始める</summary>
	void StartJdStance();
	/// <summary>案 B：構えを止めるコマまで来たら止める</summary>
	void UpdateJdStance();
	/// <summary>案 B：構えをやめる（選ばずに時間切れ・リトライ）</summary>
	void EndJdStance();
	/// <summary>ボス戦の近接派生のワープ先（ボスの本体の向きの後ろ・高さは自機の地面のまま）</summary>
	/// <param name="from">今の自機の位置</param>
	/// <param name="outGoal">ワープ先</param>
	/// <returns>ボスの本体が取れたら true</returns>
	bool ComputeBossWarpGoal(const ArcanaEngine::Vector3& from, ArcanaEngine::Vector3& outGoal) const;
	/// <summary>STG の近接派生：世界を止めない時、詰め寄りの行き先と戻り先を今の敵・カメラの位置で取り直す</summary>
	void RefreshJdMeleeGoal();
	/// <summary>ジャスト回避の UI の中心・分身の位置を画面へ写し、時間を進める（カメラが決まった後に呼ぶ）</summary>
	/// <param name="actions">入力（ボタン表示）</param>
	/// <param name="dt">経過時間 [秒]（UI の時間）</param>
	void UpdateJustDodgeMenu(ArcanaEngine::InputActionMap* actions, float dt);
	/// <summary>案 B のカメラを重ねる（近接派生のカメラの後に呼ぶ）</summary>
	/// <param name="playerWorldPos">自機のワールド位置</param>
	void ApplyJustDodgeCameraB(const ArcanaEngine::Vector3& playerWorldPos);

	// カメラ引き（ジャスト回避中。精密カメラより優先）
	float jdCamPullback_     = 8.0f;   // forward 逆方向への後退量（units、引き）
	float jdCamFovAdd_       = 0.06f;  // 引き時に加える FovY（rad、視野を広げる）
	float jdEffectIntensity_ = 0.0f;   // 演出強度(0..1)。UpdateJustDodgeEffect が更新し、カメラ引きブレンドに使う

	// ----- 分身カウンター派生（Phase2）アクション中の状態 -----
	// 派生確定後 justDodgeCounterActive_=true の間は受付期限が延長され、世界スローも継続する。
	enum class JdActionPhase { kNone, kApproach, kActive, kReturn };
	JdActionPhase jdActionPhase_ = JdActionPhase::kNone;
	ArcanaEngine::Vector2 jdReturnOffset_{ 0.0f, 0.0f }; // テレポート前の playerInputOffset_。復帰時に補間で戻す。
	float   jdActionPhaseTimer_ = 0.0f;    // 現フェーズ経過秒（実時間=UI dt）
	float   jdChargeStartTime_  = 0.0f;    // 近接派生：選んだ分身がもう溜めていた時間 [秒]（詰め寄り・ワープの後の溜めをここから続ける）

	// 近接派生（Up/Right）共通パラメータ
	float jdMeleeApproachDuration_ = 0.18f;   // 詰め寄り補間時間
	float jdMeleeReturnDuration_   = 0.25f;   // 元位置への戻り補間時間
	float jdMeleeApproachDist_     = 4.0f;    // 対象敵から手前にこの距離だけ離した位置を目標にする
	ArcanaEngine::Vector2 jdMeleeApproachStart_{ 0.0f, 0.0f }; // (未使用、互換のため温存)
	ArcanaEngine::Vector2 jdMeleeApproachGoal_{ 0.0f, 0.0f };  // (未使用)

	// 近接派生はワールド座標で補間する（camera-local 平面では z 差が出て melee 判定が届かないため）。
	// Approach: jdApproachWorldStart_ → jdApproachWorldGoal_（敵手前）
	// Active  : jdApproachWorldGoal_ で停滞して melee 発生
	// Return  : jdApproachWorldGoal_ → jdReturnWorldPos_（派生開始時のワールド位置）
	ArcanaEngine::Vector3 jdApproachWorldStart_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 jdApproachWorldGoal_{ 0.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 jdReturnWorldPos_{ 0.0f, 0.0f, 0.0f };

	// 近接コンボの技の判定を出す向き（技が始まった時に OnComboAttackStarted で決め、その技の判定はすべてこの向き）
	ArcanaEngine::Vector3 meleeBasisRight_{ 1.0f, 0.0f, 0.0f };
	ArcanaEngine::Vector3 meleeBasisUp_{ 0.0f, 1.0f, 0.0f };
	ArcanaEngine::Vector3 meleeBasisForward_{ 0.0f, 0.0f, 1.0f };

	// 近接派生中のカメラオフセット（プレイヤーローカル基底：right/up/forward）
	// forward = プレイヤー→対象敵。本値は「プレイヤー位置からのオフセット」。
	// 左斜め後ろ＝右-、上+、前-（後ろ）になるよう既定値を設定。
	ArcanaEngine::Vector3 jdMeleeCameraOffset_{ -3.0f, 2.5f, -5.0f };
	// 注視点オフセット（プレイヤーと敵の中点を基準）
	ArcanaEngine::Vector3 jdMeleeCameraLookOffset_{ 0.0f, 1.0f, 0.0f };
	bool    jdMeleeCameraActive_ = false; // 近接派生中は ApplyJustDodgeMeleeCamera で上書きする

	// ----- ボス戦：近接派生はワープ（瞬間移動）＋カメラは最短経路で回り込む -----
	// プレイヤーは即座にワープするが、カメラは古い位置から新フレーミングへ「最短ヨー」で寄せる
	// （対象を挟んで反対側へ移動するため、素の値だと yaw が反転して不自然になる。wrap 補正で短い方を通す）。
	float jdBossWarpDelay_        = 0.12f;   // トリガーからワープ実行までの待機（STGの詰め寄りダッシュ時間とは別概念）
	float jdBossCamSwingDuration_ = 0.35f;   // ワープ直後、カメラが最終フレーミングへ寄りきるまでの時間
	float jdBossCamSwingTimer_    = 0.0f;
	bool  jdBossMeleeCamActive_   = false;   // ワープ実行後～派生終了まで true（ワープ前の待機中は既存の自由/ロックオンカメラのまま）
	float jdBossCamSwingStartYaw_    = 0.0f; // ワープ実行の瞬間に採取したカメラの実位置（対象中心の球面座標）
	float jdBossCamSwingStartPitch_  = 0.0f;
	float jdBossCamSwingStartRadius_ = 0.0f;

	/// <summary>ワールド座標を対象（ボス）中心の球面座標にする（近接カメラの最短経路回り込みで使用）</summary>
	/// <param name="p">変換する点</param>
	/// <param name="pivot">球の中心（対象の中心）</param>
	/// <param name="outYaw">方位角 [rad]</param>
	/// <param name="outPitch">仰俯角 [rad]</param>
	/// <param name="outRadius">中心からの距離 [m]</param>
	void ToSphericalAroundPivot(const ArcanaEngine::Vector3& p, const ArcanaEngine::Vector3& pivot, float& outYaw, float& outPitch, float& outRadius) const;
	/// <summary>対象（ボス）中心の球面座標をワールド座標にする（ToSphericalAroundPivot の逆）</summary>
	/// <param name="pivot">球の中心（対象の中心）</param>
	/// <param name="yaw">方位角 [rad]</param>
	/// <param name="pitch">仰俯角 [rad]</param>
	/// <param name="radius">中心からの距離 [m]</param>
	/// <returns>ワールド座標</returns>
	ArcanaEngine::Vector3 FromSphericalAroundPivot(const ArcanaEngine::Vector3& pivot, float yaw, float pitch, float radius) const;

	// 追加回避（Down）派生：許容枠を一時拡張＋戻し補間＋射撃禁止
	bool    jdDodgeMarginActive_   = false;    // 拡張クリップ枠が有効か（戻し中も true）
	float   jdDodgeMarginTimer_    = 0.0f;     // 戻し補間タイマー（0..jdDodgeReturnDuration_）
	bool    jdDodgeReturning_      = false;    // 拡張→通常へ補間中
	ArcanaEngine::Vector2 jdDodgeExpandedMargin_{ 0.8f, 0.8f }; // 拡張時のクリップマージン
	float   jdDodgeReturnDuration_ = 0.35f;    // 戻し時間
	ArcanaEngine::Vector2 jdDodgeReturnFromOffset_{ 0.0f, 0.0f }; // 戻し開始時の playerInputOffset_（押し戻し補間用）

	// ボス戦：プレイヤーの向き。通常時は移動入力方向、ジャスト回避中は攻撃元（ボス）方向へ向く。
	// STG はレティクル追従のまま（この値は使わない）。yaw のみ（pitch=0＝地上を走る通常キャラ）。
	float bossFacingYaw_ = 0.0f;            // 現在の向き（rad）。無入力時は保持
	bool  bossFacingInit_ = false;          // 初回サンプリング済みフラグ
	float bossFacingTurnSmoothTime_ = 0.10f; // 旋回の指数減衰時定数（小さいほど機敏）

	/// <summary>ジャスト回避中のカメラ引き（精密カメラの後の eye から forward の逆へ下げ、FovY を広げる）</summary>
	/// <param name="playerWorldPos">自機のワールド位置</param>
	void ApplyJustDodgeCamera(const ArcanaEngine::Vector3& playerWorldPos);
	/// <summary>近接派生中のカメラ（STG は自機の左斜め後ろ、ボス戦はワープ後に最短ヨーで回り込む）で上書きする</summary>
	/// <param name="playerWorldPos">自機のワールド位置</param>
	void ApplyJustDodgeMeleeCamera(const ArcanaEngine::Vector3& playerWorldPos);
	/// <summary>分身カウンター派生のアクション（詰め寄り → 攻撃 → 戻り、追加回避の戻しなど）を進める</summary>
	/// <param name="dt">経過時間 [秒]（実時間）</param>
	void UpdateJustDodgeCounterAction(float dt);
	/// <summary>分身カウンター派生のアクションを終える（止めていたワールドの時間を元のスローへ戻す）</summary>
	void EndJustDodgeCounterAction();
	/// <summary>4 方向の分身（半透明の自機と同じモデル）を出し、方向ごとの次の行動のクリップをスローで流し始める</summary>
	void SpawnJustDodgeClones();
	/// <summary>分身が見せる次の行動のクリップ（上・右＝溜めの構え、下＝回避、左＝回復。今のモードの物）</summary>
	/// <param name="dir">方向</param>
	/// <param name="outPath">.anim のパス</param>
	/// <param name="outSpeed">本体が鳴らす時の再生速度</param>
	/// <returns>クリップがあれば true</returns>
	bool GetJdCloneClip(CounterDir dir, std::string& outPath, float& outSpeed) const;
	/// <summary>ボス戦：分身をその位置からボスの本体へ向ける（STG は出した時の自機の向きのまま）</summary>
	/// <param name="clone">分身</param>
	void FaceJdCloneToCounterTarget(ArcanaEngine::IImGuiEditable* clone) const;
	/// <summary>分身の分裂・集合のアニメと位置を進め、アクションボタンで方向を確定する</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="moveDelta">移動入力（-1..1。追加回避の方向に使う）</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateJustDodgeClones(ArcanaEngine::InputActionMap* actions, ArcanaEngine::Vector2 moveDelta, float dt);
	/// <summary>分身をすべて破棄する</summary>
	void ClearJustDodgeClones();
	/// <summary>
	/// アクションボタン (MeleeStrong=Up / MeleeWeak=Right / Dodge=Down / Heal=Left) で方向確定。
	/// 確定したら TriggerCloneCounterAction を呼ぶ。
	/// </summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="moveDelta">移動入力（-1..1。追加回避の方向に使う）</param>
	/// <returns>確定したら true</returns>
	bool TrySelectCloneByAction(ArcanaEngine::InputActionMap* actions, ArcanaEngine::Vector2 moveDelta);
	/// <summary>選ばれた方向の派生を発動する（分身はすべて破棄し、プレイヤーを分身位置へテレポート・該当アクションを発動）</summary>
	/// <param name="dir">確定した方向</param>
	/// <param name="moveDelta">移動入力（-1..1。追加回避の方向に使う）</param>
	void TriggerCloneCounterAction(CounterDir dir, ArcanaEngine::Vector2 moveDelta);
	/// <summary>派生の準備：分身のコマと位置を覚え、ひし形を閉じ、分身を消して自機を再表示する</summary>
	/// <param name="dir">確定した方向</param>
	/// <param name="hasClonePos">選んだ分身の位置が取れたか</param>
	/// <param name="clonePos">選んだ分身の位置</param>
	/// <returns>本体が続きから鳴らすアニメの時刻 [秒]</returns>
	float PrepareCloneCounterAction(CounterDir dir, bool& hasClonePos, ArcanaEngine::Vector3& clonePos);
	/// <summary>自機の HP を回復する（無敵で HP.enabled が切れていても効く。最大 HP で止める）</summary>
	/// <param name="amount">回復する量（0 以下なら何もしない）</param>
	void HealPlayer(int amount);
	/// <summary>派生の回復（小回復・無制限）：HP を回復し、回復の音とアニメを鳴らす</summary>
	/// <param name="cloneClipTime">アニメの開始時刻 [秒]</param>
	void ApplyCounterHeal(float cloneClipTime);
	/// <summary>ボス戦（地上文脈）の派生を発動する</summary>
	/// <param name="dir">確定した方向</param>
	/// <param name="moveDelta">移動入力（-1..1。追加回避の方向に使う）</param>
	/// <param name="cloneClipTime">アニメの開始時刻 [秒]</param>
	/// <param name="hasClonePos">選んだ分身の位置が取れたか</param>
	/// <param name="clonePos">選んだ分身の位置</param>
	void BeginBossCounterAction(CounterDir dir, ArcanaEngine::Vector2 moveDelta, float cloneClipTime, bool hasClonePos, const ArcanaEngine::Vector3& clonePos);
	/// <summary>レール（STG）の派生を発動する（自機を分身の位置へ移し、該当アクションを発動）</summary>
	/// <param name="dir">確定した方向</param>
	/// <param name="moveDelta">移動入力（-1..1。追加回避の方向に使う）</param>
	/// <param name="cloneClipTime">アニメの開始時刻 [秒]</param>
	void BeginRailCounterAction(CounterDir dir, ArcanaEngine::Vector2 moveDelta, float cloneClipTime);
	/// <summary>レールの近接派生：詰め寄りの始点・終点・戻る位置をワールド座標で決める</summary>
	void SetupRailMeleeApproach();

	/// <summary>通常回避（ダッシュ＋無敵窓）の入力とタイマー（クールダウン・行動ロック・無敵）を進める</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="moveDelta">移動入力（-1..1。ダッシュの向き）</param>
	/// <param name="dt">経過時間 [秒]（実時間）</param>
	void UpdateDodge(ArcanaEngine::InputActionMap* actions, ArcanaEngine::Vector2 moveDelta, float dt);
	/// <summary>デフォルトの回復（大回復・STG/ボスごとの回数制）。ジャスト回避演出中は発動しない</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdateHeal(ArcanaEngine::InputActionMap* actions);
	/// <summary>ジャスト回避を成立させる（加点・攻撃元のハイライトとグレースケール・World のスロー・分身の表示）</summary>
	/// <param name="attacker">攻撃元</param>
	void TriggerJustDodge(ArcanaEngine::IImGuiEditable* attacker);
	/// <summary>道中の緊張度（33 番）へ、HP が尽きた敵（谷の障害物を除く）と自機からの距離を知らせる（SweepDeadEntities の前に呼ぶ）</summary>
	void NotifyPacingKills();
	/// <summary>道中の緊張度（33 番）の毎フレームの入力を集める（自機の HP・画面内の敵と敵弾の数）</summary>
	/// <returns>入力</returns>
	TensionFrameInput GatherPacingInput() const;
	/// <summary>道中の緊張度（33 番）を進める（レールの間で死亡演出中でない時だけ測り、それ以外は記録を区切る）</summary>
	void UpdatePacing();
	/// <summary>
	/// 回避・ジャスト回避のランタイム状態を即時クリア（Seek / LoadScene で呼ぶ）。
	/// スロー・グレースケールが残るのを防ぐため TimeScale と PostEffect も元に戻す。
	/// IRailStageHost::ResetDodgeState() の override（RailStagePart::Seek() から host_ 経由で呼ばれる）。
	/// </summary>
	void ResetDodgeState() override;

	/// <summary>ジャスト回避演出（グレースケールの強さ・受付期限・フェードアウト）を進め、終わったら時間とポストエフェクトを戻す</summary>
	/// <param name="dt">経過時間 [秒]（実時間）</param>
	void UpdateJustDodgeEffect(float dt);

public:
	/// <summary>
	/// ジャスト回避演出を発動する。プレイヤー + targetEnemy 以外のオブジェクトを
	/// duration 秒間グレースケール化する（最初/最後で短くフェード）。
	/// </summary>
	/// <param name="targetEnemy">色を残す敵（攻撃元）</param>
	/// <param name="duration">演出の長さ [秒]</param>
	void PlayJustDodgeEffect(ArcanaEngine::IImGuiEditable* targetEnemy, float duration = 1.5f);
private:

	Phase phase_ = Phase::kRail;
	Phase prevPhase_ = Phase::kRail; // フェーズ遷移エッジ検出用（Boss 突入で Enter、離脱で Reset）

	// ボス戦カメラ操作ボタン（L1/マウス中ボタン）の短押し/長押し判定用ホールドタイマー。
	float bossCamBtnHold_ = -1.0f;      // >=0 で押下中の経過秒（-1=非押下）
	bool  bossCamBtnLongFired_ = false; // このホールドで長押し（トグル）を発火済みか
	float bossCamLongPressSec_ = 0.5f;  // 長押し閾値（秒）

	// ----- Rail → Landing 自動遷移 -----
	float seekMaxSec_ = 180.0f; // Rail終了トリガー秒。JSON "phase.seekMaxSec" に保存（3分＝3セクション×1分）
	float benchHoldSec_ = -1.0f; // 起動引数 --bench-hold の秒（>=0 でレールをその秒で止める。計測用、JSON非保存）


	// ----- Landing フェーズ（滞在時間・自動進行）-----
	float landingDuration_ = 10.0f; // Landing 滞在秒（将来カメラ演出に置換予定）。JSON "phase.landingDurationSec"
	float landingTimer_    = 0.0f;  // ランタイムのみ、JSON非保存

	// ----- ボス戦プリロード（未実装。バックグラウンドロード完了フラグだけ先に持つ）-----
	// 将来: Landing フェーズ中に別スレッドで ModelManager::PreloadCPU 等（CPU/GPU分割ロード。
	// ModelManager::FlushGPUUpload と同じパターン、Scene::ProcessAsyncLoads で毎フレームGPU反映）を実行し、
	// 完了したらこれを true にする。今はロード対象コンテンツが無いため常に true
	// （Landing の滞在時間は landingDuration_ だけで決まる）。
	bool bossPreloadReady_ = true;

	/// <summary>StagePlay.json から調整値を読み、各パート（レール・環境・ボス戦・必殺技など）にも渡す</summary>
	void LoadTuningFromJson();
	/// <summary>今の調整値と各パートの調整値を StagePlay.json へ書き出す</summary>
	void SaveTuningToJson() const;

public:
	/// <summary>ImGuiManager の "StagePlay Tuning" タブから呼ばれる中身（ImGui::Begin/End なし。開いたら後回しの初期化を済ませる）</summary>
	void OnImGuiTuning();
	/// <summary>ImGuiManager の "Pacing" ウィンドウ（33 番）から呼ばれる中身（ImGui::Begin/End なし。Seek・スプライン無しの敵のテストをつなぐ）</summary>
	void OnImGuiPacing();
private:
	// OnImGuiTuning の中身（_DEBUG のみ定義）
	/// <summary>調整の画面：自機・自機のスラスター・近接</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningPlayerSections();
	/// <summary>調整の画面：段階・環境・レール・ボス戦まわり</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningStageSections();
	/// <summary>調整の画面：空・カメラの揺れ・射撃・精密射撃</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningSkyAndShootingSections();
	/// <summary>調整の画面：照準とロックオン</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningAimSection();
	/// <summary>調整の画面：必殺技（Shatterline）と回復</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningSpecialSection();
	/// <summary>調整の画面：ボスの HP バー・被弾と無敵</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningDamageSections();
	/// <summary>調整の画面：HP バー・拾った物・クリアの記録・スコアの UI</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningHudSections();
	/// <summary>調整の画面：演出・装備・敵の部品・ジャスト回避・自機のアニメなどの部品</summary>
	/// <returns>保存が要る値を変えたら true</returns>
	bool DrawTuningPresentationSections();

	// ----- ポーズメニュー -----
	// ポーズ中は Update を早期 return してゲーム全体（エフェクト含む）を凍結し、メニューだけ動かす
	// 確認の画面（ConfirmStageSelect / ConfirmTitle）は「いいえ / はい」
	enum class PauseView { kMain, kConfirmStageSelect, kConfirmTitle };
	bool paused_ = false;
	// トランジション中も最初の1回だけ Update を通したか（カメラ・空・物体の行列を一度書くため）
	bool firstUpdateDone_ = false;

	// ----- 初期化の後回し（16 番 F7 C'）-----
	// HUB の降下の続き（③IN）から始めるときは、降下に要らない物（ボス戦・大河・羽根・UI・配置・自機など）の初期化を
	// 降下中のフレームへ回す（差し替えのフレームで止まる時間を短くする）。それ以外の始まり方は Initialize の中で全部済ませる
	struct DeferredInitStep {
		const char* name;
		std::function<bool()> run;  // true＝この段は終わり。false なら次のフレームにもう一度呼ぶ（配置を数個ずつ作る段）
	};
	std::vector<DeferredInitStep> deferredInit_;
	size_t deferredInitNext_ = 0;
	bool   deferredInitActive_ = false;  // 降下中のフレームで進めている（ログを出す）
	int    deferredInitFrames_ = 0;
	double deferredInitWallMs_ = 0.0;
	/// <summary>後回しの初期化が残っているか</summary>
	/// <returns>残っていれば true</returns>
	bool HasDeferredInit() const { return deferredInitNext_ < deferredInit_.size(); }
	/// <summary>後回しの初期化を 1 フレームに budgetMs まで進める（最低 1 段）</summary>
	/// <param name="budgetMs">このフレームに使ってよい時間 [ms]</param>
	void UpdateDeferredInit(double budgetMs);
	/// <summary>後回しの初期化の残りを今すぐ全部済ませる（降下以外の段階へ進む・ポーズ・シーク・調整の画面の前に）</summary>
	void CompleteDeferredInit();
	/// <summary>後回しの初期化を 1 段進める（終わらない段は次にもう一度呼ぶ。読まれた物は先読みのマニフェストにも足す）</summary>
	void RunDeferredInitStep();
	// Initialize の中身（並びは Initialize の順。後の段は前の段の結果を使う）
	/// <summary>ポストエフェクトと、その回のスコア・アイテム・クリアの記録・演出の状態を戻す</summary>
	void ResetRunRecords();
	/// <summary>調整値を読む前に要る部品（レール・環境・スタート演出・自機や敵の部品・ストリーミング）を作る</summary>
	void CreateStageParts();
	/// <summary>カメラと空と道中の環境セクションを用意する（調整値を読んだ後）</summary>
	void InitializeCameraAndSky();
	/// <summary>レール・雲海のレイマーチ・スタート演出（コクピットの灯りは Hub.json）を初期化する</summary>
	void InitializeRailCloudsAndStart();
	/// <summary>降下に要らない部品（必殺技・ボス戦・水面・羽根・UI・レティクルなど）の初期化を後回しの段に積む</summary>
	void QueueDeferredPartSteps();
	/// <summary>配置（StagePlay.json）を読む・作る・自機と武器・レール・UI・Wave の敵の先読みを後回しの段に積む</summary>
	void QueueDeferredSceneSteps();
	/// <summary>スタート演出を始める（HUB から来たら③IN の降下から、それ以外は雲の上から。ボス戦からのリトライは無し）</summary>
	/// <param name="fromHub">HUB から来たか</param>
	/// <param name="handoff">HUB から渡された値</param>
	void BeginStageStartSequence(bool fromHub, const StageStartHandoff& handoff);
	bool deferredInitSkipFrame_ = false;  // 差し替えのフレーム（Initialize と同じフレーム）では段を進めない
	bool deferredSceneLoaded_ = false;    // 後回しの段で配置を読んだか（UI の建て直しの判定）
	// OnAfterSceneLoad の中身。後回しの段では別々のフレームで呼ぶ
	/// <summary>復元されたエンティティから player_ を貼り直す</summary>
	void RelinkPlayerAfterSceneLoad();
	/// <summary>作り直された動的スプラインから、レールカメラの走行スプラインを取り直す（解放済みを指したまま走らないように）</summary>
	void RebindRailAfterSceneLoad();
	/// <summary>シーンの動的スプライトが全削除されたので UI スプライト（HP バー・必殺ゲージ）を建て直す</summary>
	void RebuildUiAfterSceneLoad();
	PauseView pauseView_ = PauseView::kMain;
	VerticalMenu pauseMenu_;
	ControlGuide controlGuide_;   // ポーズの「操作ガイド」（開いている間はメニューの代わりに描く）
	std::unique_ptr<ArcanaEngine::SpriteInstance> pauseDimSprite_; // 背景を暗くする全画面スプライト（エディタ一覧に出さないため シーンの動的スプライトの外で所有）
	/// <summary>ポーズを開く（メイン画面から）</summary>
	void OpenPauseMenu();
	/// <summary>ポーズを閉じる</summary>
	void ClosePauseMenu();
	/// <summary>ポーズの画面（メイン・確認）を切り替え、項目を並べ直す（確認は「いいえ」を既定にする）</summary>
	/// <param name="view">次の画面</param>
	void SetPauseView(PauseView view);
	/// <summary>ポーズのメニューの入力（再開・操作ガイド・ステージセレクト・タイトル・確認）を読む</summary>
	/// <param name="actions">アクションの入力</param>
	void UpdatePauseMenu(ArcanaEngine::InputActionMap* actions);
	/// <summary>背景を暗くしてポーズのメニュー（か操作ガイド）を描く</summary>
	void DrawPauseMenu();

	// ----- デモモード（AttractMode）：始まって数秒でゲームオーバー / ポーズ →「ステージセレクトに戻る」→「はい」-----
	/// <summary>デモモードの自動進行（時間が来たら死ぬ、またはポーズを開いてメニューを自動で選ぶ）</summary>
	/// <returns>ポーズのメニューを自動で選んだら true（このフレームは人の入力を読まない）</returns>
	bool UpdateAttract();
	float attractTime_ = 0.0f;       // 始まってからの実時間（トランジション中は数えない）
	bool attractActed_ = false;      // このステージでのゲームオーバー / ポーズを済ませた
	bool attractPausing_ = false;    // デモモードが開いたポーズ（メニューを自動で選ぶ）
	AttractMenuTimer attractMenu_;

	// ----- ボス HP バー（ボス戦中のみ画面上部中央）-----
	// 下地 → 遅延ゲージ（減った分を遅れて追う白）→ 現在HP → 発狂ライン目盛り、の順に重ねる
	std::unique_ptr<ArcanaEngine::SpriteInstance> bossHpBarBack_;
	std::unique_ptr<ArcanaEngine::SpriteInstance> bossHpBarDelay_;
	std::unique_ptr<ArcanaEngine::SpriteInstance> bossHpBarFill_;
	std::unique_ptr<ArcanaEngine::SpriteInstance> bossHpBarRageMark_;
	bool  bossHpBarVisible_ = false;
	float bossHpRatio_ = 1.0f;
	float bossRageMarkRatio_ = 0.5f; // 発狂ライン（BossAttack.json の rageHpRatio。CreateBossHpBarUI で読む）
	float bossHpDelayRatio_ = 1.0f;
	float bossHpBarWidth_ = 800.0f;
	float bossHpBarHeight_ = 16.0f;
	float bossHpBarPosY_ = 58.0f;
	float bossHpDelaySpeed_ = 0.35f;   // 遅延ゲージが追う速さ（比率/秒）
	ArcanaEngine::Vector4 bossHpBackColor_{ 0.05f, 0.05f, 0.08f, 0.85f };   // 下地の色
	ArcanaEngine::Vector4 bossHpDelayColor_{ 1.0f, 0.95f, 0.85f, 1.0f };    // 遅れて減るゲージの色
	ArcanaEngine::Vector4 bossHpFillColor_{ 0.95f, 0.25f, 0.2f, 1.0f };     // ゲージの色（赤）
	ArcanaEngine::Vector4 bossHpRageFillColor_{ 0.9f, 0.1f, 0.6f, 1.0f };   // 発狂後のゲージの色（赤紫）
	ArcanaEngine::Vector4 bossHpRageMarkColor_{ 1.0f, 1.0f, 1.0f, 0.9f };   // 発狂の目印の色
	float bossHpRageMarkWidth_ = 2.0f;                         // 発狂の目印の幅 [px]
	/// <summary>ボスの HP バーの調整値のキーと変数の一覧（StagePlay.json の "bossHpBar" 欄。JsonTuning::Reader / Writer に通す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitBossHpBarTuning(Self& self, const Visitor& visitor);
	/// <summary>StagePlay.json のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く。部品の欄は部品の LoadTuning / SaveTuning へ渡す）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="visitor">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& visitor);
	/// <summary>ボス HP バーのスプライト（下地・遅延ゲージ・現在 HP・発狂ライン目盛り）を作る</summary>
	void CreateBossHpBarUI();
	/// <summary>ボスの HP の比率を読み、遅延ゲージを追わせてスプライトの大きさを更新する（ボス戦中だけ見せる）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateBossHpBarUI(float dt);
	/// <summary>ボス HP バーを描く（ラベルはスコア表示と同じ Flush でまとめて描く）</summary>
	void DrawBossHpBarUI();
	// ボス戦のロックオンの照準マーカー（ロックオン中だけボスに出る。フリーとの違いを見せる）
	std::unique_ptr<BossLockOnMarker> bossLockOnMarker_;
	/// <summary>ロックオンの照準マーカーへ、ロックオンの状態とボスの位置を渡す（ボス戦の外・撃破の段取り・死亡演出の間は消す）</summary>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateBossLockOnMarker(float dt);
	// ボスのスタンゲージのバー（HP バーの下）と、相殺のアシストの輪（30 番 §3.1.5・§3.1.6）
	std::unique_ptr<BossStunBar> bossStunBar_;
	std::unique_ptr<BossCounterRing> bossCounterRing_;
	/// <summary>スタンゲージのバーと相殺の輪へ、ボスの今の状態を渡す（カメラが決まった後に呼ぶ）</summary>
	/// <param name="dt">経過時間 [秒]（UI の時間）</param>
	void UpdateBossStunUI(float dt);

	// ----- プレイヤー被弾・無敵関連 -----
	float playerInvincibilityTimer_ = -2.0f;    // 被弾無敵残り時間（<=0 で通常）
	float playerInvincibilityDuration_ = 1.0f;  // 無敵継続秒数（ImGui調整可）
	int   defaultContactDamage_ = 10;           // ダメージの指定が無い（0 以下の）ときのダメージ
	float shootLockoutTimer_ = 0.0f;            // 射撃禁止タイマー
	float shootLockoutDuration_ = 0.5f;         // 被弾後の射撃禁止秒数（ImGui調整可）
	float damageBlinkFrequency_ = 12.0f;        // 点滅周波数 [Hz]
	float damageBlinkAlpha_ = 0.5f;             // 点滅時の半透明値
	// 点滅の色のコマに足す発光（色を掛けると青い新モデルでは色が出ないため。2026-10-19）
	ArcanaEngine::Vector3 damageBlinkEmissive_{ 0.9f, 0.08f, 0.05f };   // 被弾：赤
	ArcanaEngine::Vector3 dodgeBlinkEmissive_{ 0.15f, 0.55f, 0.9f };    // 回避無敵：水色
	ArcanaEngine::Vector3 playerBlinkGlow_{ 0.0f, 0.0f, 0.0f };          // 今の点滅の発光（ApplyPlayerLook が下地に足す。羽根にも渡す）
	// 自機の照らし方（root["player"]["look"]）。2026-10-19 ユーザー：空の IBL（水平線より下も濃い青）で体の金と羽根が青くつぶれる
	// → IBL を切り、平行光源（雲の上は白）で照らす。金属度 0.976 のままだと IBL なしでは拡散が無く黒くなるので下げ、
	// 影の側が真っ黒にならないよう弱い白の下地（発光で足す）を付ける
	// → 雲の上の IBL を下が雲の白の物（stage_cloudtop_ibl）にしたので、既定は IBL 1・モデルの元の質感・下地なしに戻した。
	//   上書き（overrideMaterial）と下地は調整用に残す
	// → 2026-10-19 ユーザー：体の IBL は 0.5 くらい
	struct PlayerLook {
		float environmentCoefficient = 0.5f;
		bool  overrideMaterial = false;   // true で metallic / roughness を全部の部位に上書き
		float metallic = 0.5f;
		float roughness = 0.4f;
		float baseGlow = 0.0f;
	} playerLook_;
	/// <summary>毎フレーム：自機の IBL・金属度・粗さ・発光（下地＋点滅＋死亡演出のエーテルの光）を書く</summary>
	void ApplyPlayerLook();
	float damageCameraShakeIntensity_ = 0.12f;  // 被弾シェイクの強度
	float damageCameraShakeDuration_ = 0.25f;   // 被弾シェイクの継続秒

	// ----- スコア UI -----
	// ラベル "SCORE" と 数値を独立に調整できる。位置は画面右端基準の (X, Y) オフセット。
	float   scoreLabelScale_    = 0.6f;
	float   scoreLabelOffsetX_  = 16.0f;
	float   scoreLabelOffsetY_  = 12.0f;
	ArcanaEngine::Vector4 scoreLabelColor_{ 1.0f, 1.0f, 1.0f, 1.0f };
	float   scoreLabelOutlineThickness_ = 0.0f;
	ArcanaEngine::Vector4 scoreLabelOutlineColor_{ 0.0f, 0.0f, 0.0f, 1.0f };

	float   scoreNumberScale_   = 1.5f;
	float   scoreNumberOffsetX_ = 16.0f;
	float   scoreNumberOffsetY_ = 40.0f;
	ArcanaEngine::Vector4 scoreNumberColor_{ 1.0f, 1.0f, 1.0f, 1.0f };
	float   scoreNumberOutlineThickness_ = 0.0f;
	ArcanaEngine::Vector4 scoreNumberOutlineColor_{ 0.0f, 0.0f, 0.0f, 1.0f };

	// ----- HP バーUI -----
	ArcanaEngine::SpriteInstance* hpBarBackground_ = nullptr; // 赤ゲージ背景（遅延追従）
	ArcanaEngine::SpriteInstance* hpBarForeground_ = nullptr; // 緑ゲージ前景（即時追従）
	float hpBarCurrentRatio_ = 1.0f;            // 緑ゲージの現在比率
	float hpBarTargetRatio_ = 1.0f;             // 赤ゲージの目標比率
	float hpBarLerpSpeed_ = 0.5f;               // 赤ゲージの線形追従速度（比率/秒）
	float hpBarMaxWidth_ = 300.0f;              // HP バー幅（pixel）
	float hpBarHeight_ = 20.0f;                 // HP バー高さ（pixel）
	float hpBarPosX_ = 60.0f;                   // HP バー左上 X（pixel、画面左上原点）
	float hpBarPosY_ = 30.0f;                   // HP バー左上 Y（pixel、画面左上原点）

	// ゲームオーバー状態
	bool gameOverTriggered_ = false;

	/// <summary>被弾の判定（ジャスト回避の成立・ノックバック）・無敵と点滅・射撃禁止・カメラの揺れ・HP 0 で死亡演出・HP バーを進める</summary>
	/// <param name="deltaTime">経過時間 [秒]</param>
	void UpdatePlayerDamageAndUI(float deltaTime);
	// UpdatePlayerDamageAndUI の中身
	// 今の無敵の種類（無敵の発生源で点滅色を出し分ける）
	struct PlayerInvincibility {
		bool just = false;     // ジャスト回避中：無敵・点滅なし
		bool dodge = false;    // 回避無敵：水色点滅
		bool damage = false;   // 被弾無敵：赤/白点滅
		bool special = false;  // 必殺技発動中（後隙除く）：完全無敵
	};
	// このフレームに自機へ当たった敵の攻撃（最初に見つかった 1 つ）
	struct IncomingHit {
		bool found = false;
		int damage = 0;
		ArcanaEngine::PrimitiveInstance* bullet = nullptr;   // 当たった敵弾
		ArcanaEngine::PrimitiveInstance* volume = nullptr;   // 当たった弾以外の判定ボリューム（BossMeleeHit 等）
		EnemyBeamPart::BeamId beam = EnemyBeamPart::kInvalidBeam;
		EnemyBallPart::BallId ball = EnemyBallPart::kInvalidBall;
		ArcanaEngine::IImGuiEditable* attacker = nullptr;    // ジャスト演出のハイライト対象
		bool heavy = false;                    // 近接系の判定ボリューム（ボス戦のノックバックを大きくする）
		ArcanaEngine::Vector3 sourcePos{};                   // ノックバックの押し出し元
		bool guardable = true;                 // 当たった攻撃の性質（DamageDealer）
		bool dodgeable = true;
		bool justDodgeable = true;
	};
	/// <summary>無敵の種類に合わせて自機を点滅させる（無敵が終わった直後に通常色へ戻す）</summary>
	/// <param name="inv">今の無敵の種類</param>
	void ApplyInvincibilityBlink(PlayerInvincibility inv);
	/// <summary>攻撃の性質（ガード可・回避可・ジャスト回避可）を写す</summary>
	/// <param name="hit">写す先</param>
	/// <param name="dd">攻撃の性質</param>
	static void TakeAttackProps(IncomingHit& hit, const DamageDealer& dd);
	/// <summary>敵弾・敵のビーム・球が自機のカプセルに当たったかを探す</summary>
	/// <param name="justInv">ジャスト回避中か（回避できる攻撃を見ない）</param>
	/// <param name="hit">見つけた攻撃を入れる先</param>
	void FindEnemyProjectileHit(bool justInv, IncomingHit& hit);
	/// <summary>突進など攻撃接触中の敵が自機に当たったかを形どおりに探す</summary>
	/// <param name="justInv">ジャスト回避中か（回避できる攻撃を見ない）</param>
	/// <param name="hit">見つけた攻撃を入れる先</param>
	void FindEnemyContactHit(bool justInv, IncomingHit& hit);
	/// <summary>弾以外の敵攻撃の判定ボリューム（ボスの近接など）が自機に当たったかを探す</summary>
	/// <param name="justInv">ジャスト回避中か（回避できる攻撃を見ない）</param>
	/// <param name="hit">見つけた攻撃を入れる先</param>
	void FindEnemyAttackVolumeHit(bool justInv, IncomingHit& hit);
	/// <summary>処理した攻撃を消す（敵弾・判定ボリューム・敵のビーム・球）</summary>
	/// <param name="hit">消す攻撃</param>
	void ConsumeIncomingHit(const IncomingHit& hit);
	/// <summary>近接の技の前方ガードか盾の構えで、正面から来た攻撃を受け止める</summary>
	/// <param name="hit">当たった攻撃</param>
	/// <returns>受け止めたら true（攻撃は消す）</returns>
	bool TryGuardIncomingHit(const IncomingHit& hit);
	/// <summary>当たった攻撃を、ジャスト回避・無敵で無効・通常被弾のどれかとして処理する</summary>
	/// <param name="hit">当たった攻撃</param>
	/// <param name="inv">今の無敵の種類</param>
	void ResolveIncomingHit(const IncomingHit& hit, PlayerInvincibility inv);
	/// <summary>被弾した時の処理（HP を減らし、被弾音・無敵・射撃禁止・カメラの揺れを始める）</summary>
	/// <param name="damageAmount">受けたダメージ</param>
	/// <param name="ignoreInvincibility">無敵の間でも HP を減らすか（回避できない攻撃＝ボスの必殺技）</param>
	void OnPlayerTakeDamage(int damageAmount, bool ignoreInvincibility = false);
	/// <summary>処理し終えた敵の攻撃を消す（弾は消し、判定ボリュームは判定を止める）。同じ攻撃が続けて当たらないようにする</summary>
	/// <param name="bullet">当たった敵弾（無ければ nullptr）</param>
	/// <param name="volume">当たった判定ボリューム（無ければ nullptr）</param>
	void ConsumeEnemyAttack(ArcanaEngine::PrimitiveInstance* bullet, ArcanaEngine::PrimitiveInstance* volume);
	/// <summary>HP バーのスプライト（赤の背景・緑の前景）を作る</summary>
	void InitializeHPBarUI();
	/// <summary>HP の比率で緑ゲージは即時、赤ゲージは遅れて追わせる</summary>
	void UpdateHPBarUI();

	/// <summary>
	/// 無敵状態（ジャスト回避 / 回避無敵 / 被弾無敵 / 必殺技）を集約し、
	/// HP.enabled を切り替えて CollisionManager の自動ダメージも止める。
	/// シーン Update の終盤で呼ぶことで CollisionManager::Update より前に反映される。
	/// </summary>
	void RefreshPlayerHpInvincibility();

	// ----- LightningRuntime 動作確認用テストパネル（Phase2B、必殺技実装後に削除予定）-----
	std::unique_ptr<ArcanaEngine::LightningRuntime> lightningTest_;

	// ----- ボス戦（未実装。Skybox演出などのトリガー用フラグだけ先に持つ）-----
	bool bossBattleActive_ = false;

	// ----- Skybox 演出トリガー用の前フレーム値（立ち上がり/立ち下がり検出）-----
	bool prevSpecialActive_    = false;
	bool prevBossBattleActive_ = false;

	// ----- Skybox 調整パラメータ（ImGui で編集／StagePlay.json に保存）-----
	std::string defaultSkyboxPath_ = "Resources/Cubemaps/rogland_clear_night_8k.dds"; // 平常時の空
	std::string bossSkyboxPath_    = "Resources/Cubemaps/passendorf_snow_8k.dds";      // ボス戦の空
	ArcanaEngine::Vector4 skyboxTint_{ 1.0f, 1.0f, 1.0f, 1.0f };               // 常時の着色（テクスチャに乗算）
	ArcanaEngine::Vector4 specialSkyboxDarkColor_{ 0.3f, 0.3f, 0.4f, 1.0f };   // 必殺技中の暗転色
	float   specialSkyboxFadeIn_     = 0.4f;                     // 暗転にかける秒
	float   specialSkyboxFadeOut_    = 0.6f;                     // 復帰にかける秒
	float   bossSkyboxBlendDuration_ = 2.0f;                     // ボス突入/離脱のクロスフェード秒

	// ----- 必殺技（両方に共通の状態。技ごとの段取り・演出・調整値は StormLockPart / ShatterlinePart）-----
	bool  specialActive_ = false;      // 発動中フラグ
	float specialTimer_  = 0.0f;       // 発動開始からの総経過秒（デバッグ表示用）
	// 発動中は自機を画面中央へ寄せる。終わったら戻す用に取っておく
	ArcanaEngine::Vector2 specialPlayerInputOffsetSaved_{ 0.0f, 0.0f };
	ArcanaEngine::Vector2 specialPlayerVelocitySaved_  { 0.0f, 0.0f };
	// 必殺技の演出中心：プレイヤー原点は足元なので、バリア球・電撃の中心を up 方向へ持ち上げて体の中心に合わせる。
	// 0 以下なら player の Collider.offset.y（プレハブの足元→カプセル中心）を自動採用。
	float specialPlayerCenterOffset_ = 0.0f;
	// ボス戦で必殺技を撃つ間は、地上からボスの体の高さまで浮く（ApplySpecialBossLift）
	float specialBossLiftHeight_   = 2.6f;  // 浮く高さ [m]（足元から。自機の体の中心がボスの体の中心 3.4m にそろう）
	float specialBossLiftRiseTime_ = 0.8f;  // 浮き切るまで [秒]
	float specialBossLiftFallTime_ = 0.6f;  // 終わってから床へ降りるまで [秒]
	float specialBossLiftT_        = 0.0f;  // 浮いた割合（0＝床・1＝浮き切った）
	float specialBossFacingStartYaw_ = 0.0f; // 必殺技を始めた時の自機の向き [rad]。浮く割合に合わせてカメラの向きへ回す
	// 自機の体を囲む楕円（画面に投影したカプセル）の半軸。雷・ビームの始点はこの表面から出す。
	// 0 以下なら player の Collider.capsuleRadius / capsuleHeight から自動算出
	float specialBodyEllipseH_ = 0.0f;   // 水平（=capsuleRadius 相当）
	float specialBodyEllipseV_ = 0.0f;   // 垂直（=capsuleHeight/2 + capsuleRadius 相当）

	// ----- 必殺技 Storm Lock（範囲・多段・殲滅型）。シーンは ISpecialMoveHost 経由でだけ触られる -----
	StormLockPart stormLock_;

	// ----- 必殺技 Shatterline（線・瞬間・最高単発火力型）-----
	// 段取り・演出・調整値はすべて ShatterlinePart。シーンは ISpecialMoveHost 経由でだけ触られる
	ShatterlinePart shatterline_;
	// ----- ISpecialMoveHost 実装（private override。StormLockPart / ShatterlinePart 経由のみ。
	//       GetPlayer / SetTimeScale / IsEnemyAlive / AbsorbEnemyBulletsInSphere は上の override で満たす）-----
	/// <summary>必殺技の無敵を切り替える（Shatterline の後隙だけ false にして被弾できるようにする）</summary>
	/// <param name="invincible">true で無敵</param>
	void SetSpecialInvincible(bool invincible) override { specialInvincible_ = invincible; }
	/// <summary>必殺技の無敵が有効かを返す</summary>
	/// <returns>無敵中なら true</returns>
	bool IsSpecialInvincible() const override { return specialInvincible_; }
	/// <summary>自機の体の中心を返す</summary>
	/// <returns>体の中心のワールド座標</returns>
	ArcanaEngine::Vector3 GetSpecialPlayerCenter() const override { return SpecialPlayerCenter(); }
	/// <summary>体の中心から dir へ撃つときの銃口（体を囲む楕円の表面）を返す</summary>
	/// <param name="playerCenter">自機の体の中心（ワールド）</param>
	/// <param name="dir">撃つ向き（ワールド）</param>
	/// <returns>銃口のワールド座標</returns>
	ArcanaEngine::Vector3 GetSpecialMuzzle(const ArcanaEngine::Vector3& playerCenter, const ArcanaEngine::Vector3& dir) const override { return SpecialBoltStart(playerCenter, dir); }
	/// <summary>自機の体を囲む楕円の半軸を返す（調整値が 0 以下なら自機のコライダーのカプセルから求める）</summary>
	/// <param name="horizontal">画面の横方向の半軸の受け取り先</param>
	/// <param name="vertical">画面の縦方向の半軸の受け取り先</param>
	void GetSpecialBodyEllipse(float& horizontal, float& vertical) const override;
	/// <summary>レティクルの画面上の位置を返す</summary>
	/// <returns>レティクルの位置（UI 座標）</returns>
	ArcanaEngine::Vector2 GetReticleScreenPos() const override;
	/// <summary>生きている敵弾の一覧を集める</summary>
	/// <param name="out">敵弾を追加する先</param>
	void CollectEnemyBullets(std::vector<ArcanaEngine::IImGuiEditable*>& out) override;
	/// <summary>生きている敵本体（Enemy・Boss）の一覧を集める</summary>
	/// <param name="out">敵本体を追加する先</param>
	void CollectEnemies(std::vector<ArcanaEngine::IImGuiEditable*>& out) override;
	/// <summary>敵弾を消す</summary>
	/// <param name="bullet">消す敵弾</param>
	void DestroyEnemyBullet(ArcanaEngine::IImGuiEditable* bullet) override;
	/// <summary>HP を持たない敵をスコア・撃破数付きで消す（HP を持つ敵は HP を 0 にすれば通常の撃破の流れに乗る）</summary>
	/// <param name="e">消す敵</param>
	void DestroyEnemyWithScore(ArcanaEngine::IImGuiEditable* e) override;
	/// <summary>Shatterline の一撃で、ボスのこの実体が死ぬ／壊れるかを予測する（ボス戦でなければ false）</summary>
	/// <param name="e">予測する実体</param>
	/// <param name="damage">線上の実体 1 つずつに入るダメージ</param>
	/// <param name="hits">線上の実体すべて</param>
	/// <returns>死ぬ・壊れるなら true</returns>
	bool PredictBossShatterlineBreak(ArcanaEngine::IImGuiEditable* e, int damage, const std::vector<ArcanaEngine::IImGuiEditable*>& hits) const override;

	/// <summary>必殺技ゲージのスプライト（暗い背景・現在値）を作る</summary>
	void InitializeSpecialGaugeUI();
	/// <summary>必殺技ゲージの位置・幅・色（MAX なら黄色）を毎フレーム反映する</summary>
	void UpdateSpecialGaugeUI();
	/// <summary>必殺技の発動入力と、発動中の段取り（終わったら EndSpecialMove でクールタイムへ）・クールタイムを進める</summary>
	/// <param name="actions">アクションの入力</param>
	/// <param name="dt">経過時間 [秒]</param>
	void UpdateSpecialMove(ArcanaEngine::InputActionMap* actions, float dt);
	/// <summary>種別ごとのゲージ上限を返す</summary>
	/// <param name="k">必殺技の種別</param>
	/// <returns>ゲージ上限</returns>
	float SpecialGaugeMaxFor(SpecialKind k) const {
		return (k == SpecialKind::kShatterline) ? specialGaugeMaxShatterline_ : specialGaugeMaxStormLock_;
	}
	/// <summary>装備切替＋specialGaugeMax_ ミラー更新＋ゲージクランプ</summary>
	/// <param name="k">装備する種別</param>
	void SetEquippedSpecial(SpecialKind k);
	/// <summary>クールタイム/ゲージ条件を満たせば発動する</summary>
	/// <param name="k">発動する種別</param>
	void TryTriggerSpecial(SpecialKind k);
	/// <summary>必殺技ゲージ・飛行ユニットの技を使い放題にするか（Debug は常に、それ以外は全能モードの時）</summary>
	/// <returns>使い放題なら true</returns>
	bool IsSpecialUnlimited() const;
	/// <summary>装備中種別を発動（無条件・ImGuiボタン/内部用）</summary>
	void TriggerSpecialMove();
	/// <summary>種別を指定して発動（種別で分岐。発動した種別を装備中に同期する）</summary>
	/// <param name="k">発動する種別</param>
	void TriggerSpecialMove(SpecialKind k);
	/// <summary>動的コンテナにポインタが生存しているか</summary>
	/// <param name="e">調べる実体</param>
	/// <returns>まだシーンにあれば true</returns>
	bool IsSpecialTargetAlive(ArcanaEngine::IImGuiEditable* e) const;
	/// <summary>画面内の敵/敵弾を列挙する（飛行ユニット用）</summary>
	/// <param name="out">(実体, 敵弾なら true) を追加する先</param>
	void CollectScreenTargets(std::vector<std::pair<ArcanaEngine::IImGuiEditable*, bool>>& out);
	/// <summary>自機の体を囲む楕円（画面に投影したカプセル）の表面の始点</summary>
	/// <param name="playerPos">自機の体の中心（ワールド）</param>
	/// <param name="dir">始点 → 対象の向き（正規化済み）</param>
	/// <returns>始点のワールド座標</returns>
	ArcanaEngine::Vector3 SpecialBoltStart(const ArcanaEngine::Vector3& playerPos, const ArcanaEngine::Vector3& dir) const;
	/// <summary>必殺技演出の中心（足元 + offset up = 体の中心。up はカメラの上）</summary>
	/// <returns>体の中心のワールド座標</returns>
	ArcanaEngine::Vector3 SpecialPlayerCenter() const;
	/// <summary>必殺技を終える（クールタイム開始・両方の技の段取りと演出を戻す・無敵フラグを既定へ・World の時間を戻す・自機を画面の中心へ戻す）</summary>
	void EndSpecialMove();
	/// <summary>必殺技中のカメラ（Shatterline は専用のシネマティック、Storm Lock は後ろ＋上へ引く）で上書きする</summary>
	/// <param name="playerWorldPos">自機のワールド位置</param>
	void ApplySpecialCamera(const ArcanaEngine::Vector3& playerWorldPos);

	// ゲージ UI（HP バーと同じスプライト2枚パターン）
	ArcanaEngine::SpriteInstance* gaugeBarBackground_ = nullptr; // 暗背景
	ArcanaEngine::SpriteInstance* gaugeBarForeground_ = nullptr; // 現在値
	float gaugeBarMaxWidth_ = 300.0f;
	float gaugeBarHeight_   = 12.0f;
	float gaugeBarPosX_     = 60.0f;
	float gaugeBarPosY_     = 60.0f; // HP バー下
	ArcanaEngine::Vector4 gaugeBarBgColor_   { 0.10f, 0.10f, 0.20f, 0.8f };
	ArcanaEngine::Vector4 gaugeBarFgColor_   { 0.55f, 0.75f, 1.00f, 1.0f };  // ノーマル時：水色
	ArcanaEngine::Vector4 gaugeBarFullColor_ { 1.00f, 0.85f, 0.30f, 1.0f };  // MAX時：黄色（発動可能サイン）
};
