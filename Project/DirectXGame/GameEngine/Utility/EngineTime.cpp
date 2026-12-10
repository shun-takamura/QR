#include "EngineTime.h"
#include "ITimeScaleProvider.h"

namespace ArcanaEngine {

namespace {
    // 現在の供給元（所有はしない。寿命はゲーム側が管理）
    ITimeScaleProvider* gProvider = nullptr;
}

namespace EngineTime {

    void SetProvider(ITimeScaleProvider* provider) {
        gProvider = provider;
    }

    float ScaledDeltaTime(TimeGroup g, float fallback) {
        return gProvider ? gProvider->GetScaledDeltaTime(g) : fallback;
    }

} // namespace EngineTime

} // namespace ArcanaEngine
