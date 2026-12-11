#include "TextureManager.h"
#include "DefaultTextures.h"
#include "DDSHeader.h"
#include "AssetLocator.h"
#include "DStorageManager.h"
#include <algorithm>

namespace ArcanaEngine {

namespace {
    // RGBA8 の 1 ピクセルのバイト数（= チャンネル数）
    constexpr int kRGBA8BytesPerPixel = 4;
    // ログ 1 行を組み立てる文字バッファの大きさ [byte]
    constexpr int kLogBufferSize = 256;
    // DirectStorage の読み込み結果のログ 1 行の文字バッファの大きさ [byte]
    constexpr int kDStorageLogBufferSize = 512;
    // HRESULT を 16 進で書く文字バッファの大きさ [byte]
    constexpr int kHResultLogBufferSize = 64;
    // 拡張子 ".dds" の文字数
    constexpr int kDDSExtensionLength = 4;
    // DDS のヘッダー（マジック 4 + 124 + DXT10 拡張 20 = 148B）を読む一時バッファの大きさ [byte]
    constexpr int kDDSHeaderReadBufferSize = 200;
    // 白のフォールバックテクスチャの各チャンネルの値（0〜255）
    constexpr uint8_t kWhiteChannel = 255;
}

uint32_t TextureManager::sSRVIndexTop = 1;

void TextureManager::Initialize(SpriteManager* spriteManager, DirectXCore* dxCore, SRVManager* srvManager)
{
    spriteManager_ = spriteManager;
    dxCore_ = dxCore;
    srvManager_ = srvManager;
}

bool TextureManager::HasTexture(const std::string& filePath) const
{
    return textureDatas.contains(filePath);
}

void TextureManager::RegisterExternalTexture(const std::string& name, ID3D12Resource* resource, uint32_t srvIndex)
{
    TextureData& data = textureDatas[name];
    data.resource = resource;
    data.srvIndex = srvIndex;
    data.srvHandleCPU = srvManager_->GetCPUDescriptorHandle(srvIndex);
    data.srvHandleGPU = srvManager_->GetGPUDescriptorHandle(srvIndex);
    data.loadState = TextureData::LoadState::kGPUReady;
    if (resource) {
        const D3D12_RESOURCE_DESC desc = resource->GetDesc();
        data.metadata = {};
        data.metadata.width = static_cast<size_t>(desc.Width);
        data.metadata.height = desc.Height;
        data.metadata.depth = 1;
        data.metadata.arraySize = 1;
        data.metadata.mipLevels = desc.MipLevels;
        data.metadata.format = desc.Format;
        data.metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
    }
}

void TextureManager::CreateSolidColorTexture(const std::string& name, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    OutputDebugStringA(("CreateSolidColorTexture called: " + name + "\n").c_str());

    // 既に存在する場合は何もしない
    if (textureDatas.contains(name)) {
        OutputDebugStringA("  -> Already exists, skipping\n");
        return;
    }

    // テクスチャ枚数上限チェック
    if (!srvManager_->CanAllocate()) {
        OutputDebugStringA("TextureManager: SRV limit reached\n");
        return;
    }

    // 1x1ピクセルのテクスチャデータを作成
    uint8_t pixelData[kRGBA8BytesPerPixel] = { r, g, b, a };

    // ScratchImageを使って1x1テクスチャを作成
    DirectX::ScratchImage image;
    HRESULT hr = image.Initialize2D(
        DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
        1, 1,  // width, height
        1, 1   // arraySize, mipLevels
    );

    if (FAILED(hr)) {
        OutputDebugStringA("TextureManager: Failed to initialize ScratchImage\n");
        return;
    }

    // ピクセルデータをコピー
    const DirectX::Image* img = image.GetImage(0, 0, 0);
    if (img && img->pixels) {
        memcpy(img->pixels, pixelData, kRGBA8BytesPerPixel);
    }

    // テクスチャデータの作成
    TextureData& textureData = textureDatas[name];
    textureData.metadata = image.GetMetadata();
    textureData.isDynamic = false;

    // テクスチャリソース生成
    textureData.resource = spriteManager_->CreateTextureResource(
        dxCore_->GetDevice(),
        textureData.metadata
    );

    textureData.resource->SetName(std::wstring(name.begin(), name.end()).c_str());

    // テクスチャデータ転送
    spriteManager_->UploadTextureData(
        textureData.resource.Get(),
        image,
        dxCore_->GetDevice(),
        dxCore_->GetCommandList()
    );

    // SRVインデックスを確保
    textureData.srvIndex = srvManager_->Allocate();

    // SRVを生成
    srvManager_->CreateSRVForTexture2D(
        textureData.srvIndex,
        textureData.resource.Get(),
        textureData.metadata.format,
        static_cast<UINT>(textureData.metadata.mipLevels)
    );

    // 同期で完了するパスなので GPUReady 状態に遷移させる
    textureData.loadState = TextureData::LoadState::kGPUReady;

    OutputDebugStringA(("TextureManager: Created solid color texture: " + name + "\n").c_str());
}

const std::string& TextureManager::EnsureWhiteTexture()
{
    static const std::string kWhite = DefaultTextures::kWhite;
    if (!HasTexture(kWhite)) {
        CreateSolidColorTexture(kWhite, kWhiteChannel, kWhiteChannel, kWhiteChannel, kWhiteChannel);
    }
    return kWhite;
}

void TextureManager::LoadTextureOrWhite(std::string& filePath)
{
    if (filePath.empty()) {
        filePath = EnsureWhiteTexture();
    }
    LoadTexture(filePath);
    if (!HasTexture(filePath)) {
        filePath = EnsureWhiteTexture();
        LoadTexture(filePath);
    }
}

bool TextureManager::LoadLinearTextureOrClear(std::string& filePath)
{
    if (filePath.empty()) {
        return false;
    }
    LoadTextureLinear(filePath);
    if (!HasTexture(filePath)) {
        filePath.clear();
        return false;
    }
    return true;
}

void TextureManager::CreateDynamicTexture(const std::string& name, uint32_t width, uint32_t height,
    DXGI_FORMAT format)
{
    // 既に存在する場合は何もしない
    if (textureDatas.contains(name))
    {
        OutputDebugStringA("TextureManager: Dynamic texture already exists\n");
        return;
    }

    // テクスチャ枚数上限チェック
    if (!srvManager_->CanAllocate())
    {
        OutputDebugStringA("TextureManager: SRV limit reached\n");
        return;
    }

    char buf[kLogBufferSize];
    sprintf_s(buf, "CreateDynamicTexture: %s, %u x %u\n", name.c_str(), width, height);
    OutputDebugStringA(buf);

    TextureData& textureData = textureDatas[name];
    textureData.isDynamic = true;

    // メタデータを設定
    textureData.metadata.width = width;
    textureData.metadata.height = height;
    textureData.metadata.depth = 1;
    textureData.metadata.arraySize = 1;
    textureData.metadata.mipLevels = 1;
    textureData.metadata.format = format;
    textureData.metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    // テクスチャリソースを作成（DEFAULTヒープ）
    D3D12_RESOURCE_DESC resourceDesc{};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = width;
    resourceDesc.Height = height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = format;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

    D3D12_HEAP_PROPERTIES heapProps{};
    heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

    // 初期ステートをPIXEL_SHADER_RESOURCEにする
    HRESULT hr = dxCore_->GetDevice()->CreateCommittedResource(
        &heapProps,
        D3D12_HEAP_FLAG_NONE,
        &resourceDesc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        nullptr,
        IID_PPV_ARGS(&textureData.resource)
    );

    if (FAILED(hr))
    {
        char errorLog[kLogBufferSize];
        sprintf_s(errorLog, "TextureManager: CreateCommittedResource failed (0x%08X)\n", hr);
        OutputDebugStringA(errorLog);
        textureDatas.erase(name);
        return;
    }

    // アップロードバッファを作成
    UINT64 uploadBufferSize = 0;
    dxCore_->GetDevice()->GetCopyableFootprints(
        &resourceDesc, 0, 1, 0, nullptr, nullptr, nullptr, &uploadBufferSize
    );

    D3D12_HEAP_PROPERTIES uploadHeapProps{};
    uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

    D3D12_RESOURCE_DESC uploadBufferDesc{};
    uploadBufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    uploadBufferDesc.Width = uploadBufferSize;
    uploadBufferDesc.Height = 1;
    uploadBufferDesc.DepthOrArraySize = 1;
    uploadBufferDesc.MipLevels = 1;
    uploadBufferDesc.Format = DXGI_FORMAT_UNKNOWN;
    uploadBufferDesc.SampleDesc.Count = 1;
    uploadBufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    hr = dxCore_->GetDevice()->CreateCommittedResource(
        &uploadHeapProps,
        D3D12_HEAP_FLAG_NONE,
        &uploadBufferDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(&textureData.uploadBuffer)
    );

    if (FAILED(hr))
    {
        char errorLog[kLogBufferSize];
        sprintf_s(errorLog, "TextureManager: CreateCommittedResource for upload failed (0x%08X)\n", hr);
        OutputDebugStringA(errorLog);
        textureDatas.erase(name);
        return;
    }

    // GPU検証エラー等でリソースを特定できるよう名前を付ける（動的テクスチャ＝カメラ/QR等）
    textureData.resource->SetName(std::wstring(name.begin(), name.end()).c_str());

    // SRVインデックスを確保
    textureData.srvIndex = srvManager_->Allocate();

    // SRVを生成
    srvManager_->CreateSRVForTexture2D(
        textureData.srvIndex,
        textureData.resource.Get(),
        format,
        1
    );

    // 同期で完了するパスなので GPUReady 状態に遷移させる
    textureData.loadState = TextureData::LoadState::kGPUReady;

    OutputDebugStringA("TextureManager: Dynamic texture created successfully\n");
}

void TextureManager::UpdateDynamicTexture(const std::string& name, const uint8_t* data, size_t dataSize)
{
    if (data == nullptr || dataSize == 0)
    {
        return;
    }

    auto it = textureDatas.find(name);
    if (it == textureDatas.end() || !it->second.isDynamic)
    {
        return;
    }

    TextureData& textureData = it->second;

    if (!textureData.resource || !textureData.uploadBuffer)
    {
        return;
    }

    // フットプリントを取得
    D3D12_RESOURCE_DESC resourceDesc = textureData.resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    UINT numRows;
    UINT64 rowSizeInBytes;
    UINT64 totalBytes;
    dxCore_->GetDevice()->GetCopyableFootprints(
        &resourceDesc, 0, 1, 0, &footprint, &numRows, &rowSizeInBytes, &totalBytes
    );

    // アップロードバッファにデータをコピー
    uint8_t* mappedData = nullptr;
    D3D12_RANGE readRange{ 0, 0 };
    HRESULT hr = textureData.uploadBuffer->Map(0, &readRange, reinterpret_cast<void**>(&mappedData));
    if (FAILED(hr))
    {
        return;
    }

    // 行ごとにコピー
    uint32_t srcRowPitch = static_cast<uint32_t>(textureData.metadata.width * kRGBA8BytesPerPixel);
    uint32_t dstRowPitch = footprint.Footprint.RowPitch;

    for (UINT row = 0; row < numRows; row++)
    {
        size_t srcOffset = row * srcRowPitch;
        size_t dstOffset = footprint.Offset + row * dstRowPitch;

        if (srcOffset + srcRowPitch <= dataSize)
        {
            memcpy(mappedData + dstOffset, data + srcOffset, srcRowPitch);
        }
    }

    textureData.uploadBuffer->Unmap(0, nullptr);

    // コマンドリストでコピー
    ID3D12GraphicsCommandList* commandList = dxCore_->GetCommandList();

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = textureData.resource.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    commandList->ResourceBarrier(1, &barrier);

    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = textureData.resource.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = textureData.uploadBuffer.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint = footprint;

    commandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    commandList->ResourceBarrier(1, &barrier);
}

// =====================================================================
// 非同期ロード (CPU/GPU 二段分離)
// =====================================================================

void TextureManager::LoadTextureCPU(const std::string& filePath, bool linear)
{
    if (!ClaimTextureSlot(filePath, linear)) {
        return;
    }
    if (TryRegisterDirectStorageTexture(filePath)) {
        return;
    }

    DirectX::ScratchImage image{};
    DirectX::ScratchImage mipImages{};
    if (!DecodeTextureBytes(filePath, linear, image) || !BuildMipChain(image, linear, mipImages)) {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        textureDatas.erase(filePath);
        return;
    }

    // --- 結果を書き戻す ---
    {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        auto it = textureDatas.find(filePath);
        if (it == textureDatas.end()) {
            return;
        }
        it->second.metadata = mipImages.GetMetadata();
        it->second.cpuImage = std::move(mipImages);
        it->second.loadState = TextureData::LoadState::kCPUReady;
    }
}

bool TextureManager::ClaimTextureSlot(const std::string& filePath, bool linear)
{
    // 既にエントリがある（CPU/GPU いずれかのフェーズが進行中 or 完了）なら何もしない
    {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        if (textureDatas.contains(filePath)) {
            return false;
        }
        // プレースホルダエントリを置いて多重ロードを防ぐ
        TextureData& slot = textureDatas[filePath];
        slot.loadState = TextureData::LoadState::kUnloaded;
        slot.isLinear = linear;
    }
    return true;
}

bool TextureManager::TryRegisterDirectStorageTexture(const std::string& filePath)
{
    // --- pack モード + DirectStorage 利用可能 + .dds なら DirectStorage 経路 ---
    // 診断用フラグ: false の間は DStorage 経路をスキップし AssetLocator::LoadAll 経由にする
    constexpr bool kEnableDirectStoragePath = true;
    if (kEnableDirectStoragePath) {
        auto* loc = AssetLocator::GetInstance();
        auto* ds = DStorageManager::GetInstance();
        const bool isDDS =
            filePath.size() >= kDDSExtensionLength &&
            (filePath.compare(filePath.size() - kDDSExtensionLength, kDDSExtensionLength, ".dds") == 0 ||
             filePath.compare(filePath.size() - kDDSExtensionLength, kDDSExtensionLength, ".DDS") == 0);
        if (isDDS && loc->IsPackMode() && ds->IsInitialized() && ds->GetPackFile()) {
            uint64_t packOffset = 0, uncompressedSize = 0, compressedSize = 0;
            uint8_t  compression = 0;
            if (loc->GetPackEntryInfoEx(filePath, packOffset,
                                        uncompressedSize, compressedSize, compression)) {
                // DDS ヘッダーは pack 上で常に raw 格納 (148B)。
                // Open() の AssetHandle.size_ は compressedSize を指しているが、
                // 先頭 148B は uncompressed 領域なので普通に ReadAt 可能。
                AssetHandle h = loc->Open(filePath);
                uint8_t headerBytes[kDDSHeaderReadBufferSize]{};
                const uint32_t headerReadSize = static_cast<uint32_t>(
                    std::min<uint64_t>(sizeof(headerBytes), h.GetSize()));
                if (h.IsValid() && h.ReadAt(0, headerBytes, headerReadSize)) {
                    DDS::ParsedDDS info;
                    if (DDS::ParseDDS(headerBytes, headerReadSize, info) &&
                        info.format != DXGI_FORMAT_UNKNOWN) {
                        std::lock_guard<std::mutex> lock(textureDatasMutex_);
                        auto it = textureDatas.find(filePath);
                        if (it != textureDatas.end()) {
                            DirectX::TexMetadata meta{};
                            meta.width = info.width;
                            meta.height = info.height;
                            meta.depth = 1;
                            meta.arraySize = info.arraySize;
                            meta.mipLevels = info.mipLevels;
                            meta.format = info.format;
                            meta.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
                            if (info.isCubemap) {
                                meta.miscFlags |= DirectX::TEX_MISC_TEXTURECUBE;
                            }
                            it->second.metadata = meta;
                            it->second.useDirectStorage = true;
                            // pack 上のレイアウト: [148B raw header] + [payload(無圧縮 or GDeflate)]
                            // payload 開始 = packOffset + 148 (info.payloadOffset と一致)
                            it->second.dsPayloadOffset = packOffset + info.payloadOffset;
                            it->second.dsCompressed = (compression == 1);  // 1 = GDEFLATE
                            if (it->second.dsCompressed) {
                                // pack 上のサイズ = compressedSize - header(148)
                                it->second.dsPayloadSize =
                                    static_cast<uint32_t>(compressedSize - info.payloadOffset);
                                // 解凍後サイズ = uncompressedSize - header(148)
                                it->second.dsUncompressedSize =
                                    static_cast<uint32_t>(uncompressedSize - info.payloadOffset);
                            } else {
                                it->second.dsPayloadSize =
                                    static_cast<uint32_t>(uncompressedSize - info.payloadOffset);
                                it->second.dsUncompressedSize = it->second.dsPayloadSize;
                            }
                            it->second.loadState = TextureData::LoadState::kCPUReady;
                            {
                                char dbg[kDStorageLogBufferSize];
                                sprintf_s(dbg,
                                    "[DS] %s w=%u h=%u mips=%u arr=%u fmt=%u "
                                    "comp=%u packOff=%llu hdrOff=%u dsOff=%llu "
                                    "src=%u uncomp=%u\n",
                                    filePath.c_str(),
                                    (unsigned)info.width, (unsigned)info.height,
                                    (unsigned)info.mipLevels, (unsigned)info.arraySize,
                                    (unsigned)info.format,
                                    (unsigned)compression,
                                    (unsigned long long)packOffset,
                                    (unsigned)info.payloadOffset,
                                    (unsigned long long)it->second.dsPayloadOffset,
                                    (unsigned)it->second.dsPayloadSize,
                                    (unsigned)it->second.dsUncompressedSize);
                                OutputDebugStringA(dbg);
                            }
                            return true;
                        }
                    }
                }
            }
            // ここに来たら DirectStorage 経路は使えない → フォールバック
        }
    }
    return false;
}

bool TextureManager::DecodeTextureBytes(const std::string& filePath, bool linear, DirectX::ScratchImage& image)
{
    // --- AssetLocator 経由でバイト列取得（FS/Pack 両モード対応）→ Memory API でデコード ---
    std::vector<uint8_t> bytes = AssetLocator::GetInstance()->LoadAll(filePath);
    if (bytes.empty()) {
        OutputDebugStringA(("LoadTextureCPU: LoadAll returned empty for '" + filePath
                            + "' (mode=" + AssetLocator::GetInstance()->GetModeName()
                            + ")\n").c_str());
        return false;
    }

    HRESULT hr;
    const bool isDDS = filePath.size() >= kDDSExtensionLength &&
        std::equal(filePath.end() - kDDSExtensionLength, filePath.end(), ".dds",
                   [](char a, char b) {
                       return std::tolower(static_cast<unsigned char>(a))
                            == std::tolower(static_cast<unsigned char>(b));
                   });
    if (isDDS) {
        hr = DirectX::LoadFromDDSMemory(
            bytes.data(), bytes.size(), DirectX::DDS_FLAGS_NONE, nullptr, image);
    } else {
        auto wicFlags = linear ? DirectX::WIC_FLAGS_IGNORE_SRGB : DirectX::WIC_FLAGS_FORCE_SRGB;
        hr = DirectX::LoadFromWICMemory(
            bytes.data(), bytes.size(), wicFlags, nullptr, image);
    }
    if (FAILED(hr)) {
        char hrbuf[kHResultLogBufferSize];
        sprintf_s(hrbuf, " (hr=0x%08X)", static_cast<unsigned>(hr));
        OutputDebugStringA(("LoadTextureCPU: Decode failed for '" + filePath
                            + "'" + hrbuf + "\n").c_str());
        return false;
    }
    return true;
}

bool TextureManager::BuildMipChain(DirectX::ScratchImage& image, bool linear, DirectX::ScratchImage& mipImages)
{
    if (DirectX::IsCompressed(image.GetMetadata().format)) {
        // 圧縮フォーマット（BC7/BC6H など）は既存ミップを使う
        mipImages = std::move(image);
    } else {
        auto filter = linear ? DirectX::TEX_FILTER_DEFAULT : DirectX::TEX_FILTER_SRGB;
        const HRESULT hr = DirectX::GenerateMipMaps(
            image.GetImages(), image.GetImageCount(), image.GetMetadata(),
            filter, 0, mipImages);
        if (FAILED(hr)) {
            return false;
        }
    }
    return true;
}

void TextureManager::LoadTextureGPU(const std::string& filePath)
{
    // メインスレッド専用。CPU フェーズが先に完了している前提。
    TextureData* data = nullptr;
    {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        auto it = textureDatas.find(filePath);
        if (it == textureDatas.end()) {
            return;
        }
        if (it->second.loadState == TextureData::LoadState::kGPUReady) {
            return;
        }
        data = &it->second;
        assert((data->loadState == TextureData::LoadState::kCPUReady
                || data->loadState == TextureData::LoadState::kGPUPending)
               && "LoadTextureGPU called before LoadTextureCPU");
    }
    // ※ unordered_map は要素を挿入してもポインタ無効化しないため
    //   ロック外で data を経由して触ってよい（同じエントリへは他から触らない契約）

    // 裏の先読みが DirectStorage へ送ったまま：そこまでの転送を待って仕上げる
    if (data->loadState == TextureData::LoadState::kGPUPending) {
        DStorageManager::GetInstance()->SubmitAndWait();
        FinishDirectStorageTexture(*data);
        return;
    }

    assert(srvManager_->CanAllocate());

    // --- DirectStorage 経路: pack ファイルから VRAM へ直接転送 ---
    if (data->useDirectStorage) {
        CreateDirectStorageTexture(*data, filePath);
        DStorageManager::GetInstance()->SubmitAndWait();
        FinishDirectStorageTexture(*data);
        return;
    }

    // --- 既存経路: CPU メモリ経由でアップロード ---
    data->resource = spriteManager_->CreateTextureResource(
        dxCore_->GetDevice(), data->metadata);

    // GPU検証エラー等でリソースを特定できるよう名前を付ける（非DStorage経路）
    data->resource->SetName(std::wstring(filePath.begin(), filePath.end()).c_str());

    spriteManager_->UploadTextureData(
        data->resource.Get(), data->cpuImage,
        dxCore_->GetDevice(), dxCore_->GetCommandList());

    data->srvIndex = srvManager_->Allocate();

    if (data->metadata.IsCubemap()) {
        srvManager_->CreateSRVForCubemap(
            data->srvIndex, data->resource.Get(),
            data->metadata.format,
            static_cast<UINT>(data->metadata.mipLevels));
    } else if (data->metadata.arraySize > 1) {
        srvManager_->CreateSRVForTexture2DArray(
            data->srvIndex, data->resource.Get(),
            data->metadata.format,
            static_cast<UINT>(data->metadata.mipLevels),
            static_cast<UINT>(data->metadata.arraySize));
    } else {
        srvManager_->CreateSRVForTexture2D(
            data->srvIndex, data->resource.Get(),
            data->metadata.format,
            static_cast<UINT>(data->metadata.mipLevels));
    }

    // CPU 側 ScratchImage はもう不要、解放
    data->cpuImage = DirectX::ScratchImage{};
    data->loadState = TextureData::LoadState::kGPUReady;
}

void TextureManager::CreateDirectStorageTexture(TextureData& data, const std::string& filePath)
{
    // 1. ID3D12Resource を COMMON state で作成
    //    （DirectStorage は新 barrier-layout モデル前提のため COMMON が必須。
    //     既存の SpriteManager::CreateTextureResource は COPY_DEST 初期化なので使えない）
    D3D12_RESOURCE_DESC desc{};
    desc.Width = static_cast<UINT>(data.metadata.width);
    desc.Height = static_cast<UINT>(data.metadata.height);
    desc.MipLevels = static_cast<UINT16>(data.metadata.mipLevels);
    desc.DepthOrArraySize = static_cast<UINT16>(data.metadata.arraySize);
    desc.Format = data.metadata.format;
    desc.SampleDesc.Count = 1;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = D3D12_RESOURCE_FLAG_NONE;

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;

    [[maybe_unused]] HRESULT hr = dxCore_->GetDevice()->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COMMON,
        nullptr, IID_PPV_ARGS(&data.resource));
    assert(SUCCEEDED(hr));

