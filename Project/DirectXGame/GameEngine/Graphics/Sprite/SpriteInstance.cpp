#include "SpriteInstance.h"
#include "MathUtility.h"
#include "ArcProfileMacros.h"

#ifdef USE_IMGUI
#include "imgui.h"
#endif

namespace ArcanaEngine {

namespace {
    // 四角 1 枚の頂点数とインデックス数（三角形 2 枚）
    constexpr int kQuadVertexCount = 4;
    constexpr int kQuadIndexCount = 6;
    // UI の正射影の奥の端（Z）
    constexpr float kOrthographicFarZ = 100.0f;
}

void SpriteInstance::Initialize(SpriteManager* spriteManager, const std::string& filePath,
    const std::string& name)
{
    spriteManager_ = spriteManager;
    textureFilePath_ = filePath;

    if (name.empty()) {
        size_t pos = filePath.find_last_of("/\\");
        if (pos != std::string::npos) {
            name_ = filePath.substr(pos + 1);
        } else {
            name_ = filePath;
        }
    } else {
        name_ = name;
    }

    TextureManager::GetInstance()->LoadTexture(filePath);
    textureGpuHandle_ = TextureManager::GetInstance()->GetSrvHandleGPU(filePath);

    const DirectX::TexMetadata& metadata = TextureManager::GetInstance()->GetMetaData(filePath);
    textureLeftTop_ = { 0.0f, 0.0f };
    textureSize_ = { static_cast<float>(metadata.width), static_cast<float>(metadata.height) };

    CreateVertexBuffer();
    CreateMaterialBuffer();
    CreateTransformationMatrixBuffer();
}

void SpriteInstance::SetTexture(const std::string& filePath)
{
    if (filePath.empty() || filePath == textureFilePath_) {
        return;
    }
    textureFilePath_ = filePath;
    TextureManager::GetInstance()->LoadTexture(filePath);
    textureGpuHandle_ = TextureManager::GetInstance()->GetSrvHandleGPU(filePath);
    // サイズ（size_ / textureSize_）は呼び出し側の指定を維持するため AdjustTextureSize は呼ばない。
}

void SpriteInstance::Update()
{
    float left = 0.0f - anchorPoint_.x;
    float right = 1.0f - anchorPoint_.x;
    float top = 0.0f - anchorPoint_.y;
    float bottom = 1.0f - anchorPoint_.y;

    if (isFlipX_) {
        left = -left;
        right = -right;
    }

    if (isFlipY_) {
        top = -top;
        bottom = -bottom;
    }

    const DirectX::TexMetadata& metadata =
        TextureManager::GetInstance()->GetMetaData(textureFilePath_);
    float texLeft = textureLeftTop_.x / metadata.width;
    float texRight = (textureLeftTop_.x + textureSize_.x) / metadata.width;
    float texTop = textureLeftTop_.y / metadata.height;
    float texBottom = (textureLeftTop_.y + textureSize_.y) / metadata.height;

    // 左下
    vertexData_[0].pos = { left, bottom, 0.0f, 1.0f };           // ← position → pos
    vertexData_[0].texcoord = { texLeft, texBottom };
    // normal行を削除

    // 左上
    vertexData_[1].pos = { left, top, 0.0f, 1.0f };
    vertexData_[1].texcoord = { texLeft, texTop };

    // 右下
    vertexData_[2].pos = { right, bottom, 0.0f, 1.0f };
    vertexData_[2].texcoord = { texRight, texBottom };

    // 右上
    vertexData_[3].pos = { right, top, 0.0f, 1.0f };
    vertexData_[3].texcoord = { texRight, texTop };

    // インデックス
    indexData_[0] = 0;
    indexData_[1] = 1;
    indexData_[2] = 2;
    indexData_[3] = 1;
    indexData_[4] = 3;
    indexData_[5] = 2;

    transform_.scale = { size_.x, size_.y, 1.0f };
    transform_.rotate = { 0.0f, 0.0f, rotation_ };
    transform_.translate = { position_.x, position_.y, 0.0f };

    Matrix4x4 worldMatrix = MakeAffineMatrix(transform_);
    Matrix4x4 viewMatrix = MakeIdentity4x4();
    Matrix4x4 projectionMatrix = MakeOrthographicMatrix(
        0.0f, 0.0f,
        WindowsApplication::kUIWidth,
        WindowsApplication::kUIHeight,
        0.0f, kOrthographicFarZ
    );
    Matrix4x4 wvpMatrix = Multiply(worldMatrix, Multiply(viewMatrix, projectionMatrix));

    transformationMatrixData_->world = worldMatrix;
    transformationMatrixData_->wvp = wvpMatrix;
}

void SpriteInstance::Draw()
{
#ifdef _DEBUG
    if (!visibleInEditor_) {
        return;
    }
#endif
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList = spriteManager_->GetDxCore()->GetCommandList();

    commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);
    commandList->IASetIndexBuffer(&indexBufferView_);

    // PS b0: Material
    commandList->SetGraphicsRootConstantBufferView(
        SpriteManager::kRootMaterial,
        materialResource_->GetGPUVirtualAddress()
    );

    // VS b0: Transformation
    commandList->SetGraphicsRootConstantBufferView(
        SpriteManager::kRootTransformation,
        transformationMatrixResource_->GetGPUVirtualAddress()
    );

    // PS t0: Texture
    commandList->SetGraphicsRootDescriptorTable(
        SpriteManager::kRootTexture,
        TextureManager::GetInstance()->GetSrvHandleGPU(textureFilePath_)
    );

