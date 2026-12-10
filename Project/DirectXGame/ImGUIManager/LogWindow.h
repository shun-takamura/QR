#pragma once
#include "IImGuiWindow.h"
#include "../debug/LogBuffer.h"

namespace ArcanaEngine {

/// <summary>
/// ログ表示ウィンドウ
/// </summary>
class LogWindow : public IImGuiWindow {
public:
    /// <summary>"Log" ウィンドウとして作る（オートスクロールは ON）</summary>
    LogWindow() : IImGuiWindow("Log"), autoScroll_(true) {}

protected:
    /// <summary>LogBuffer のログをレベルごとの色で並べる。Clear ボタンで消し、オートスクロールを切り替えられる</summary>
    void OnDraw() override {
#ifdef _DEBUG

        // クリアボタンとオートスクロール設定
        if (ImGui::Button("Clear")) {
            LogBuffer::GetInstance()->Clear();
        }
        ImGui::SameLine();
        ImGui::Checkbox("Auto Scroll", &autoScroll_);
        ImGui::Separator();

        // ログ表示エリア
        ImGui::BeginChild("LogScrollRegion", ImVec2(0, 0), false, 
                          ImGuiWindowFlags_HorizontalScrollbar);

        const auto& logs = LogBuffer::GetInstance()->GetLogs();
        for (const auto& log : logs) {
            // レベルに応じた色設定
            ImVec4 color;
            const char* prefix;
            switch (log.level) {
                case LogBuffer::Level::kInfo:
                    color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);  // 白
                    prefix = "[Info]";
                    break;
                case LogBuffer::Level::kWarning:
                    color = ImVec4(1.0f, 1.0f, 0.0f, 1.0f);  // 黄
                    prefix = "[Warn]";
                    break;
                case LogBuffer::Level::kError:
                    color = kErrorColor;  // 赤
                    prefix = "[Error]";
                    break;
                default:
                    color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
                    prefix = "[?]";
                    break;
            }

            ImGui::TextColored(color, "[%s] %s %s", 
                               log.timestamp.c_str(), prefix, log.message.c_str());
        }

        // オートスクロール
        if (autoScroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
            ImGui::SetScrollHereY(1.0f);
        }

        ImGui::EndChild();

#endif // DEBUG
    }

private:
    // Error のログの色（赤）
    static constexpr ImVec4 kErrorColor = ImVec4(1.0f, 0.3f, 0.3f, 1.0f);

    bool autoScroll_;
};

} // namespace ArcanaEngine
