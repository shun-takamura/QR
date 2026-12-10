#pragma once
#include <d3d12.h>

namespace ArcanaEngine {

/// <summary>
/// ブレンドモード別の D3D12_BLEND_DESC を作る。Object3D / Sprite / Particle / GPUParticle / Primitive で共通。
/// 各クラスの BlendMode はこの Mode と同じ並びにしてある（各 .cpp の static_assert で確かめる）
/// </summary>
namespace BlendModeDesc {

	/// <summary>ブレンドモード</summary>
	enum Mode {
		kNone,      // ブレンドしない
		kNormal,    // 通常のアルファブレンド
		kAdd,       // 加算
		kSubtract,  // 減算
		kMultiply,  // 乗算
		kScreen,    // スクリーン
		kCount,
	};

	/// <summary>ブレンドモードからブレンドの設定を作る（アルファは透過部分で下の destAlpha を保持する式）</summary>
	/// <param name="mode">ブレンドモード（Mode と同じ並びの各クラスの BlendMode も渡せる）</param>
	/// <returns>RenderTarget[0] を設定したブレンドの設定</returns>
	D3D12_BLEND_DESC Make(int mode);
}

} // namespace ArcanaEngine
