#include "RailStagePart.h"
#include "Score/GameSession.h"
#include "ArcProfileMacros.h"

#include "Camera.h"
#include "Components/EntityTag.h"
#include "Components/Gameplay.h"
#include "Components/Prefab.h"
#include "Components/PrefabManager.h"
#include "Enemy/EnemyCommandFactory.h"
#include "Enemy/EnemyController.h"
#include "Enemy/Commands/OffscreenApproachCommand.h"
#include "Enemy/Commands/RetreatCommand.h"
#include "IImGuiEditable.h"
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include "EffectDef.h"
#include "LogBuffer.h"
#include "MathUtility.h"
#include "Score/DifficultyProfile.h"
#include "Score/ScoreManager.h"
#include "Spline/CameraRotKey.h"
#include "Spline/RailAimController.h"
#include "Spline/RailCameraController.h"
#include "Spline/SplineCurveActor.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

#ifdef _DEBUG
#include "ImGuiManager.h"
#include "ViewportWindow.h"
#include "imgui.h"
#include "ImGuiInputString.h"
#endif

using namespace ArcanaEngine;

namespace {
	// ImGui で名前を打つ欄の文字数の上限
	constexpr size_t kNameBufferSize = 128;
	// World のフレーム時間がこれ以下ならゲームが止まっているとみなす [秒]
	constexpr float kFrozenDeltaTime = 0.0001f;
	// レールの進む速さがこれ以下なら 0 とみなす（0 割りを避ける）
	constexpr float kRailSpeedEpsilon = 1e-8f;
	// 踏破秒がこれ以下なら 0 とみなす
	constexpr float kTinyEpsilon = 1e-4f;
	// 画面の点から伸ばすレイの長さがこれより短ければ失敗とみなす
	constexpr float kRayDirEpsilon = 1e-5f;
	// レールの速さが 0 のときに ImGui で使う全体の長さ [秒]
	constexpr float kFallbackRailTotalSec = 120.0f;
	// 「退避する」を ON にしたときの、出現から退避までの初めの秒数 [秒]
	constexpr float kDefaultRetreatDelaySec = 3.0f;
	// スプラインの踏破時間の下限 [秒]
	constexpr float kMinTraverseSec = 0.1f;
	// Wave に無い敵（スプライン無しで出した敵）のエントリ番号
	constexpr int kNoWaveEntry = -1;
	/// <summary>Wave のエントリから敵 1 体ぶんの EnemyController を作る（出現時と Seek で復元した時の両方で使う）</summary>
	/// <param name="spawned">出した敵</param>
	/// <param name="entryIndex">Wave のエントリ番号</param>
	/// <param name="we">Wave のエントリ</param>
	/// <param name="pdef">敵のプレハブ定義（nullptr 可）</param>
	/// <param name="shootIntervalScale">純度による射撃の間隔の倍率（DifficultyProfile）</param>
	/// <returns>作ったコントローラ</returns>
	std::unique_ptr<EnemyController> CreateWaveEnemyController(IImGuiEditable* spawned, int entryIndex,
		const WaveEntry& we, const PrefabDef* pdef, float shootIntervalScale) {
		EnemyWaveParams params;
		params.triggerSec       = we.triggerSec;
		// 純度の倍率（19 番 §5）。子の敵はこの値を受け継ぐので二重には掛からない
		params.shootIntervalSec = we.shootIntervalSec * shootIntervalScale;
		params.spawnIntervalSec = we.spawnIntervalSec;
		params.spawnLimit       = we.spawnLimit;
		// 子敵は明示指定があればそれを、なければ自身のプレハブ／スプラインにフォールバック
		params.childPrefab      = we.childPrefab.empty()   ? we.prefab   : we.childPrefab;
		params.childSplineId    = we.childSplineId.empty() ? we.splineId : we.childSplineId;
		// ScreenHover 用パラメータ（移動はプレハブ駆動）
		params.hoverOffset      = we.cameraOffset;
		if (pdef && pdef->hasMovement) {
			params.hoverApproachSpeed = pdef->hoverApproachSpeed;
			params.hoverHoldDuration  = pdef->hoverHoldDuration;
			params.hoverTeleport      = pdef->hoverTeleport;
		}
		// 運び屋・障害物は自機の方を向かない
		const bool billboard = (we.enemyType != "Carrier" && we.enemyType != "Obstacle");
		auto ctrl = std::make_unique<EnemyController>();
		ctrl->Init(spawned, entryIndex, billboard, params, EnemyCommandFactory::Create(we, pdef));
		return ctrl;
	}

	/// <summary>positions[] に置いた物へ Wave の rotate_deg（度）を反映する（谷の障害物の向き）</summary>
	/// <param name="entity">置いた物</param>
	/// <param name="we">Wave のエントリ（角度が全部 0 なら何もしない）</param>
	void ApplyWaveRotation(IImGuiEditable* entity, const WaveEntry& we) {
		const Vector3& d = we.rotateDeg;
		if (d.x == 0.0f && d.y == 0.0f && d.z == 0.0f) {
			return;
		}
		entity->SetRotate({ DegToRad(d.x), DegToRad(d.y), DegToRad(d.z) });
	}

	/// <summary>スプラインを使わずカメラ相対の位置に出すか（移動方法が ScreenHover/Static か、カメラオフセット指定あり）</summary>
	/// <param name="we">Wave のエントリ</param>
	/// <param name="pdef">敵のプレハブ（無ければ null）</param>
	/// <returns>カメラ相対なら true</returns>
	bool IsCameraRelativeWave(const WaveEntry& we, const PrefabDef* pdef) {
		return we.useCameraOffset ||
			(pdef && pdef->hasMovement &&
				(pdef->movementType == MovementType::kScreenHover ||
				 pdef->movementType == MovementType::kStatic));
	}
}

RailStagePart::RailStagePart() = default;
RailStagePart::~RailStagePart() = default;

void RailStagePart::Initialize(IRailStageHost* host, Camera* camera) {
	host_ = host;
	camera_ = camera;
	obstacleDebris_.Initialize(this);
	lootDrops_.Initialize(this);

	// レールカメラ用スプライン（位置）。
	// 実体はシーンの dynamicSplines_ 側に置く＝シーン JSON に載るので、
	// エンジン内エディタでも Blender でも編集できる（従来はここに直書きで、
	// カメラを動かすたびに C++ の編集とリビルドが必要だった）。
	// ここの値はシーンにまだ CameraPathSpline が無いときの種。
	defaultCameraPoints_ = {
		{   0.0f, 5.0f,   0.0f },
		{  10.0f, 5.0f,  20.0f },
		{  20.0f, 8.0f,  40.0f },
		{  30.0f, 5.0f,  60.0f },
		{  40.0f, 5.0f,  80.0f },
	};

	// レールカメラコントローラ（向きは回転キーフレーム列 cameraRotKeys_。初期は空）
	railCamera_ = std::make_unique<RailCameraController>();
	railCamera_->Initialize(camera_);
	RebindCameraPath();
	railCamera_->SetRotKeys(&cameraRotKeys_);
	railCamera_->SetSpeed(railCameraSpeed_);
	// ラップ/スナップバック防止：SeekMax 到達後の凍結を尊重するため loop しない
	// （主防御は UpdateCamera 内の SeekMax しきい値判定。これは副防御）。
	railCamera_->SetLoop(false);

	// 向きオーサリング用の見回しローテータ（入力配線・UI は Tuning 側で）
	railAim_ = std::make_unique<RailAimController>();


	// ウェーブ定義ロード（存在しなければ空のまま=何も湧かない）
	if (std::filesystem::exists(wavePath_)) {
		if (WaveDefIO::LoadFromFile(wavePath_, currentWave_)) {
			spawnFired_.assign(currentWave_.entries.size(), false);
			retreatFired_.assign(currentWave_.entries.size(), false);
			killAtT_.assign(currentWave_.entries.size(), -1.0f);
		}
	}
}

