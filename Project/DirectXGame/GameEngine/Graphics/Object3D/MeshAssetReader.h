#pragma once
#include "Vector3.h"
#include <cstdint>
#include <string>
#include <vector>
#include <wrl/client.h>

struct ID3D12Resource;

namespace ArcanaEngine {

class AssetHandle;
class DirectXCore;
struct ModelData;
struct RenderSubmesh;

/// <summary>
/// Cooker（tools/Python/cook_assets.py）が書き出す .mesh / .mat の読み込みの共通部品。
/// 静的モデル（ModelInstance）とスキニングモデル（AnimatedMeshCache）で同じ形式を読むので、ここに一本化する
/// </summary>
namespace MeshAssetReader {

	// .mesh の v3（tangent 付き）と v4（ヘッダ末尾に包む球）
	inline constexpr uint32_t kMeshVersionTangent = 3;
	inline constexpr uint32_t kMeshVersionBounds = 4;
	// .mesh のフラグの「スキニングあり」
	inline constexpr uint32_t kMeshFlagHasSkinning = 0x1;

	/// <summary>.mesh のヘッダ（データの位置は各 offset で引く）</summary>
	struct MeshHeader {
		uint32_t version = 0;
		uint32_t flags = 0;
		uint32_t vertexCount = 0;
		uint32_t indexCount = 0;
		uint32_t submeshCount = 0;
		uint32_t vertexOffset = 0;
		uint32_t indexOffset = 0;
		uint32_t skinOffset = 0;
		uint32_t submeshOffset = 0;
		// スキニングモデルの .skel のパス（静的モデルは空）
		std::string skeletonPath;
		// v4 の包む球（バインドポーズ）。v3 は false
		bool hasBounds = false;
		Vector3 boundsCenter{};
		float boundsRadius = 0.0f;
	};

	/// <summary>.mesh のヘッダを読む（識別子・各値・skeleton_path・v4 の包む球）。バージョンは呼び出し側で調べる</summary>
	/// <param name="h">開いた .mesh（先頭から読む）</param>
	/// <param name="out">読んだヘッダ</param>
	/// <returns>識別子が "MESH" なら true</returns>
	bool ReadHeader(AssetHandle& h, MeshHeader& out);
	/// <summary>読めるバージョン（v3 / v4）か</summary>
	/// <param name="version">.mesh のバージョン</param>
	/// <returns>読めるなら true</returns>
	bool IsSupportedVersion(uint32_t version);
	/// <summary>pack モードで DirectStorage が使える（CPU を通さず VRAM へ直行する）か</summary>
	/// <returns>使えるなら true</returns>
	bool CanUseDirectStorage();
	/// <summary>頂点とインデックスを CPU へ読む（DirectStorage を使わない時）</summary>
	/// <param name="h">開いた .mesh</param>
	/// <param name="header">ヘッダ</param>
	/// <param name="out">頂点とインデックスを書く先</param>
	void ReadGeometry(AssetHandle& h, const MeshHeader& header, ModelData& out);
	/// <summary>全 submesh（インデックスの範囲と .mat）を読み、.mat からテクスチャのパスを引く</summary>
	/// <param name="h">開いた .mesh</param>
	/// <param name="header">ヘッダ</param>
	/// <param name="readHeightMap">ハイトマップのパスも引くか</param>
	/// <returns>部位ごとのマテリアル</returns>
	std::vector<RenderSubmesh> ReadSubmeshes(AssetHandle& h, const MeshHeader& header, bool readHeightMap);

	/// <summary>DirectStorage の書き込み先にする DEFAULT heap・COMMON のバッファを作る</summary>
	/// <param name="dxCore">デバイスの取得元</param>
	/// <param name="sizeInBytes">バイト数</param>
	/// <returns>作ったバッファ</returns>
	Microsoft::WRL::ComPtr<ID3D12Resource> CreateDirectStorageBuffer(DirectXCore* dxCore, size_t sizeInBytes);
	/// <summary>pack の中の .mesh の 1 区間（頂点・インデックス・スキン）を DirectStorage でバッファへ読む要求を積む（Submit はしない）</summary>
	/// <param name="meshPath">.mesh のパス</param>
	/// <param name="fileOffset">.mesh の中の区間の位置 [バイト]</param>
	/// <param name="sizeInBytes">区間のバイト数</param>
	/// <param name="dst">書き込み先のバッファ</param>
	void EnqueueMeshSection(const std::string& meshPath, uint64_t fileOffset, size_t sizeInBytes, ID3D12Resource* dst);

	/// <summary>.mat（v1〜v5）から base_color テクスチャのパスを取り出す（version 直後で全バージョン共通の位置）</summary>
	/// <param name="matPath">.mat のパス</param>
	/// <returns>テクスチャのパス。開けない・形式が違えば空文字</returns>
	std::string ReadMatBaseColorPath(const std::string& matPath);
	/// <summary>.mat v3 以降から normal_map_path を取り出す</summary>
	/// <param name="matPath">.mat のパス</param>
	/// <returns>法線マップのパス。開けない・v3 未満なら空文字</returns>
	std::string ReadMatNormalMapPath(const std::string& matPath);
	/// <summary>.mat v4 以降から height_map_path を取り出す（v3 の末尾）</summary>
	/// <param name="matPath">.mat のパス</param>
	/// <returns>ハイトマップのパス。開けない・v4 未満なら空文字</returns>
	std::string ReadMatHeightMapPath(const std::string& matPath);
}

} // namespace ArcanaEngine
