#include "MeshAssetReader.h"
#include "ModelInstance.h"
#include "AssetLocator.h"
#include "DStorageManager.h"
#include "DirectXCore.h"
#include <cassert>
#include <cstring>

namespace ArcanaEngine {

namespace {
	// .mat / .mesh の先頭の識別子（"MATL" など）の長さ [バイト]
	constexpr size_t kMagicSize = 4;
	// ヘッダの uint32 / float 1 個の大きさ [バイト]
	constexpr size_t kFieldSize = 4;
	// ファイルに書かれたパスの固定長 [バイト]
	constexpr size_t kAssetPathLength = 256;
	// 包む球の値の数（中心 xyz ＋半径）
	constexpr size_t kBoundsFloatCount = 4;
	// .mat の base_color_path の入っている最小・最大のバージョンと、その位置 [バイト]（version の直後で全バージョン共通）
	constexpr uint32_t kMatMinVersion = 1;
	constexpr uint32_t kMatMaxVersion = 5;
	constexpr size_t kMatBaseColorPathOffset = kMagicSize + kFieldSize;
	// .mat に normal_map_path が入ったバージョンと、その位置 [バイト]
	// （magic+ver+base(256)+color(16)+enable+shininess+env+useenv+metallic+roughness+shading）
	constexpr uint32_t kMatNormalMapMinVersion = 3;
	constexpr size_t kMatNormalMapPathOffset = 308;
	// .mat に height_map_path が入ったバージョンと、その位置 [バイト]（v3 の末尾）
	constexpr uint32_t kMatHeightMapMinVersion = 4;
	constexpr size_t kMatHeightMapPathOffset = 564;

	/// <summary>.mat の固定長のパスを 1 つ読む</summary>
	/// <param name="matPath">.mat のパス</param>
	/// <param name="minVersion">このパスが入った最小のバージョン</param>
	/// <param name="maxVersion">読める最大のバージョン</param>
	/// <param name="offset">パスの位置 [バイト]</param>
	/// <returns>パス。開けない・形式やバージョンが合わなければ空文字</returns>
	std::string ReadMatPathField(const std::string& matPath, uint32_t minVersion, uint32_t maxVersion, size_t offset) {
		auto h = AssetLocator::GetInstance()->Open(matPath);
		if (!h.IsValid()) {
			return {};
		}
		char magic[kMagicSize]{};
		h.Read(magic, kMagicSize);
		if (std::memcmp(magic, "MATL", kMagicSize) != 0) {
			return {};
		}
		uint32_t version = 0;
		h.Read(&version, kFieldSize);
		if (version < minVersion || version > maxVersion) {
			return {};
		}
		h.Seek(offset);
		char path[kAssetPathLength]{};
		h.Read(path, kAssetPathLength);
		return std::string(path);
	}
}

namespace MeshAssetReader {

	bool ReadHeader(AssetHandle& h, MeshHeader& out) {
		char magic[kMagicSize]{};
		h.Read(magic, kMagicSize);
		if (std::memcmp(magic, "MESH", kMagicSize) != 0) {
			return false;
		}
		h.Read(&out.version, kFieldSize);
		h.Read(&out.flags, kFieldSize);
		h.Read(&out.vertexCount, kFieldSize);
		h.Read(&out.indexCount, kFieldSize);
		h.Read(&out.submeshCount, kFieldSize);
		h.Read(&out.vertexOffset, kFieldSize);
		h.Read(&out.indexOffset, kFieldSize);
		h.Read(&out.skinOffset, kFieldSize);
		h.Read(&out.submeshOffset, kFieldSize);

		char skeletonPath[kAssetPathLength]{};
		h.Read(skeletonPath, kAssetPathLength);
		out.skeletonPath = skeletonPath;

		// v4 はヘッダ末尾に包む球。データの位置は各 offset で引くので v3 と同じ読み方で済む
		out.hasBounds = out.version >= kMeshVersionBounds;
		if (out.hasBounds) {
			float sphere[kBoundsFloatCount]{};
			h.Read(sphere, sizeof(sphere));
			out.boundsCenter = { sphere[0], sphere[1], sphere[2] };
			out.boundsRadius = sphere[3];
		}
		return true;
	}