void RailStagePart::RebindCameraPath() {
	if (!host_) {
		return;
	}
	// シーンのロードで dynamicSplines_ は作り直されるため、以前のポインタは解放済み。
	// ここで取り直す（無ければ既定値を種にシーン側が作る）。
	cameraPath_ = host_->EnsureCameraPathSpline(defaultCameraPoints_);
	if (railCamera_) {
		railCamera_->SetCameraPath(cameraPath_);
	}
}

// Wave JSON の監視は Blender からの Export をその場で確認するための開発用機能。
// 監視用のメンバごと _DEBUG 限定なので、非 Debug では何もしない。
void RailStagePart::MarkWaveFileSynced() {
#ifdef _DEBUG
	std::error_code ec;
	auto t = std::filesystem::last_write_time(wavePath_, ec);
	if (ec) {
		return;
	}
	waveLastWriteTime_ = t;
	waveWatchInitialized_ = true;
#endif
}

void RailStagePart::RefreshWaveIfChanged() {
#ifdef _DEBUG
	if (!autoReloadWave_) {
		return;
	}

	std::error_code ec;
	auto t = std::filesystem::last_write_time(wavePath_, ec);
	if (ec) { // ファイルがまだ無い等
		return;
	}

	if (!waveWatchInitialized_) {
		waveLastWriteTime_ = t;
		waveWatchInitialized_ = true;
		return;
	}
	if (t == waveLastWriteTime_) {
		return;
	}

	// 読み込みの成否に関わらず記録を進める（失敗時に毎フレ再試行しない）。
	// 書き込み途中の JSON を掴んだ場合は false が返るだけで currentWave_ は壊れない。
	// 書き込み完了で時刻が再び動くので、次のフレームで拾い直せる。
	waveLastWriteTime_ = t;
	ReloadWaveNow();
#endif
}

void RailStagePart::ReloadWaveNow() {
	WaveDef loaded;
	if (!WaveDefIO::LoadFromFile(wavePath_, loaded)) {
		return;
	}
	currentWave_ = std::move(loaded);

	// 配置を確認したいので撃破済みの記録は捨てて全部出し直す。
	// （Seek が時刻からスポーン/退避フラグを再計算するので、ここでは初期化だけ）
	spawnFired_.assign(currentWave_.entries.size(), false);
	retreatFired_.assign(currentWave_.entries.size(), false);
	killAtT_.assign(currentWave_.entries.size(), -1.0f);

	// 現在時刻で組み直す（既存の敵を掃除し、今いるべき敵を新しい定義で復元）
	Seek(GetStageSeconds());
	MarkWaveFileSynced();  // 読み直した内容が最新＝直後に再検出しない
	LogBuffer::GetInstance()->Add("Wave reloaded: " + wavePath_, LogBuffer::Level::kInfo);
}

bool RailStagePart::UpdateCamera(InputActionMap* actions, float scaledDt, float seekMaxSec) {
	ARC_PROFILE_SCOPE("RailStagePart::UpdateCamera");
	(void)actions;
	if (!host_) {
		return false;
	}

	// レールカメラ向きキーは t 昇順を常に保つ（Inspector の t 編集もここで反映）
	if (cameraRotKeys_.size() > 1) {
		std::sort(cameraRotKeys_.begin(), cameraRotKeys_.end(),
			[](const std::unique_ptr<CameraRotKey>& a, const std::unique_ptr<CameraRotKey>& b) {
				return a->t_ < b->t_;
			});
	}

	// Aim オーサリング：ゲームを完全フリーズ（全 TimeGroup を 0）しつつ Update 自体は通常どおり回す。
	if (aimAuthoring_ && !prevAimAuthoring_) {
		// 立ち上がり：現在の TimeScale を退避し、見回し開始姿勢を現在のカメラから seed
		for (int i = 0; i < static_cast<int>(TimeGroup::kCount); ++i) {
			prevTimeScales_[i] = host_->GetTimeScale(static_cast<TimeGroup>(i));
		}
		if (railAim_ && camera_) {
			railAim_->SetEuler(camera_->GetRotate());
			camera_->StopShake();
		}
	} else if (!aimAuthoring_ && prevAimAuthoring_) {
		// 立ち下がり：退避した TimeScale を復元
		for (int i = 0; i < static_cast<int>(TimeGroup::kCount); ++i) {
			host_->SetTimeScale(static_cast<TimeGroup>(i), prevTimeScales_[i]);
		}
	}
	prevAimAuthoring_ = aimAuthoring_;

	if (aimAuthoring_) {
		// フリーズ維持（毎フレーム 0 を当てる）
		for (int i = 0; i < static_cast<int>(TimeGroup::kCount); ++i) {
			host_->SetTimeScale(static_cast<TimeGroup>(i), 0.0f);
		}
	}

	// スプライン可視化は不要（走行スプラインはシーンの dynamicSplines_ が持つので
	// GameScene::Draw 側が他のスプラインと同じように DrawDebug する）

	// レール走行（Aim オーサリング中はレール位置に固定し、見回し入力で向きを上書き）
	if (railCamera_) {
		// SeekMax 到達：このフレームは railCamera_->Update() を呼ばない＝直前ポーズで凍結
		if (seekMaxSec > 0.0f && GetStageSeconds() >= seekMaxSec) {
			return true;
		}

		if (aimAuthoring_ && cameraPath_ && railAim_ && camera_) {
			const Vector3 eye = cameraPath_->Sample(railCamera_->GetProgress());
#ifdef _DEBUG
			auto* vp = ImGuiManager::GetInstance()->GetViewportWindow();
			if (vp && vp->IsHovered()) {
				ImGuiIO& io = ImGui::GetIO();
				if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
					if (io.KeyAlt) {
						railAim_->AddRoll(io.MouseDelta.x);
					} else {
						railAim_->AddYawPitch(io.MouseDelta.x, io.MouseDelta.y);
					}
				}
			}
#endif
			railAim_->Apply(camera_, eye);
		} else {
			ApplyWaterClampToCamera();
			railCamera_->Update(scaledDt);
		}
	}

	return false;
}

