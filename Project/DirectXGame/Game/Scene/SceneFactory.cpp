#include "SceneFactory.h"
#include "TitleScene.h"
#include "HubScene.h"
#include "StagePlayScene.h"
#include "ResultScene.h"
#include "GameOverScene.h"
#include "DemoScene.h"
#include "SceneManager.h"
#include "SceneRoutes.h"
#include "TransitionManager.h"

#include <string_view>

using namespace ArcanaEngine;

namespace {
    // シーン名と作り方の組
    struct SceneEntry {
        std::string_view name;
        std::unique_ptr<Scene> (*create)();
    };

    /// <summary>HUB を作る。入口は来た道で決める（18_HubTransitions.md ⑦）</summary>
    /// <returns>作った HubScene</returns>
    std::unique_ptr<Scene> CreateHubScene() {
        // 開く側をシーンに任せる道（今はステージからデバッグの F3）なら真っ暗なコクピットから降りる。
        // タイトルから（白フェード）・デバッグの起動は神殿で待機から。
        // ここではまだ切り替える前なので、今のシーン名＝前のシーン
        const std::string& from = SceneManager::GetInstance()->GetCurrentSceneName();
        const bool revealByScene = SceneRoutes::Find(from, "HUB").reveal == TransitionManager::kRevealByScene;
        return std::make_unique<HubScene>(revealByScene ? HubScene::Entry::kDisembark : HubScene::Entry::kTemple);
    }

    // シーン名ごとの作り方。シーンを足す時はここへ 1 行足す
    const SceneEntry kSceneEntries[] = {
        { "TITLE", [] () -> std::unique_ptr<Scene> { return std::make_unique<TitleScene>(); } },
        { "HUB", &CreateHubScene },
        // ステージ選択は HUB のコクピットの中（18_HubTransitions.md ①「C で決まったこと」）。起動から始める
        { "STAGESELECT", [] () -> std::unique_ptr<Scene> { return std::make_unique<HubScene>(HubScene::Entry::kCockpit); } },
        { "STAGEPLAY", [] () -> std::unique_ptr<Scene> { return std::make_unique<StagePlayScene>(); } },
        { "RESULT", [] () -> std::unique_ptr<Scene> { return std::make_unique<ResultScene>(); } },
        { "GAMEOVER", [] () -> std::unique_ptr<Scene> { return std::make_unique<GameOverScene>(); } },
        // 技術開発用：絶対に削除しない
        { "DEMO", [] () -> std::unique_ptr<Scene> { return std::make_unique<DemoScene>(); } },
    };
}

std::unique_ptr<Scene> SceneFactory::CreateScene(const std::string& sceneName) {
    for (const SceneEntry& entry : kSceneEntries) {
        if (entry.name == sceneName) {
            return entry.create();
        }
    }
    return nullptr;
}
