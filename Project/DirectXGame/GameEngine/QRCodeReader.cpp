#include "QRCodeReader.h"
#include <imgui.h>

extern "C" {
#include "quirc.h"
}

namespace ArcanaEngine {

namespace {
    // RGBA の 1 画素の大きさ [byte]
    constexpr uint32_t kBytesPerPixel = 4;
    // グレースケールに直すときの R の重み（ITU-R BT.601）
    constexpr float kLumaWeightR = 0.299f;
    // グレースケールに直すときの G の重み（ITU-R BT.601）
    constexpr float kLumaWeightG = 0.587f;
    // グレースケールに直すときの B の重み（ITU-R BT.601）
    constexpr float kLumaWeightB = 0.114f;
}

QRCodeReader* QRCodeReader::GetInstance()
{
    static QRCodeReader sInstance;
    return &sInstance;
}

bool QRCodeReader::Decode(const uint8_t* rgbaData, uint32_t width, uint32_t height)
{
    hasDetected_ = false;
    qrCodeData_.clear();

    if (rgbaData == nullptr || width == 0 || height == 0)
    {
        return false;
    }

    // quircオブジェクトを作成
    struct quirc* qr = quirc_new();
    if (!qr)
    {
        return false;
    }

    // 画像サイズを設定
    if (quirc_resize(qr, width, height) < 0)
    {
        quirc_destroy(qr);
        return false;
    }

    // グレースケール画像を取得するバッファ
    uint8_t* image = quirc_begin(qr, nullptr, nullptr);

    // RGBAからグレースケールに変換
    uint32_t pixelCount = width * height;
    for (uint32_t i = 0; i < pixelCount; i++)
    {
        uint8_t r = rgbaData[i * kBytesPerPixel + 0];
        uint8_t g = rgbaData[i * kBytesPerPixel + 1];
        uint8_t b = rgbaData[i * kBytesPerPixel + 2];
        // 標準的なグレースケール変換
        image[i] = static_cast<uint8_t>(kLumaWeightR * r + kLumaWeightG * g + kLumaWeightB * b);
    }

    // QRコードを検出
    quirc_end(qr);

    // 検出されたQRコードの数を取得
    int count = quirc_count(qr);

    if (count > 0)
    {
        // 最初のQRコードを取得
        struct quirc_code code;
        struct quirc_data data;

        quirc_extract(qr, 0, &code);

        // デコード
        quirc_decode_error_t err = quirc_decode(&code, &data);

        if (err == QUIRC_SUCCESS)
        {
            // ペイロードから文字列を作成し、不要な文字を除去
            std::string raw(reinterpret_cast<char*>(data.payload), data.payload_len);

            // 末尾のヌル文字や空白を除去
            while (!raw.empty() && (raw.back() == '\0' || raw.back() == '\n' ||
                raw.back() == '\r' || raw.back() == ' ')) {
                raw.pop_back();
            }

            qrCodeData_ = raw;
            hasDetected_ = true;
        }
    }

    quirc_destroy(qr);

    return hasDetected_;
}

void QRCodeReader::Reset()
{
    qrCodeData_.clear();
    hasDetected_ = false;
}

void QRCodeReader::OnImGui()
{
#ifdef USE_IMGUI

    ImGui::Text("=== QR Code Reader ===");

    if (hasDetected_)
    {
        ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "QR Code Detected!");
        ImGui::TextWrapped("Data: %s", qrCodeData_.c_str());
    } else
    {
        ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "No QR code detected");
    }

#endif // USE_IMGUI
}

} // namespace ArcanaEngine