void RailStagePart::UpdateWaveAndEnemies(float worldDt) {
	ARC_PROFILE_SCOPE("RailStagePart::UpdateWaveAndEnemies");
	if (!host_) {
		return;
	}

	// Blender から敵配置を Export したらその場で反映する（変化時だけ走るので軽い）
	RefreshWaveIfChanged();

	const bool gameFrozen = worldDt <= kFrozenDeltaTime;

	if (!gameFrozen) {
		// SweepDeadEntities の前に、HP がゼロになった敵のスポーンエントリに kill t を記録
		const float currentT = railCamera_ ? railCamera_->GetProgress() : 0.0f;
		host_->ForEachMovingEnemy([&](IImGuiEditable* entity, int waveEntryIndex) {
			if (waveEntryIndex < 0) {
				// Wave に無い敵（SpawnFreeEnemy で出した敵）は加点だけする（直後の Sweep で消えるので二重には数えない）
				if (Gameplay::Of(entity).GetHP().IsDead()) {
					host_->GetGameSession()->GetScoreManager()->AddScore(Gameplay::Of(entity).GetScoreValue());
					host_->GetGameSession()->GetScoreManager()->AddKill();
				}
				return;
			}
			if (static_cast<size_t>(waveEntryIndex) >= killAtT_.size()) {
				return;
			}
			if (killAtT_[waveEntryIndex] >= 0.0f) { // 既記録
				return;
			}
			if (Gameplay::Of(entity).GetHP().IsDead()) {
				killAtT_[waveEntryIndex] = currentT;
				// 撃破で加点（プレハブ側で設定された scoreValue を使う）
				host_->GetGameSession()->GetScoreManager()->AddScore(Gameplay::Of(entity).GetScoreValue());
				host_->GetGameSession()->GetScoreManager()->AddKill();
				// 谷の障害物は、同じ原点・向きで切り分けた部品に差し替えて崩す（本体は直後の Sweep で消える）
				const WaveEntry& we = currentWave_.entries[waveEntryIndex];
				// アイテムとエーテルを落とす（表に無い敵・障害物は落とさない）
				if (we.enemyType != "Obstacle") {
					if (const Vector3* pos = entity->GetEditableTranslate()) {
						lootDrops_.DropFrom(we.prefab, *pos);
					}
				}
				if (we.enemyType == "Obstacle") {
					const Vector3* pos = entity->GetEditableTranslate();
					const Vector3* rot = entity->GetEditableRotate();
					IImGuiEditable* player = host_->GetPlayer();
					const Vector3* playerPos = player ? player->GetEditableTranslate() : nullptr;
					if (pos) {
						obstacleDebris_.Break(we.prefab, *pos, rot ? *rot : Vector3{ 0.0f, 0.0f, 0.0f },
							playerPos ? *playerPos : *pos);
					}
				}
			}
		});

		// HP がゼロになった敵などを破棄キューへ
		host_->SweepDeadEntities();
		obstacleDebris_.Update(worldDt);
		lootDrops_.Update(worldDt);
	}

	// スポーン：カメラ進行度 t でエントリをトリガー
	if (!gameFrozen) {
		const float currentT = railCamera_ ? railCamera_->GetProgress() : 0.0f;
		// ステージ開始からの経過秒（進行度 t を全体尺で割る）。スポーン/退避判定の基準。
		const float nowSec = (railCameraSpeed_ > kRailSpeedEpsilon) ? currentT / railCameraSpeed_ : 0.0f;
		for (size_t i = 0; i < currentWave_.entries.size(); ++i) {
			const WaveEntry& we = currentWave_.entries[i];

			// スポーントリガー
			if (i < spawnFired_.size() && !spawnFired_[i] && nowSec >= we.triggerSec) {
				const PrefabDef* pdef = PrefabManager::GetInstance()->Find(we.prefab);
				// 移動方法がカメラ相対（ScreenHover/Static）か、エントリにカメラオフセット指定があれば
				// スプラインを使わずカメラ相対位置に出現させる。
				const bool cameraRelative = IsCameraRelativeWave(we, pdef);

				// このトリガーで湧いた敵を集める（positions[] 指定時は複数体になりうる）
				std::vector<IImGuiEditable*> spawnedList;

				if (!we.positions.empty() && !we.useCameraOffset) {
					// ワールド固定敵（Blender 配置の固定砲台・地上設置物・谷の障害物など）。Static でも座標を優先する。
					// 各座標に 1 体ずつ置き、位置はコントローラが固定する（spline=null/speed=0）。
					SpawnWaveAtPositions(we, static_cast<int>(i), spawnedList);
				} else if (cameraRelative) {
					const Vector3 wpos = CameraOffsetToWorld(we.cameraOffset);
					if (IImGuiEditable* s = host_->SpawnEnemyAt(we.prefab, wpos)) {
						// 撃破検知・コントローラ紐付け・Seek 掃除を共通化するため
						// movingEnemies_ にも登録（spline=null/speed=0 なので位置はコントローラが制御）。
						host_->RegisterStationaryMovingEnemy(s, static_cast<int>(i));
						spawnedList.push_back(s);
					}
				} else if (!we.splineId.empty()) {
					SplineCurveActor* sp = host_->FindDynamicSplineByName(we.splineId);
					if (sp) {
						// Rusher は終端で止まる（removeAtEnd=false）
						const bool removeAtEnd = (we.enemyType != "Rusher");
						// traverse_sec [秒] → スプライン速度 [spline_t/sec]。速度 = 1 / 踏破秒。
						const float enemySpeed = (we.traverseSec > kTinyEpsilon)
							? (1.0f / we.traverseSec) : 0.0f;
						if (IImGuiEditable* s = host_->SpawnEnemyOnSpline(we.prefab, sp, enemySpeed,
							removeAtEnd, 0.0f, static_cast<int>(i))) {
							spawnedList.push_back(s);
						}
					} else {
						LogBuffer::GetInstance()->Add(
							std::string("Wave: spline not found: ") + we.splineId,
							LogBuffer::Level::kWarning);
					}
				}

				// 湧いた敵ごとに EnemyController を生成してコマンドを設定
				AttachWaveControllers(spawnedList, static_cast<int>(i), we, pdef);
				spawnFired_[i] = true;
			}

			// 退避トリガー
			if (i < retreatFired_.size() && i < spawnFired_.size()
				&& spawnFired_[i] && !retreatFired_[i]
				&& we.retreatSec >= 0.0f && nowSec >= we.retreatSec) {
				const PrefabDef* rdef = PrefabManager::GetInstance()->Find(we.prefab);
				const bool placedStatic = !we.positions.empty() && !we.useCameraOffset &&
					rdef && rdef->hasMovement && rdef->movementType == MovementType::kStatic;
				if (we.enemyType == "Obstacle" || placedStatic) {
					// 谷の障害物・地形に置いた砲台は退場の動きを持たないので、カメラが通り過ぎた後（retreat_sec）にそのまま消す。
					// 後ろに残った物を描き続けないため（14 番 §4.6）。撃破ではないので崩さず・加点しない
					std::vector<IImGuiEditable*> passed;
					host_->ForEachMovingEnemy([&](IImGuiEditable* entity, int waveEntryIndex) {
						if (waveEntryIndex == static_cast<int>(i) && entity) {
							passed.push_back(entity);
						}
					});
					for (IImGuiEditable* e : passed) host_->DestroyEntity(e);
				} else {
					host_->TriggerRetreatForWaveEntry(static_cast<int>(i));
				}
				retreatFired_[i] = true;
			}
		}
	}

	// 敵コントローラ更新（自由移動・ビルボード・退避完了処理）
	if (!gameFrozen) {
		const float cameraT = railCamera_ ? railCamera_->GetProgress() : 0.0f;
		const float stageSec = (railCameraSpeed_ > kRailSpeedEpsilon) ? cameraT / railCameraSpeed_ : 0.0f;
		host_->UpdateEnemyControllers(worldDt, host_->GetPlayer(), stageSec);
	}

	// スプライン追従敵の進行
	if (!gameFrozen) {
		host_->UpdateMovingEnemies(worldDt);
	}
}

