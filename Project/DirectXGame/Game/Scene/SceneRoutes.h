#pragma once
#include "BaseTransition.h"
#include <string_view>

/// <summary>
/// シーン遷移の組み合わせ表（どのシーンからどのシーンへ、どのトランジションで覆って開くか）。
/// ゲームの ChangeScene(行き先) とデバッグのシーン切り替え（TimeControler の Scene Switch）が
/// 同じ表を引くので、組み合わせを直すときはここだけ直せばよい。表に無い組み合わせは kDefault。
/// </summary>
namespace SceneRoutes {

	struct Transitions {
		TransitionType cover;   // 覆う側
		TransitionType reveal;  // 開く側（cover と同じなら同じトランジションが開く）
	};

	struct Route {
		std::string_view from;
		std::string_view to;
		Transitions transitions;
	};

	inline constexpr Transitions kDefault = { TransitionType::kStripe, TransitionType::kStripe };

	// ステージ選択（コクピット）の開く側。ステージ選択は HUB のシーンの中なので、別のシーンから来るのは
	// ポーズの「ステージセレクトに戻る」（⑩）と、ゲームオーバー・リザルトの「ステージ選択に戻る」。シーン名 STAGESELECT の HubScene がコクピットの起動を演じる
	// （18_HubTransitions.md ①「C で決まったこと」）。None ＝ TransitionManager::kRevealByScene
	inline constexpr TransitionType kStageSelectReveal = TransitionType::kNone;

	// HUB の開く側。別のシーンから HUB へ戻るときは「機体から降りる」で開く
	// （18_HubTransitions.md ②の IN、⑦）。None ＝ TransitionManager::kRevealByScene。
	// SceneFactory はこの表で「開く側がシーン」の道から来たら HubScene を真っ暗なコクピット（Entry::kDisembark）から始める
	inline constexpr TransitionType kHubReveal = TransitionType::kNone;

	// 組み合わせの正本は 18_HubTransitions.md §0（HUB まわり）と 15_SceneTransition.md（羽根・墨）
	inline constexpr Route kRoutes[] = {
		// ⑧ タイトル ↔ HUB：白フェード（色と長さは TitleScene / HubScene が直前に FadeTransition::SetNextFade で決める）
		{ "TITLE",       "HUB",         { TransitionType::kFade,   TransitionType::kFade   } },
		{ "HUB",         "TITLE",       { TransitionType::kFade,   TransitionType::kFade   } },
		// ①② HUB ↔ ステージ選択は同じ HubScene の中（シーンを切り替えない）。
		// シーン名 STAGESELECT で始まった HubScene（⑩）からタイトルへ戻るときも白フェード
		{ "STAGESELECT", "TITLE",       { TransitionType::kFade,   TransitionType::kFade   } },
		// ③ ステージ選択 → ステージ：リフトで縦穴を降り、暗転せず同じ縦穴の StagePlay に差し替える（16_StageStart.md F2・F3）。
		// 覆う・開くともシーン（None / None）なので SceneManager は ChangeSceneImmediate で差し替える。
		// HubScene のシーン名は入口で HUB / STAGESELECT のどちらか
		{ "HUB",         "STAGEPLAY",   { TransitionType::kNone,   TransitionType::kNone   } },
		{ "STAGESELECT", "STAGEPLAY",   { TransitionType::kNone,   TransitionType::kNone   } },
		// ⑨ ステージ → リザルト / ゲームオーバー（死亡は羽根の着水、15_SceneTransition.md T4）
		{ "STAGEPLAY",   "RESULT",      { TransitionType::kStripe, TransitionType::kStripe } },
		{ "STAGEPLAY",   "GAMEOVER",    { TransitionType::kFeatherLand, TransitionType::kFeatherLand } },
		// ⑤⑥ リトライ（ゲームオーバーから / ポーズから）：羽根の飛翔
		{ "GAMEOVER",    "STAGEPLAY",   { TransitionType::kFeatherRise, TransitionType::kFeatherRise } },
		{ "STAGEPLAY",   "STAGEPLAY",   { TransitionType::kFeatherRise, TransitionType::kFeatherRise } },
		// ポーズの「ステージセレクトに戻る」：墨で覆い（進行を捨てて戻る遷移。2026-10-14 ストライプから変更）、ステージ選択の IN で開く
		{ "STAGEPLAY",   "STAGESELECT", { TransitionType::kInk,    kStageSelectReveal } },
		{ "STAGEPLAY",   "TITLE",       { TransitionType::kStripe, TransitionType::kStripe } },
		// ゲームオーバー・リザルトからはステージ選択へ戻る（⑩と同じくコクピットの起動で開く）。
		// 進行を捨てる遷移は墨、リザルトからは黒フェード
		{ "GAMEOVER",    "STAGESELECT", { TransitionType::kInk,    kStageSelectReveal } },
		{ "RESULT",      "STAGESELECT", { TransitionType::kFade,   kStageSelectReveal } },
		// ⑦ HUB へ戻る（今はステージからデバッグの F3 だけ）：墨。開く側は「機体から降りる」
		{ "STAGEPLAY",   "HUB",         { TransitionType::kInk,    kHubReveal } },
	};

	/// <summary>from → to の組み合わせを表から引く</summary>
	/// <param name="from">遷移元のシーン名</param>
	/// <param name="to">遷移先のシーン名</param>
	/// <returns>覆う側・開く側のトランジション（表に無ければ kDefault）</returns>
	constexpr Transitions Find(std::string_view from, std::string_view to) {
		for (const Route& route : kRoutes) {
			if (route.from == from && route.to == to) {
				return route.transitions;
			}
		}
		return kDefault;
	}

} // namespace SceneRoutes
