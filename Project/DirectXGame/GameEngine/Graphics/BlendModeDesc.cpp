#include "BlendModeDesc.h"

namespace ArcanaEngine {

namespace BlendModeDesc {

	D3D12_BLEND_DESC Make(int mode) {
		D3D12_BLEND_DESC blend{};
		D3D12_RENDER_TARGET_BLEND_DESC& rt = blend.RenderTarget[0];
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		rt.BlendEnable = TRUE;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		// 透過部分(src.a=0)で destAlpha を保持し、ImGui Viewport 表示時に下のImGui背景が透けないようにする
		rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;

		switch (mode) {
		case kNone:
			rt.BlendEnable = FALSE;
			break;
		case kNormal:
			rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			rt.BlendOp = D3D12_BLEND_OP_ADD;
			rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
			break;
		case kAdd:
			rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			rt.BlendOp = D3D12_BLEND_OP_ADD;
			rt.DestBlend = D3D12_BLEND_ONE;
			break;
		case kSubtract:
			rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
			rt.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
			rt.DestBlend = D3D12_BLEND_ONE;
			break;
		case kMultiply:
			rt.SrcBlend = D3D12_BLEND_ZERO;
			rt.BlendOp = D3D12_BLEND_OP_ADD;
			rt.DestBlend = D3D12_BLEND_SRC_COLOR;
			break;
		case kScreen:
			rt.SrcBlend = D3D12_BLEND_INV_DEST_COLOR;
			rt.BlendOp = D3D12_BLEND_OP_ADD;
			rt.DestBlend = D3D12_BLEND_ONE;
			break;
		default:
			break;
		}
		return blend;
	}
}

} // namespace ArcanaEngine
