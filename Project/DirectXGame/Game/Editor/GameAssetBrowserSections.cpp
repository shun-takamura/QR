#include "GameAssetBrowserSections.h"

#include "ImGuiManager.h"
#include "SceneEditorWindow.h"
#include "Scene.h"
#include "Components/EntityTag.h"
#include "Components/PrefabManager.h"
#include "Components/Prefab.h"
#include "EditorDropPayload.h"

#include "imgui.h"

#include <string>
#include <vector>
#include <iterator>

using namespace ArcanaEngine;

namespace {

// 削除の確認ダイアログのボタンの幅 [px]
constexpr int kConfirmButtonWidth = 120;

/// <summary>プレハブ一覧を描く（ボタンをドラッグ元として使う）。Debug ビルドのみ</summary>
void DrawPrefabs() {
#ifdef _DEBUG
    // ============================================
    // プリファブ一覧（ボタンをドラッグ元として使う）
    // ============================================
    {
        // 初回だけ自動スキャン
        static bool sPrefabScanned = false;
        if (!sPrefabScanned) {
            PrefabManager::GetInstance()->Rescan();
            sPrefabScanned = true;
        }
        ImGui::TextUnformatted("Prefabs:");
        ImGui::SameLine();
        if (ImGui::Button("Rescan##prefabs")) {
            PrefabManager::GetInstance()->Rescan();
        }
        const auto& prefabs = PrefabManager::GetInstance()->GetAll();
        if (prefabs.empty()) {
            ImGui::TextDisabled("(none in %s)", PrefabManager::GetPrefabDir());
        } else {
            // 削除確認ポップアップ対象（ループ中に Rescan() すると参照が無効化されるため遅延処理する）
            static std::string sPrefabToDelete;
            for (const auto& p : prefabs) {
                ImGui::PushID(p.name.c_str());
                ImGui::Button(p.name.c_str());
                if (ImGui::BeginDragDropSource()) {
                    PrefabDropPayload pld{};
                    CopyToPayload(pld.prefabName, p.name);
                    ImGui::SetDragDropPayload(PREFAB_DROP_PAYLOAD_TYPE, &pld, sizeof(pld));
                    ImGui::Text("Prefab: %s", p.name.c_str());
                    ImGui::TextDisabled("[%s] %s/%s",
                        std::string(GetTagName(p.tag)).c_str(),
                        p.modelDir.c_str(), p.modelFile.c_str());
                    ImGui::EndDragDropSource();
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("x")) {
                    sPrefabToDelete = p.name;
                    ImGui::OpenPopup("Delete Prefab?");
                }
                if (ImGui::BeginPopupModal("Delete Prefab?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::Text("Delete prefab \"%s\" ?", sPrefabToDelete.c_str());
                    ImGui::TextDisabled("This deletes the .json file and cannot be undone.");
                    ImGui::Separator();
                    if (ImGui::Button("Delete", ImVec2(kConfirmButtonWidth, 0))) {
                        if (PrefabManager::Delete(sPrefabToDelete)) {
                            PrefabManager::GetInstance()->Rescan();
                        }
                        sPrefabToDelete.clear();
                        ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                        ImGui::PopID();
                        break; // prefabs 参照が無効化されたのでループを抜ける
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel", ImVec2(kConfirmButtonWidth, 0))) {
                        sPrefabToDelete.clear();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
        }
    }
#endif
}

/// <summary>スプライン追加のボタンを描く（役割タグごとに 4 ボタン）。Debug ビルドのみ</summary>
void DrawSplines() {
#ifdef _DEBUG
    // ============================================
    // スプライン追加（役割タグごとに4ボタン）
    // ============================================
    {
        ImGui::TextUnformatted("Add Spline:");
        struct SplineKind {
            const char* label;
            EntityTag tag;
        };
        const SplineKind kinds[] = {
            { "PlayerRail",   EntityTag::kPlayerRailSpline },
            { "EnemyPath",    EntityTag::kEnemyPathSpline },
            { "FloatingPath", EntityTag::kFloatingPathSpline },
            { "CameraPath",   EntityTag::kCameraPathSpline },
        };
        for (size_t i = 0; i < std::size(kinds); ++i) {
            if (i > 0) {
                ImGui::SameLine();
            }
            if (ImGui::Button(kinds[i].label)) {
                if (auto* scene = ImGuiManager::GetInstance()->GetActiveScene()) {
                    scene->AddDynamicSpline(static_cast<int>(kinds[i].tag));
                }
            }
        }
    }
#endif
}

} // namespace

namespace GameAssetBrowserSections {

void Register() {
    auto& imgui = *ImGuiManager::GetInstance();
    imgui.AddAssetBrowserSection("Prefabs", &DrawPrefabs);
    imgui.AddAssetBrowserSection("Splines", &DrawSplines);
}

} // namespace GameAssetBrowserSections