void RailStagePart::Seek(float seconds) {
	// RailCamera の進行度を経過秒から再構築する（speed を尊重。loop はしない＝クランプ）
	if (railCamera_) {
		float t = seconds * railCameraSpeed_;
		t = std::clamp(t, 0.0f, 1.0f);
		railCamera_->SetProgress(t);
		// Seek 結果を即カメラに反映（dt=0 で Update）
		ApplyWaterClampToCamera();
		railCamera_->Update(0.0f);
		if (camera_) {
			camera_->Update();
		}
	}

	if (!host_) {
		return;
	}

	// ----- ゲーム状態を Seek 先に合わせてリセット -----
	// 現在生きている敵・弾・スプライン追従敵・敵コントローラをすべて掃除
	host_->ClearWaveRuntimeState();
	host_->ResetDodgeState();
	// 崩れた岩の部品も片付ける（調整値はここで読み直す＝JSON を直してシークすれば試せる）
	obstacleDebris_.Clear();
	obstacleDebris_.LoadTuning();
	lootDrops_.Clear();

	// スポーン/退避フラグ / kill t を Seek 先に合わせて再構築
	const float seekT = railCamera_ ? railCamera_->GetProgress() : 0.0f;

	if (spawnFired_.size() != currentWave_.entries.size()) {
		spawnFired_.assign(currentWave_.entries.size(), false);
	}
	if (retreatFired_.size() != currentWave_.entries.size()) {
		retreatFired_.assign(currentWave_.entries.size(), false);
	}
	if (killAtT_.size() != currentWave_.entries.size()) {
		killAtT_.assign(currentWave_.entries.size(), -1.0f);
	}

	// seek 先より後の kill は未発生扱いに戻す
	for (size_t i = 0; i < killAtT_.size(); ++i) {
		if (killAtT_[i] > seekT) {
			killAtT_[i] = -1.0f;
		}
	}

	// スコアは Seek では再構築しない（開発時のみ Seek を使う想定。
	// 厳密にやるなら killAtT_ ごとに wave→prefab→scoreValue を引く必要があり実装コスト高）
	host_->GetGameSession()->GetScoreManager()->Reset();

	// seek 先の経過秒（進行度 t を全体尺で割る）
	const float seekSec = (railCameraSpeed_ > kRailSpeedEpsilon) ? seekT / railCameraSpeed_ : 0.0f;

	// フラグを seekSec から再構築
	for (size_t i = 0; i < currentWave_.entries.size(); ++i) {
		const WaveEntry& we = currentWave_.entries[i];
		spawnFired_[i]  = (seekSec >= we.triggerSec);
		retreatFired_[i] = (we.retreatSec >= 0.0f && seekSec >= we.retreatSec);
	}

	// 生存中の敵を正しい位置で復元（スプライン上 / カメラ相対）
	for (size_t i = 0; i < currentWave_.entries.size(); ++i) {
		const WaveEntry& we = currentWave_.entries[i];
		if (!spawnFired_[i]) {
			continue;
		}
		if (retreatFired_[i]) {
			continue;
		}
		if (killAtT_[i] >= 0.0f) {
			continue;
		}

		const PrefabDef* pdef = PrefabManager::GetInstance()->Find(we.prefab);
		const bool cameraRelative = IsCameraRelativeWave(we, pdef);

		std::vector<IImGuiEditable*> spawnedList;
		if (!we.positions.empty() && !we.useCameraOffset) {
			// ワールド固定敵は seek で動かないのでそのまま各座標へ復元
			SpawnWaveAtPositions(we, static_cast<int>(i), spawnedList);
		} else if (cameraRelative) {
			// カメラ相対敵は seek した瞬間のカメラ基準で再配置（停止状態から再開）。
			// Seek は開発ツールなので hover の経過時間までは厳密復元しない。
			if (IImGuiEditable* s = host_->SpawnEnemyAt(we.prefab, CameraOffsetToWorld(we.cameraOffset))) {
				host_->RegisterStationaryMovingEnemy(s, static_cast<int>(i));
				spawnedList.push_back(s);
			}
		} else {
			if (we.splineId.empty()) {
				continue;
			}
			// 経過秒 / 踏破秒 = スプライン上の進捗 t
			if (we.traverseSec < kTinyEpsilon) {
				continue;
			}
			const float tOnSpline = std::clamp((seekSec - we.triggerSec) / we.traverseSec, 0.0f, 1.0f);
			if (tOnSpline >= 1.0f) {
				continue;
			}

			SplineCurveActor* sp = host_->FindDynamicSplineByName(we.splineId);
			if (!sp) {
				continue;
			}
			const bool removeAtEnd = (we.enemyType != "Rusher");
			const float enemySpeed = 1.0f / we.traverseSec;
			if (IImGuiEditable* s = host_->SpawnEnemyOnSpline(
				we.prefab, sp, enemySpeed, removeAtEnd, tOnSpline, static_cast<int>(i))) {
				spawnedList.push_back(s);
			}
		}

		// Seek 復元された敵にも EnemyController を作って AI を再開させる
		AttachWaveControllers(spawnedList, static_cast<int>(i), we, pdef);
	}
}

void RailStagePart::SpawnWaveAtPositions(const WaveEntry& we, int entryIndex, std::vector<IImGuiEditable*>& out) {
	for (const auto& wp : we.positions) {
		if (IImGuiEditable* s = host_->SpawnEnemyAt(we.prefab, wp)) {
			ApplyWaveRotation(s, we);
			host_->RegisterStationaryMovingEnemy(s, entryIndex);
			out.push_back(s);
		}
	}
}

void RailStagePart::AttachWaveControllers(const std::vector<IImGuiEditable*>& spawnedList, int entryIndex, const WaveEntry& we,
	const PrefabDef* pdef) {
	// 湧かなかったときは難易度を引かない（元の動きのまま）
	if (spawnedList.empty()) {
		return;
	}
	const float shootIntervalScale = host_->GetGameSession()->GetDifficultyProfile()->GetShootIntervalScale();
	for (IImGuiEditable* spawned : spawnedList) {
		auto ctrl = CreateWaveEnemyController(spawned, entryIndex, we, pdef, shootIntervalScale);
		// movingEnemies_ にコントローラを紐付け
		host_->LinkEnemyController(spawned, ctrl.get());
		host_->RegisterEnemyController(std::move(ctrl));
	}
}