    // GPU検証エラー等でリソースを特定できるよう名前を付ける（DStorage経路）
    data.resource->SetName(std::wstring(filePath.begin(), filePath.end()).c_str());

    // 2. DirectStorage で payload を全 subresource に転送（送出は呼び出し側）
    //    pack ファイル側で D3D12 placed-footprint レイアウト (行256B/開始512B 整列)
    //    に変換済みなので、MULTIPLE_SUBRESOURCES で 1 リクエストにまとめられる。
    //    GDeflate 圧縮されているなら CompressionFormat を付ける版を使う。
    auto* ds = DStorageManager::GetInstance();
    if (data.dsCompressed) {
        ds->EnqueueMultipleSubresourcesCompressed(
            ds->GetPackFile(),
            data.dsPayloadOffset,
            data.dsPayloadSize,
            data.dsUncompressedSize,
            data.resource.Get(),
            0);
    } else {
        ds->EnqueueMultipleSubresources(
            ds->GetPackFile(),
            data.dsPayloadOffset,
            data.dsPayloadSize,
            data.resource.Get(),
            0);
    }

    // 3. SRV 作成（ディスクリプタを書くだけなので転送の完了を待たなくてよい）
    data.srvIndex = srvManager_->Allocate();
    if (data.metadata.IsCubemap()) {
        srvManager_->CreateSRVForCubemap(
            data.srvIndex, data.resource.Get(),
            data.metadata.format,
            static_cast<UINT>(data.metadata.mipLevels));
    } else if (data.metadata.arraySize > 1) {
        // 地形の層など（Texture2DArray）。Texture2D の SRV だと 1 枚目しか見えない
        srvManager_->CreateSRVForTexture2DArray(
            data.srvIndex, data.resource.Get(),
            data.metadata.format,
            static_cast<UINT>(data.metadata.mipLevels),
            static_cast<UINT>(data.metadata.arraySize));
    } else {
        srvManager_->CreateSRVForTexture2D(
            data.srvIndex, data.resource.Get(),
            data.metadata.format,
            static_cast<UINT>(data.metadata.mipLevels));
    }

