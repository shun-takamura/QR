#pragma once

namespace ArcanaEngine {

/// <summary>
/// エンジンとゲームが共通で使う既定のテクスチャのパス。重い TextureManager.h を引かずに参照できるよう、定数だけをここに置く
/// </summary>
namespace DefaultTextures {
	// 白一色の 1x1（色は頂点・マテリアルの色だけで出す物、テクスチャ無しマテリアルの代わり）
	inline constexpr const char* kWhite = "Resources/Textures/white1x1.dds";
}

} // namespace ArcanaEngine