IImGuiEditable* RailStagePart::SpawnFreeEnemy(const std::string& prefab, const OffscreenApproachParams& params) {
	if (!host_) {
		return nullptr;
	}
	IImGuiEditable* spawned = host_->SpawnEnemyAt(prefab, CameraOffsetToWorld(params.startOffset));
	if (!spawned) {
		return nullptr;
	}
	// 撃破の加点・Seek の掃除を Wave の敵と同じにするため、移動する敵の表にも入れる（スプライン無し・速度 0。位置はコマンドが決める）
	host_->RegisterStationaryMovingEnemy(spawned, kNoWaveEntry);

	EnemyWaveParams waveParams;
	// 予兆と射撃の時刻は出した秒から数える。射撃の間隔には純度の倍率を掛ける（Wave の敵と同じ。19 番 §5）
	waveParams.triggerSec = GetStageSeconds();
	waveParams.shootIntervalSec = params.shootIntervalSec
		* host_->GetGameSession()->GetDifficultyProfile()->GetShootIntervalScale();
	std::vector<std::unique_ptr<IEnemyCommand>> commands;
	commands.push_back(std::make_unique<OffscreenApproachCommand>(params));
	commands.push_back(std::make_unique<RetreatCommand>());
	auto ctrl = std::make_unique<EnemyController>();
	ctrl->Init(spawned, kNoWaveEntry, true, waveParams, std::move(commands));
	host_->LinkEnemyController(spawned, ctrl.get());
	host_->RegisterEnemyController(std::move(ctrl));
	return spawned;
}

bool RailStagePart::IsObstacleWaveEntry(int waveEntryIndex) const {
	if (waveEntryIndex < 0 || static_cast<size_t>(waveEntryIndex) >= currentWave_.entries.size()) {
		return false;
	}
	return currentWave_.entries[static_cast<size_t>(waveEntryIndex)].enemyType == "Obstacle";
}

float RailStagePart::GetCameraProgressT() const {
	return railCamera_ ? railCamera_->GetProgress() : -1.0f;
}

std::vector<std::string> RailStagePart::CollectWavePrefabs() const {
	std::vector<std::string> out;
	auto add = [&out](const std::string& name) {
		if (!name.empty() && std::find(out.begin(), out.end(), name) == out.end()) {
			out.push_back(name);
		}
	};
	for (const WaveEntry& e : currentWave_.entries) {
		add(e.prefab);
		add(e.childPrefab);
	}
	return out;
}

Vector3 RailStagePart::SampleCameraPathAtSec(float sec) const {
	if (!cameraPath_) {
		return { 0.0f, 0.0f, 0.0f };
	}
	return cameraPath_->Sample(std::clamp(sec * railCameraSpeed_, 0.0f, 1.0f));
}

float RailStagePart::GetStageSeconds() const {
	const float t = GetCameraProgressT();
	if (t < 0.0f) {
		return 0.0f;
	}
	return (railCameraSpeed_ > kRailSpeedEpsilon) ? (t / railCameraSpeed_) : 0.0f;
}

void RailStagePart::ApplyWaterClampToCamera() {
	if (!railCamera_) {
		return;
	}
	const WaterClamp& w = waterClamp_;
	railCamera_->SetMinYWindow(w.enabled, w.cameraMinY,
		w.startSec * railCameraSpeed_, w.endSec * railCameraSpeed_, w.cameraSoftness);

	const LowPitch& lp = lowPitch_;
	railCamera_->SetPitchBiasWindow(lp.enabled ? DegToRad(lp.deg) : 0.0f,
		lp.startSec * railCameraSpeed_, lp.endSec * railCameraSpeed_, lp.fadeSec * railCameraSpeed_);
}

float RailStagePart::GetPlayerFloorY() const {
	const WaterClamp& w = waterClamp_;
	if (!w.enabled) {
		return -FLT_MAX;
	}
	const float sec = GetStageSeconds();
	if (sec < w.startSec || sec > w.endSec) {
		return -FLT_MAX;
	}
	return w.surfaceY + w.playerMargin;
}

template <class Self, class Visitor>
void RailStagePart::VisitCameraTuning(Self& self, const Visitor& v) {
	v.Section("camera", [&self](const auto& cam) {
		cam("speed", self.railCameraSpeed_);
		// レールカメラ向きキー（t / オイラー角 / 緩急カーブ）。読む時は配列の数だけ作り直す
		if constexpr (Visitor::kIsReader) {
			const JsonValue& keys = cam.Json()["rotKeys"];
			if (keys.IsArray()) {
				self.cameraRotKeys_.clear();
				for (size_t i = 0; i < keys.Size(); ++i) {
					self.cameraRotKeys_.push_back(std::make_unique<CameraRotKey>());
				}
			}
		}
		cam.Elements("rotKeys", self.cameraRotKeys_.size(), [&self](size_t i, const auto& key) {
			auto& rotKey = *self.cameraRotKeys_[i];
			key("t", rotKey.t_);
			key("rotate", rotKey.rotate_);
			if constexpr (Visitor::kIsReader) {
				rotKey.easeToNext_ = ReadEffectCurve(key.Json()["ease"], rotKey.easeToNext_);
			} else {
				key.Json()["ease"] = MakeEffectCurve(rotKey.easeToNext_);
			}
		});
		cam.Section("waterClamp", [&self](const auto& wc) {
			auto& w = self.waterClamp_;
			wc("enabled", w.enabled);
			wc("startSec", w.startSec);
			wc("endSec", w.endSec);
			wc("surfaceY", w.surfaceY);
			wc("cameraMinY", w.cameraMinY);
			wc("cameraSoftness", w.cameraSoftness);
			wc("playerMargin", w.playerMargin);
		});
		cam.Section("lowPitch", [&self](const auto& lpj) {
			auto& lp = self.lowPitch_;
			lpj("enabled", lp.enabled);
			lpj("deg", lp.deg);
			lpj("startSec", lp.startSec);
			lpj("endSec", lp.endSec);
			lpj("fadeSec", lp.fadeSec);
		});
	});
}

void RailStagePart::LoadFromJson(const JsonValue& root) {
	VisitCameraTuning(*this, JsonTuning::Reader(root));
}

void RailStagePart::SaveToJson(JsonValue& root) const {
	VisitCameraTuning(*this, JsonTuning::Writer(root));
}