    data.loadState = TextureData::LoadState::kGPUPending;
}

void TextureManager::FinishDirectStorageTexture(TextureData& data)
{
    // 転送が終わってから、メインコマンドリストで COMMON → GENERIC_READ に遷移する。
    // 転送の途中でバリアを積むと、DirectStorage の書き込みとグラフィックスキューの読み出しが重なる
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = data.resource.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
    dxCore_->GetCommandList()->ResourceBarrier(1, &barrier);

    data.loadState = TextureData::LoadState::kGPUReady;
}

bool TextureManager::BeginTextureGPUAsync(const std::string& filePath)
{
    TextureData* data = nullptr;
    {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        auto it = textureDatas.find(filePath);
        if (it == textureDatas.end()) {
            return false;
        }
        if (it->second.loadState != TextureData::LoadState::kCPUReady) {
            return false;
        }
        data = &it->second;
    }
    if (!data->useDirectStorage) {
        LoadTextureGPU(filePath);
        return false;
    }
    assert(srvManager_->CanAllocate());
    CreateDirectStorageTexture(*data, filePath);
    return true;
}

void TextureManager::FinishTextureGPU(const std::string& filePath)
{
    TextureData* data = nullptr;
    {
        std::lock_guard<std::mutex> lock(textureDatasMutex_);
        auto it = textureDatas.find(filePath);
        if (it == textureDatas.end() || it->second.loadState != TextureData::LoadState::kGPUPending) {
            return;
        }
        data = &it->second;
    }
    FinishDirectStorageTexture(*data);
}