	bool IsSupportedVersion(uint32_t version) {
		return version == kMeshVersionTangent || version == kMeshVersionBounds;
	}

	bool CanUseDirectStorage() {
		auto* ds = DStorageManager::GetInstance();
		return AssetLocator::GetInstance()->IsPackMode() && ds->IsInitialized() && ds->GetPackFile();
	}

	void ReadGeometry(AssetHandle& h, const MeshHeader& header, ModelData& out) {
		out.vertices.resize(header.vertexCount);
		h.ReadAt(header.vertexOffset, out.vertices.data(), static_cast<size_t>(header.vertexCount) * sizeof(VertexData));
		out.indices.resize(header.indexCount);
		h.ReadAt(header.indexOffset, out.indices.data(), static_cast<size_t>(header.indexCount) * sizeof(uint32_t));
	}

	std::vector<RenderSubmesh> ReadSubmeshes(AssetHandle& h, const MeshHeader& header, bool readHeightMap) {
		std::vector<RenderSubmesh> submeshes;
		h.Seek(header.submeshOffset);
		submeshes.reserve(header.submeshCount);
		for (uint32_t i = 0; i < header.submeshCount; ++i) {
			uint32_t idxStart = 0, idxCount = 0;
			h.Read(&idxStart, kFieldSize);
			h.Read(&idxCount, kFieldSize);
			char matPath[kAssetPathLength]{};
			h.Read(matPath, kAssetPathLength);

			RenderSubmesh sm;
			sm.indexStart = idxStart;
			sm.indexCount = idxCount;
			sm.matFilePath = std::string(matPath);
			// .mat を開いてテクスチャのパスを取得（GPU 前でも AssetLocator で読める）
			sm.textureFilePath = ReadMatBaseColorPath(sm.matFilePath);
			sm.normalMapFilePath = ReadMatNormalMapPath(sm.matFilePath);
			if (readHeightMap) {
				sm.heightMapFilePath = ReadMatHeightMapPath(sm.matFilePath);
			}
			submeshes.push_back(std::move(sm));
		}
		return submeshes;
	}

	Microsoft::WRL::ComPtr<ID3D12Resource> CreateDirectStorageBuffer(DirectXCore* dxCore, size_t sizeInBytes) {
		D3D12_HEAP_PROPERTIES heap{};
		heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		D3D12_RESOURCE_DESC desc{};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Width = sizeInBytes;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.SampleDesc.Count = 1;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		[[maybe_unused]] HRESULT hr = dxCore->GetDevice()->CreateCommittedResource(
			&heap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_COMMON, nullptr,
			IID_PPV_ARGS(&resource));
		assert(SUCCEEDED(hr));
		return resource;
	}

	void EnqueueMeshSection(const std::string& meshPath, uint64_t fileOffset, size_t sizeInBytes, ID3D12Resource* dst) {
		uint64_t packOffset = 0, packSize = 0;
		AssetLocator::GetInstance()->GetPackEntryInfo(meshPath, packOffset, packSize);
		auto* ds = DStorageManager::GetInstance();
		ds->EnqueueBufferRead(ds->GetPackFile(), packOffset + fileOffset, static_cast<uint32_t>(sizeInBytes), dst, 0);
	}

	std::string ReadMatBaseColorPath(const std::string& matPath) {
		return ReadMatPathField(matPath, kMatMinVersion, kMatMaxVersion, kMatBaseColorPathOffset);
	}

	std::string ReadMatNormalMapPath(const std::string& matPath) {
		return ReadMatPathField(matPath, kMatNormalMapMinVersion, UINT32_MAX, kMatNormalMapPathOffset);
	}

	std::string ReadMatHeightMapPath(const std::string& matPath) {
		return ReadMatPathField(matPath, kMatHeightMapMinVersion, UINT32_MAX, kMatHeightMapPathOffset);
	}
}

} // namespace ArcanaEngine