bool RailStagePart::OnViewportPrefabDrop(const std::string& prefabName, float relX, float relY) {
#ifdef _DEBUG
	if (!waveEditMode_ || !camera_) {
		return false;
	}

	// 画面相対座標→カメラを通るレイを作り、カメラ前方 waveDropDepth_ の点を採用
	const float ndcX = relX * 2.0f - 1.0f;
	const float ndcY = 1.0f - relY * 2.0f;
	const Matrix4x4 invVP = Inverse(camera_->GetViewProjectionMatrix());
	const Vector3 nearP = TransformCoordinate({ ndcX, ndcY, 0.0f }, invVP);
	const Vector3 farP  = TransformCoordinate({ ndcX, ndcY, 1.0f }, invVP);
	Vector3 dir = Subtract(farP, nearP);
	const float len = Length(dir);
	if (len < kRayDirEpsilon) {
		return false;
	}
	dir = { dir.x / len, dir.y / len, dir.z / len };
	const Vector3 camPos = camera_->GetTranslate();
	const Vector3 worldPos{
		camPos.x + dir.x * waveDropDepth_,
		camPos.y + dir.y * waveDropDepth_,
		camPos.z + dir.z * waveDropDepth_,
	};

	// 新規ウェーブエントリを現在の経過秒で作成（カメラ相対配置）
	const float nowSec = (railCameraSpeed_ > kRailSpeedEpsilon && railCamera_)
		? railCamera_->GetProgress() / railCameraSpeed_ : 0.0f;
	WaveEntry e{};
	e.prefab          = prefabName;
	e.enemyType       = "Drone"; // 攻撃ロール既定（射撃）。一覧で変更可
	e.triggerSec      = nowSec;
	e.retreatSec      = -1.0f;
	e.useCameraOffset = true;
	e.cameraOffset    = WorldToCameraOffset(worldPos);
	currentWave_.entries.push_back(e);
	waveSelectedEntry_ = static_cast<int>(currentWave_.entries.size()) - 1;
	RebuildWaveRuntimeState();
	LogBuffer::GetInstance()->Add(
		"Wave: added entry '" + prefabName + "' at " + std::to_string(e.triggerSec) + "s",
		LogBuffer::Level::kInfo);
	return true;
#else
	(void)prefabName; (void)relX; (void)relY;
	return false;
#endif
}

Vector3 RailStagePart::CameraOffsetToWorld(const Vector3& off) const {
	if (!camera_) {
		return off;
	}
	const Matrix4x4& w = camera_->GetWorldMatrix();
	const Vector3 c = camera_->GetTranslate();
	return {
		c.x + w.m[0][0] * off.x + w.m[1][0] * off.y + w.m[2][0] * off.z,
		c.y + w.m[0][1] * off.x + w.m[1][1] * off.y + w.m[2][1] * off.z,
		c.z + w.m[0][2] * off.x + w.m[1][2] * off.y + w.m[2][2] * off.z,
	};
}

Vector3 RailStagePart::WorldToCameraOffset(const Vector3& world) const {
	if (!camera_) {
		return world;
	}
	const Matrix4x4& w = camera_->GetWorldMatrix();
	const Vector3 c = camera_->GetTranslate();
	const Vector3 d = Subtract(world, c);
	// カメラのワールド行列は正規直交（無スケール）→ 転置が逆回転。各基底との内積でローカル化。
	return {
		d.x * w.m[0][0] + d.y * w.m[0][1] + d.z * w.m[0][2],
		d.x * w.m[1][0] + d.y * w.m[1][1] + d.z * w.m[1][2],
		d.x * w.m[2][0] + d.y * w.m[2][1] + d.z * w.m[2][2],
	};
}

void RailStagePart::OnImGuiTuning(bool& changed) {
#ifdef _DEBUG
	if (ImGui::CollapsingHeader("Rail Camera")) {
		ImGui::DragFloat("Speed (t/sec)", &railCameraSpeed_, 0.005f, 0.0f, 5.0f, "%.3f");
		if (ImGui::IsItemDeactivatedAfterEdit()) {
			changed = true;
			if (railCamera_) {
				railCamera_->SetSpeed(railCameraSpeed_);
			}
		}

		ImGui::SeparatorText("Water Clamp（水面より下に入れない）");
		{
			WaterClamp& w = waterClamp_;
			ImGui::Checkbox("Enabled##wc", &w.enabled);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloatRange2("Window (s)##wc", &w.startSec, &w.endSec, 0.5f, 0.0f, 300.0f, "%.1f", "%.1f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Surface Y##wc", &w.surfaceY, 0.05f);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Camera Min Y##wc", &w.cameraMinY, 0.05f);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Camera Softness##wc", &w.cameraSoftness, 0.01f, 0.01f, 10.0f);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Player Margin##wc", &w.playerMargin, 0.01f, 0.0f, 10.0f);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			const float floorY = GetPlayerFloorY();
			if (floorY > -FLT_MAX) {
				ImGui::Text("Player floor Y: %.2f（窓の中）", floorY);
			} else {
				ImGui::TextDisabled("Player floor: なし（窓の外）");
			}
		}

		ImGui::SeparatorText("Low Pitch（低空で見下ろす。rotKeys が空の時だけ）");
		{
			LowPitch& lp = lowPitch_;
			ImGui::Checkbox("Enabled##lp", &lp.enabled);
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Pitch Down (deg)##lp", &lp.deg, 0.1f, -10.0f, 15.0f, "%.1f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloatRange2("Window (s)##lp", &lp.startSec, &lp.endSec, 0.5f, 0.0f, 300.0f, "%.1f", "%.1f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
			ImGui::DragFloat("Fade (s)##lp", &lp.fadeSec, 0.1f, 0.0f, 20.0f, "%.1f");
			if (ImGui::IsItemDeactivatedAfterEdit()) {
				changed = true;
			}
		}

		ImGui::SeparatorText("Authoring（向きキー作成）");
		ImGui::Checkbox("Aim from rail（編集モード）", &aimAuthoring_);
		ImGui::TextDisabled("ON中: ゲーム完全フリーズ。3Dビュー上で 左ドラッグ=見回し / Alt+左ドラッグ=roll");

		if (railCamera_) {
			float p = railCamera_->GetProgress();
			if (ImGui::SliderFloat("Progress", &p, 0.0f, 1.0f, "%.3f")) {
				railCamera_->SetProgress(p);
			}

			char recLabel[64];
			std::snprintf(recLabel, sizeof(recLabel), "現在のカメラ向きを記録 (t=%.2f)", p);
			if (ImGui::Button(recLabel) && camera_) {
				auto key = std::make_unique<CameraRotKey>();
				key->t_ = p;
				key->rotate_ = camera_->GetRotate();
				CameraRotKey* raw = key.get();
				cameraRotKeys_.push_back(std::move(key));
				std::sort(cameraRotKeys_.begin(), cameraRotKeys_.end(),
					[](const std::unique_ptr<CameraRotKey>& a, const std::unique_ptr<CameraRotKey>& b) { return a->t_ < b->t_; });
				ImGuiManager::GetInstance()->SetSelected(raw);
				changed = true;
			}

			ImGui::SeparatorText("Keyframes");
			int deleteIdx = -1;
			for (int i = 0; i < static_cast<int>(cameraRotKeys_.size()); ++i) {
				CameraRotKey* k = cameraRotKeys_[i].get();
				ImGui::PushID(i);
				Vector3 d = RadToDeg(k->rotate_);
				char label[96];
				std::snprintf(label, sizeof(label), "t=%.2f  (p%.0f y%.0f r%.0f)", k->t_, d.x, d.y, d.z);
				const bool isSel = (ImGuiManager::GetInstance()->GetSelected() == k);
				if (ImGui::Selectable(label, isSel)) {
					ImGuiManager::GetInstance()->SetSelected(k);
					railCamera_->SetProgress(k->t_);
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("x")) {
					deleteIdx = i;
				}
				ImGui::PopID();
			}
			if (deleteIdx >= 0) {
				CameraRotKey* del = cameraRotKeys_[deleteIdx].get();
				if (ImGuiManager::GetInstance()->GetSelected() == del) {
					ImGuiManager::GetInstance()->SetSelected(nullptr);
				}
				cameraRotKeys_.erase(cameraRotKeys_.begin() + deleteIdx);
				changed = true;
			}
		}
	}

	DrawWaveEditorUI(changed);
#else
	(void)changed;
#endif
}