bool TextureManager::IsCPUReady(const std::string& filePath) const
{
    std::lock_guard<std::mutex> lock(textureDatasMutex_);
    auto it = textureDatas.find(filePath);
    return it != textureDatas.end()
        && it->second.loadState >= TextureData::LoadState::kCPUReady;
}

bool TextureManager::IsGPUReady(const std::string& filePath) const
{
    std::lock_guard<std::mutex> lock(textureDatasMutex_);
    auto it = textureDatas.find(filePath);
    return it != textureDatas.end()
        && it->second.loadState == TextureData::LoadState::kGPUReady;
}

// =====================================================================
// 同期ラッパー（既存 API 互換）
// =====================================================================

void TextureManager::LoadTexture(const std::string& filePath)
{
    if (loadObserver_) {
        loadObserver_(filePath, false);
    }
    OutputDebugStringA(("LoadTexture called: " + filePath + "\n").c_str());
    if (IsGPUReady(filePath)) {
        OutputDebugStringA("  -> Already exists, skipping\n");
        return;
    }
    // どこから読んでいるかを明示
    OutputDebugStringA((std::string("  -> Loading via ")
                        + AssetLocator::GetInstance()->GetModeName() + "\n").c_str());
    LoadTextureCPU(filePath, false);
    LoadTextureGPU(filePath);
}

