#include "IImGuiEditable.h"

namespace ArcanaEngine {

namespace {
    /// <summary>次の ObjectID を配る（0 を予約とし、1..255 を循環で配る）</summary>
    /// <returns>ID（1..255）</returns>
    uint8_t NextObjectId() {
        static uint8_t sCounter = 0; // 1 から始めるため pre-increment
        ++sCounter;
        if (sCounter == 0) { // 0 はスキップ
            sCounter = 1;
        }
        return sCounter;
    }
}

IImGuiEditable::LifecycleHook IImGuiEditable::sOnConstructed;
IImGuiEditable::LifecycleHook IImGuiEditable::sOnDestroyed;

void IImGuiEditable::SetHooks(LifecycleHook onConstructed, LifecycleHook onDestroyed) {
    sOnConstructed = std::move(onConstructed);
    sOnDestroyed   = std::move(onDestroyed);
}

IImGuiEditable::IImGuiEditable() {
    objectId_ = NextObjectId();
    // 生成フック（ゲーム側で CollisionManager 登録・GameplayComponents 確保・ImGuiManager 登録など）
    if (sOnConstructed) {
        sOnConstructed(this);
    }
}

IImGuiEditable::IImGuiEditable(NoAutoRegister) {
    objectId_ = NextObjectId();
    // 何もしない（Hierarchy/Collision どちらにも登録しない）
    // EffectEditor 等、独立した Hierarchy 配下で管理する派生用
}

IImGuiEditable::~IImGuiEditable() {
    // 破棄フック（ゲーム側で登録解除・GameplayComponents 破棄など）
    if (sOnDestroyed) {
        sOnDestroyed(this);
    }
}

} // namespace ArcanaEngine