#ifdef _DEBUG
void RailStagePart::SaveWaveToDisk() {
	if (WaveDefIO::SaveToFile(wavePath_, currentWave_)) {
		MarkWaveFileSynced();  // 自分の保存で再読込を誘発しない（反響防止）
		LogBuffer::GetInstance()->Add("Wave saved: " + wavePath_, LogBuffer::Level::kInfo);
	} else {
		LogBuffer::GetInstance()->Add("Wave save FAILED: " + wavePath_, LogBuffer::Level::kWarning);
	}
}

void RailStagePart::RebuildWaveRuntimeState() {
	// entries サイズに追従させ、現在の rail t でスポーン状態を作り直す。
	// Seek が敵/弾/コントローラを全クリアして seekT 基準で再構築してくれる。
	spawnFired_.assign(currentWave_.entries.size(), false);
	retreatFired_.assign(currentWave_.entries.size(), false);
	killAtT_.assign(currentWave_.entries.size(), -1.0f);
	const float seconds = (railCameraSpeed_ > kRailSpeedEpsilon && railCamera_)
		? railCamera_->GetProgress() / railCameraSpeed_ : 0.0f;
	Seek(seconds);
}

void RailStagePart::DrawWaveEditorUI(bool& changed) {
	if (!ImGui::CollapsingHeader("Wave Editor")) {
		return;
	}

	DrawWaveEditorSettings();

	// エントリの時間系は全て秒(s)。レールカメラは進行度 t なので、UI 上のレール時刻だけ
	// 進行度⇔秒を換算する（t = 秒 × railCameraSpeed_、全体尺 = 1/railCameraSpeed_ 秒）。
	const float tps = (railCameraSpeed_ > kRailSpeedEpsilon) ? railCameraSpeed_ : (1.0f / kFallbackRailTotalSec);
	const float totalSec = 1.0f / tps;
	const float nowSec = railCamera_ ? railCamera_->GetProgress() / tps : 0.0f;

	DrawWaveTimeScrub(nowSec, totalSec);

	ImGui::Separator();
	if (ImGui::Button("Save Wave")) { SaveWaveToDisk(); }
	ImGui::SameLine();
	ImGui::Text("(%s)", wavePath_.c_str());
	DrawWaveFileSelector();

	const WaveListOps ops = DrawWaveEntryList();

	DrawSelectedWaveEntry(nowSec, totalSec, changed);

	ApplyWaveListOps(ops, changed);
}

void RailStagePart::DrawWaveFileSelector() {
	// Wave の JSON を置くフォルダ
	constexpr const char* kWaveDirectory = "Resources/Json/Waves";
	const std::string currentName = std::filesystem::path(wavePath_).filename().string();
	if (!ImGui::BeginCombo("Wave File", currentName.c_str())) {
		return;
	}
	std::string picked;
	std::error_code ec;
	for (const auto& entry : std::filesystem::directory_iterator(kWaveDirectory, ec)) {
		if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") {
			continue;
		}
		const std::string name = entry.path().filename().string();
		if (ImGui::Selectable(name.c_str(), name == currentName)) {
			picked = std::string(kWaveDirectory) + "/" + name;
		}
	}
	ImGui::EndCombo();
	if (picked.empty() || picked == wavePath_) {
		return;
	}
	// 監視の記録は前のファイルの物なので捨てる（ReloadWaveNow が新しいファイルで記録し直す）
	wavePath_ = picked;
	waveWatchInitialized_ = false;
	ReloadWaveNow();
}

void RailStagePart::DrawWaveEditorSettings() {
	ImGui::Checkbox("Wave Edit Mode", &waveEditMode_);
	ImGui::TextDisabled("ON中: ビューポートへプレハブをドロップ＝現在tでエントリ追加");

	ImGui::Checkbox("Auto Reload Wave", &autoReloadWave_);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("Wave JSON が書き換わったら読み直して現在時刻で組み直す\n"
		                  "（Blender から敵配置を Export したら再起動なしで反映される）\n"
		                  "※読み直すと撃破済みの敵も出し直される");
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload Wave")) {
		ReloadWaveNow();  // 監視OFFでも手動で読み直せる
	}
	ImGui::DragFloat("Drop Depth (前方)", &waveDropDepth_, 0.5f, 1.0f, 300.0f, "%.1f");
}

void RailStagePart::DrawWaveTimeScrub(float nowSec, float totalSec) {
	// rail 時刻スクラブ（配置タイミング合わせ・秒指定）
	if (railCamera_) {
		float curSec = nowSec;
		if (ImGui::SliderFloat("Rail 時刻 (s)", &curSec, 0.0f, totalSec, "%.2f s")) {
			// Seek は秒引数。スクラブで敵配置も追従させる
			Seek(curSec);
		}
		ImGui::SameLine();
		ImGui::TextDisabled("/ %.1f s", totalSec);
		if (ImGui::Button("現在時刻で中央にエントリ追加")) {
			WaveEntry e{};
			e.prefab          = "dummy_enemy";
			e.enemyType       = "Drone";
			e.triggerSec      = nowSec;
			e.retreatSec      = -1.0f;
			e.useCameraOffset = true;
			e.cameraOffset    = { 0.0f, 0.0f, waveDropDepth_ }; // 正面 waveDropDepth_
			currentWave_.entries.push_back(e);
			waveSelectedEntry_ = static_cast<int>(currentWave_.entries.size()) - 1;
			RebuildWaveRuntimeState();
		}
	}
}

RailStagePart::WaveListOps RailStagePart::DrawWaveEntryList() {
	// ----- エントリ一覧 -----
	ImGui::SeparatorText("Entries");
	WaveListOps ops;
	for (int i = 0; i < static_cast<int>(currentWave_.entries.size()); ++i) {
		const WaveEntry& we = currentWave_.entries[i];
		ImGui::PushID(i);
		char label[160];
		std::snprintf(label, sizeof(label), "[%d] %s  %.2fs  %s",
			i, we.prefab.c_str(), we.triggerSec,
			we.useCameraOffset ? "camera" : (we.splineId.empty() ? "-" : we.splineId.c_str()));
		if (ImGui::Selectable(label, waveSelectedEntry_ == i)) {
			waveSelectedEntry_ = i;
			Seek(we.triggerSec); // Seek は秒引数
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("^")) {
			ops.moveUpIdx = i;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("v")) {
			ops.moveDownIdx = i;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("x")) {
			ops.deleteIdx = i;
		}
		ImGui::PopID();
	}
	return ops;
}

