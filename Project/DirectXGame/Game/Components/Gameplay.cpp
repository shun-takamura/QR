#include "Gameplay.h"
#include <unordered_map>

using namespace ArcanaEngine;

namespace {
	// エンティティポインタ → ゲームプレイコンポーネント。
	// 破棄時に Remove で除去するため dangling/ポインタ再利用のエイリアスは起きない。
	std::unordered_map<const IImGuiEditable*, GameplayComponents> gStore;
}

namespace Gameplay {

	GameplayComponents& Of(const IImGuiEditable* e) {
		return gStore[e];
	}

	void Remove(const IImGuiEditable* e) {
		gStore.erase(e);
	}

	void Clear() {
		gStore.clear();
	}

} // namespace Gameplay