    ARC_PROFILE_COUNT("DrawCall");
    commandList->DrawIndexedInstanced(kQuadIndexCount, 1, 0, 0, 0);
}

SpriteInstance::~SpriteInstance()
{
    if (vertexResource_ && vertexData_) {
        vertexResource_->Unmap(0, nullptr);
        vertexData_ = nullptr;
    }

    if (indexResource_ && indexData_) {
        indexResource_->Unmap(0, nullptr);
        indexData_ = nullptr;
    }

    if (materialResource_ && materialData_) {
        materialResource_->Unmap(0, nullptr);
        materialData_ = nullptr;
    }

    if (transformationMatrixResource_ && transformationMatrixData_) {
        transformationMatrixResource_->Unmap(0, nullptr);
        transformationMatrixData_ = nullptr;
    }
}

void SpriteInstance::AdjustTextureSize()
{
    const DirectX::TexMetadata& metadata = TextureManager::GetInstance()->GetMetaData(textureFilePath_);

    textureSize_.x = static_cast<float>(metadata.width);
    textureSize_.y = static_cast<float>(metadata.height);

    size_ = textureSize_;
}

void SpriteInstance::CreateVertexBuffer()
{
    // SpriteVertexData を使用
    vertexResource_ = spriteManager_->GetDxCore()->CreateBufferResource(sizeof(SpriteVertexData) * kQuadVertexCount);

    indexResource_ = spriteManager_->GetDxCore()->CreateBufferResource(sizeof(uint32_t) * kQuadIndexCount);

    vertexResource_->Map(0, nullptr, reinterpret_cast<void**>(&vertexData_));
    indexResource_->Map(0, nullptr, reinterpret_cast<void**>(&indexData_));

    // 座標セット (position → pos)
    vertexData_[0].pos = { 0.0f, 0.0f, 0.0f, 1.0f };
    vertexData_[1].pos = { static_cast<float>(size_.x), 0.0f, 0.0f, 1.0f };
    vertexData_[2].pos = { 0.0f, static_cast<float>(size_.y), 0.0f, 1.0f };
    vertexData_[3].pos = { static_cast<float>(size_.x), static_cast<float>(size_.y), 0.0f, 1.0f };

    // UV
    vertexData_[0].texcoord = { 0.0f, 0.0f };
    vertexData_[1].texcoord = { 1.0f, 0.0f };
    vertexData_[2].texcoord = { 0.0f, 1.0f };
    vertexData_[3].texcoord = { 1.0f, 1.0f };

    // normalの設定は削除（SpriteVertexDataには存在しない）

    // バッファビュー設定
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = sizeof(SpriteVertexData) * kQuadVertexCount;
    vertexBufferView_.StrideInBytes = sizeof(SpriteVertexData);

    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = sizeof(uint32_t) * kQuadIndexCount;
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void SpriteInstance::CreateMaterialBuffer()
{
    // SpriteMaterialData を使用
    materialResource_ = spriteManager_->GetDxCore()->CreateBufferResource(sizeof(SpriteMaterialData));
    materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

    materialData_->color = { 1, 1, 1, 1 };
    // enableLighting の設定は削除（SpriteMaterialDataには存在しない）
    materialData_->uvTransform = MakeIdentity4x4();
}

void SpriteInstance::CreateTransformationMatrixBuffer()
{
    transformationMatrixResource_ = spriteManager_->GetDxCore()->CreateBufferResource(sizeof(TransformationMatrix));
    transformationMatrixResource_->Map(0, nullptr, reinterpret_cast<void**>(&transformationMatrixData_));

    // 最初の Update までは描かれないよう 0 行列を書き込む（単位行列だと画面の中央付近に一瞬出る）
    transformationMatrixData_->world = MakeZero4x4();
    transformationMatrixData_->wvp = MakeZero4x4();
}

#ifdef USE_IMGUI

void SpriteInstance::OnImGuiInspector()
{
    // Transform
    if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat2("Position", &position_.x, 1.0f);
        ImGui::DragFloat2("Size", &size_.x, 1.0f);

        // 回転をDegreeで表示（内部はラジアン保存）
        float rotationDegree = RadToDeg(rotation_);
        if (ImGui::DragFloat("Rotation", &rotationDegree, 1.0f)) {
            rotation_ = DegToRad(rotationDegree);
        }

        ImGui::DragFloat2("Anchor Point", &anchorPoint_.x, 0.01f, 0.0f, 1.0f);
    }

    // UV座標
    if (ImGui::CollapsingHeader("UV Coordinates", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat2("Texture Left Top", &textureLeftTop_.x, 1.0f);
        ImGui::DragFloat2("Texture Size", &textureSize_.x, 1.0f);

        if (ImGui::Button("Reset to Texture Size")) {
            AdjustTextureSize();
        }
    }

    // Flip
    if (ImGui::CollapsingHeader("Flip")) {
        ImGui::Checkbox("Flip X", &isFlipX_);
        ImGui::Checkbox("Flip Y", &isFlipY_);
    }

    // Color
    if (ImGui::CollapsingHeader("Color")) {
        ImGui::ColorEdit4("Color", &materialData_->color.x);
    }

    // Texture Info
    if (ImGui::CollapsingHeader("Texture")) {
        ImGui::Text("File: %s", textureFilePath_.c_str());

        const DirectX::TexMetadata& metadata =
            TextureManager::GetInstance()->GetMetaData(textureFilePath_);
        ImGui::Text("Original Size: %dx%d",
            static_cast<int>(metadata.width),
            static_cast<int>(metadata.height));
    }
}
#endif

} // namespace ArcanaEngine