void RailStagePart::DrawSelectedWaveEntry(float nowSec, float totalSec, bool& changed) {
	// ----- 選択エントリの編集 -----
	if (waveSelectedEntry_ < 0 || waveSelectedEntry_ >= static_cast<int>(currentWave_.entries.size())) {
		return;
	}
	WaveEntry& we = currentWave_.entries[waveSelectedEntry_];
	ImGui::SeparatorText("Selected Entry");

	ImGuiInput::InputString<kNameBufferSize>("Prefab", we.prefab);

	const char* kEnemyTypes[] = { "Drone", "Carrier", "Rusher", "Turret", "CreateBall", "Barrier" };
	int etIdx = 0;
	for (int i = 0; i < IM_ARRAYSIZE(kEnemyTypes); ++i) {
		if (we.enemyType == kEnemyTypes[i]) {
			etIdx = i;
		}
	}
	if (ImGui::Combo("Enemy Type (攻撃ロール)", &etIdx, kEnemyTypes, IM_ARRAYSIZE(kEnemyTypes))) {
		we.enemyType = kEnemyTypes[etIdx];
	}

	// 出現タイミング（秒）
	if (ImGui::DragFloat("出現 (s)", &we.triggerSec, 0.05f, 0.0f, totalSec, "%.2f s")) {
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("now##trig")) {
		we.triggerSec = nowSec;
	}

	// 退避（秒）。チェックOFFで「退避なし」(-1)
	bool hasRetreat = (we.retreatSec >= 0.0f);
	if (ImGui::Checkbox("退避する", &hasRetreat)) {
		we.retreatSec = hasRetreat ? (we.triggerSec + kDefaultRetreatDelaySec) : -1.0f;
		changed = true;
	}
	if (hasRetreat) {
		if (ImGui::DragFloat("退避 (s)", &we.retreatSec, 0.05f, 0.0f, totalSec, "%.2f s")) {
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("now##ret")) {
			we.retreatSec = nowSec;
		}
	}

	ImGui::DragInt("count", &we.count, 0.1f, 1, 20);

	// 射撃間隔（秒）。0 で射撃なし
	ImGui::DragFloat("射撃間隔 (s)", &we.shootIntervalSec, 0.02f, 0.0f, 30.0f, "%.2f s");

	// 配置方式：カメラ相対 / スプライン
	ImGui::Checkbox("Use Camera Offset (画面相対停止)", &we.useCameraOffset);
	if (we.useCameraOffset) {
		ImGui::DragFloat3("camera_offset (右/上/前)", &we.cameraOffset.x, 0.25f, -500.0f, 500.0f, "%.2f");
	} else {
		// スプライン選択コンボ（EnemyPathSpline 等の動的スプライン名から）
		const char* curr = we.splineId.empty() ? "(none)" : we.splineId.c_str();
		if (ImGui::BeginCombo("spline_id", curr)) {
			for (const auto& sp : host_->GetDynamicSplines()) {
				if (!sp) {
					continue;
				}
				const std::string nm = sp->GetName();
				if (ImGui::Selectable(nm.c_str(), nm == we.splineId)) {
					we.splineId = nm;
				}
			}
			ImGui::EndCombo();
		}
		// スプライン踏破にかける時間（秒）
		if (ImGui::DragFloat("踏破時間 (s)", &we.traverseSec, 0.1f, 0.1f, totalSec, "%.2f s")) {
			if (we.traverseSec < kMinTraverseSec) {
				we.traverseSec = kMinTraverseSec;
			}
		}
	}
	// ワールド座標に置く物（谷の障害物など）の向き
	if (!we.positions.empty() && !we.useCameraOffset) {
		ImGui::DragFloat3("rotate_deg (X/Y/Z)", &we.rotateDeg.x, 0.5f, -360.0f, 360.0f, "%.1f");
	}

	if (ImGui::Button("この変更を反映 (再構築)")) {
		RebuildWaveRuntimeState();
		changed = true;
	}
}

void RailStagePart::ApplyWaveListOps(const WaveListOps& ops, bool& changed) {
	// 構造変更の後処理（リスト走査後にまとめて行う）
	bool structureChanged = false;
	if (ops.deleteIdx >= 0) {
		currentWave_.entries.erase(currentWave_.entries.begin() + ops.deleteIdx);
		if (waveSelectedEntry_ == ops.deleteIdx) {
			waveSelectedEntry_ = -1;
		} else if (waveSelectedEntry_ > ops.deleteIdx) {
			--waveSelectedEntry_;
		}
		structureChanged = true;
	}
	if (ops.moveUpIdx > 0) {
		std::swap(currentWave_.entries[ops.moveUpIdx], currentWave_.entries[ops.moveUpIdx - 1]);
		if (waveSelectedEntry_ == ops.moveUpIdx) {
			--waveSelectedEntry_;
		}
		structureChanged = true;
	}
	if (ops.moveDownIdx >= 0 && ops.moveDownIdx + 1 < static_cast<int>(currentWave_.entries.size())) {
		std::swap(currentWave_.entries[ops.moveDownIdx], currentWave_.entries[ops.moveDownIdx + 1]);
		if (waveSelectedEntry_ == ops.moveDownIdx) {
			++waveSelectedEntry_;
		}
		structureChanged = true;
	}
	if (structureChanged) {
		RebuildWaveRuntimeState();
		changed = true;
	}
}
#endif // _DEBUG

bool RailStagePart::IsObstacleDebris(const IImGuiEditable* entity) const {
	return obstacleDebris_.Owns(entity);
}

IImGuiEditable* RailStagePart::SpawnDebrisPiece(const std::string& prefab, const Vector3& pos) {
	return host_ ? host_->SpawnEnemyAt(prefab, pos) : nullptr;
}

void RailStagePart::DestroyDebrisPiece(IImGuiEditable* entity) {
	if (host_) {
		host_->DestroyEntity(entity);
	}
}

bool RailStagePart::IsLootDrop(const IImGuiEditable* entity) const {
	return lootDrops_.Owns(entity);
}

void RailStagePart::CollectAllLoot() {
	lootDrops_.CollectAll();
}

IImGuiEditable* RailStagePart::SpawnLootPiece(const std::string& prefab, const Vector3& pos) {
	return host_ ? host_->SpawnEnemyAt(prefab, pos) : nullptr;
}

void RailStagePart::DestroyLootPiece(IImGuiEditable* entity) {
	if (host_) {
		host_->DestroyEntity(entity);
	}
}

bool RailStagePart::GetLootCollectPoint(Vector3& out) const {
	IImGuiEditable* player = host_ ? host_->GetPlayer() : nullptr;
	const Vector3* t = player ? player->GetEditableTranslate() : nullptr;
	if (!t) {
		return false;
	}
	out = *t;
	return true;
}

GameSession* RailStagePart::GetGameSession() const {
	return host_->GetGameSession();
}