void TextureManager::LoadTextureLinear(const std::string& filePath)
{
    if (loadObserver_) {
        loadObserver_(filePath, true);
    }
    if (IsGPUReady(filePath)) {
        return;
    }
    LoadTextureCPU(filePath, true);
    LoadTextureGPU(filePath);
}

TextureManager* TextureManager::GetInstance()
{
    static TextureManager sInstance;

    return &sInstance;
}

const DirectX::TexMetadata& TextureManager::GetMetaData(const std::string& filePath)
{
    // filePathがキーなので、unordered_mapから直接取得
    auto it = textureDatas.find(filePath);

    if (it != textureDatas.end()) {
        return it->second.metadata;
    }

    // 見つからない場合は停止
    assert(0);
    static DirectX::TexMetadata sDummy{};
    return sDummy;
}

uint32_t TextureManager::GetSrvIndex(const std::string& filePath)
{
    // filePathがキーなので、unordered_mapから直接取得
    auto it = textureDatas.find(filePath);

    if (it != textureDatas.end()) {
        return it->second.srvIndex;
    }

    // 見つからない場合は停止
    assert(0);
    return 0;
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string& filePath)
{
    auto it = textureDatas.find(filePath);

    if (it != textureDatas.end()) {
        return srvManager_->GetGPUDescriptorHandle(it->second.srvIndex);
    }

    // 見つからない場合、要求されたパスと登録済みキーを出力
    OutputDebugStringA(("GetSrvHandleGPU MISS: '" + filePath + "'\n").c_str());
    OutputDebugStringA(("  Mode: " + std::string(AssetLocator::GetInstance()->GetModeName())
                        + ", Exists in locator: "
                        + (AssetLocator::GetInstance()->Exists(filePath) ? "YES" : "NO")
                        + "\n").c_str());
    OutputDebugStringA("Registered textures:\n");
    for (const auto& pair : textureDatas) {
        OutputDebugStringA(("  - " + pair.first + "\n").c_str());
    }

    assert(0 && "Texture not found!");
    return D3D12_GPU_DESCRIPTOR_HANDLE{};
}

void TextureManager::Finalize()
{
    textureDatas.clear();
}

} // namespace ArcanaEngine
