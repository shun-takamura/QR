#include "SceneEditorWindow.h"
#include "ImGuiManager.h"
#include "ModelManager.h"
#include "PrimitiveInstance.h"
#include "AssetLocator.h"
#include "Scene.h"
#include "Effect/EffectManager.h"
#include "EditorDropPayload.h"
#include "Json/JsonParser.h"
#include "../debug/LogBuffer.h"

#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <functional>
#include <map>
#include <vector>
#include <string>
#include <utility>

namespace ArcanaEngine {

namespace {
    // .mesh のヘッダーの大きさ / magic の文字数 / flags の位置と大きさ [byte]
    constexpr int kMeshHeaderSize = 12;
    constexpr int kMeshMagicLength = 4;
    constexpr int kMeshFlagsOffset = 8;
    constexpr int kMeshFlagsSize = 4;
    // .mesh の flags のスキニングありのビット
    constexpr int kMeshFlagSkinning = 0x1;
    // シーンの内容が変わってから保存するまでの待ち時間 [秒]
    constexpr float kSceneSaveDebounceSeconds = 0.3f;
    // アセットの一覧で ImGui の ID がぶつからないように種類ごとに足す値
    constexpr int kModelIdOffset = 100000;
    constexpr int kSpriteIdOffset = 200000;
    constexpr int kAnimatedIdOffset = 300000;
    constexpr int kPrimitiveIdOffset = 400000;
    constexpr int kMaterialIdOffset = 500000;
    constexpr int kEffectIdOffset = 600000;
    constexpr int kAnimationIdOffset = 700000;

    /// <summary>大文字小文字を無視した比較（フォルダ/ファイルのアルファベット順用）</summary>
    struct CiLess {
        /// <summary>a が b より前か（大文字小文字を無視した辞書順）</summary>
        /// <param name="a">左辺</param>
        /// <param name="b">右辺</param>
        /// <returns>前なら true</returns>
        bool operator()(const std::string& a, const std::string& b) const {
            return std::lexicographical_compare(
                a.begin(), a.end(), b.begin(), b.end(),
                [](char c1, char c2) {
                    return std::tolower(static_cast<unsigned char>(c1)) <
                           std::tolower(static_cast<unsigned char>(c2));
                });
        }
    };

    /// <summary>
    /// アセット一覧をファイルブラウザ風に見せるためのツリーノード。
    /// folders は CiLess で自動的にアルファベット順。files は葉（表示名＋元コレクションでの index）
    /// </summary>
    struct AssetTreeNode {
        std::map<std::string, AssetTreeNode, CiLess> folders;
        std::vector<std::pair<std::string, int>>     files; // (葉の表示名, 元 index)
    };

    /// <summary>files を再帰的にアルファベット順（CiLess）へソートする</summary>
    /// <param name="node">ソートするノード</param>
    void SortAssetTree(AssetTreeNode& node) {
        std::sort(node.files.begin(), node.files.end(),
            [](const std::pair<std::string, int>& a, const std::pair<std::string, int>& b) {
                return CiLess{}(a.first, b.first);
            });
        for (auto& [name, child] : node.folders) {
            (void)name;
            SortAssetTree(child);
        }
    }

    /// <summary>(displayName, index) の一覧から、'/' 区切りでフォルダ階層ツリーを作る（葉のラベルはパス末尾のファイル名だけ）</summary>
    /// <param name="items">表示名と元の添字の組</param>
    /// <returns>ソート済みのツリーの根</returns>
    AssetTreeNode BuildAssetTree(const std::vector<std::pair<std::string, int>>& items) {
        AssetTreeNode root;
        for (const auto& [displayName, index] : items) {
            AssetTreeNode* cur = &root;
            size_t start = 0;
            while (true) {
                size_t slash = displayName.find('/', start);
                if (slash == std::string::npos) {
                    cur->files.emplace_back(displayName.substr(start), index);
                    break;
                }
                std::string folder = displayName.substr(start, slash - start);
                cur = &cur->folders[folder];
                start = slash + 1;
            }
        }
        SortAssetTree(root);
        return root;
    }

    /// <summary>
    /// ツリーを描く。フォルダを TreeNode で再帰描画 → その階層の葉を renderLeaf(葉名, index) で描く
    /// </summary>
    /// <param name="node">描くノード</param>
    /// <param name="renderLeaf">葉を描く関数</param>
    /// <param name="forceOpen">true（検索中など）なら全フォルダを開いた状態で見せる</param>
    template<typename LeafFn>
    void RenderAssetTree(const AssetTreeNode& node, const LeafFn& renderLeaf, bool forceOpen) {
        for (const auto& [folderName, child] : node.folders) {
            if (forceOpen) {
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            }
            if (ImGui::TreeNode(folderName.c_str())) {
                RenderAssetTree(child, renderLeaf, forceOpen);
                ImGui::TreePop();
            }
        }
        for (const auto& [leafName, index] : node.files) {
            renderLeaf(leafName, index);
        }
    }
}

SceneEditorWindow::SceneEditorWindow(ImGuiManager* manager)
    : IImGuiWindow("Scene Editor"), manager_(manager) {
#ifdef _DEBUG
    workerThread_ = std::thread(&SceneEditorWindow::WorkerFunc, this);
#endif
}

SceneEditorWindow::~SceneEditorWindow() {
#ifdef _DEBUG
    stopRequested_ = true;
    if (workerThread_.joinable()) {
        workerThread_.join();
    }
#endif
}

void SceneEditorWindow::WorkerFunc() {
    // バックグラウンドスレッドでの例外はプロセス全体を落とすため try-catch で保護する
    try {
        // 1. Resources/Models / Resources/Textures / Resources/Models/Animated をスキャン
        // 2. モデルは ModelManager::PreloadCPU で先読み（スプライト・アニメーションは表示のみ。実体はドロップ時にロード）
        ScanModelsAndTextures();
        if (stopRequested_) {
            return;
        }
        scanDone_ = true;

        // ============================================
        // Phase 2: .obj だけ Assimp で CPU 先読み
        //   （一覧表示には不要な先読み最適化なので初回スキャン時のみ実施。
        //     後から追加されたモデルは初回ドロップ時にロードされる）
        // ============================================
        std::vector<ModelEntry> snapshot;
        {
            std::lock_guard<std::mutex> lock(discoveredMutex_);
            snapshot = discoveredModels_;
        }
        for (const auto& entry : snapshot) {
            if (stopRequested_) {
                return;
            }
            try {
                ModelManager::GetInstance()->PreloadCPU(entry.dirPath, entry.filename);
            } catch (...) {
                // 1つの失敗で他を止めない
            }
        }
    } catch (...) {
        // スキャン全体での例外は無視
    }
}

void SceneEditorWindow::ScanModelsAndTextures() {
    try {
        namespace fs = std::filesystem;

        auto* locator = AssetLocator::GetInstance();

        // ============================================
        // Phase 1a: Resources/Models 配下から .mesh / .gltf / .glb / .fbx を列挙
        //   .mesh               → Models カテゴリ
        //   .gltf / .glb / .fbx → Animated カテゴリ
        // ============================================
        const fs::path modelsRoot = fs::path("Resources") / "Models";

        std::vector<ModelEntry> foundModels;
        std::vector<AnimatedEntry> foundAnimated;

        // .mesh ヘッダーの flags bit0 = HAS_SKINNING で Models / Animated を分類
        for (const auto& p : locator->ListByExtension(".mesh", modelsRoot.generic_string())) {
            if (stopRequested_) {
                return;
            }
            fs::path fp(p);

            // ヘッダー先頭 12 バイトを読み、flags を取得
            // [0..3] magic "MESH", [4..7] version, [8..11] flags
            bool hasSkinning = false;
            auto h = locator->Open(p);
            if (h.IsValid()) {
                char hdr[kMeshHeaderSize]{};
                h.Read(hdr, kMeshHeaderSize);
                if (std::memcmp(hdr, "MESH", kMeshMagicLength) == 0) {
                    uint32_t flags = 0;
                    std::memcpy(&flags, hdr + kMeshFlagsOffset, kMeshFlagsSize);
                    hasSkinning = (flags & kMeshFlagSkinning) != 0;
                }
            }

            if (hasSkinning) {
                AnimatedEntry e;
                e.dirPath = fp.parent_path().generic_string();
                e.filename = fp.filename().string();
                e.displayName = fs::relative(fp, modelsRoot).generic_string();
                foundAnimated.push_back(std::move(e));
            } else {
                ModelEntry e;
                e.dirPath = fp.parent_path().generic_string();
                e.filename = fp.filename().string();
                e.displayName = fs::relative(fp, modelsRoot).generic_string();
                foundModels.push_back(std::move(e));
            }
        }

        // 旧フォーマット .gltf/.glb/.fbx も拾えるようにしておく（後方互換）
        for (const char* ext : { ".gltf", ".glb", ".fbx" }) {
            for (const auto& p : locator->ListByExtension(ext, modelsRoot.generic_string())) {
                if (stopRequested_) {
                    return;
                }
                fs::path fp(p);
                AnimatedEntry e;
                e.dirPath = fp.parent_path().generic_string();
                e.filename = fp.filename().string();
                e.displayName = fs::relative(fp, modelsRoot).generic_string();
                foundAnimated.push_back(std::move(e));
            }
        }

        // ============================================
        // Phase 1b: Resources/Textures 配下から .dds を列挙
        // ============================================
        const fs::path texturesRoot = fs::path("Resources") / "Textures";
        std::vector<TextureEntry> foundTextures;
        for (const auto& p : locator->ListByExtension(".dds", texturesRoot.generic_string())) {
            if (stopRequested_) {
                return;
            }
            fs::path fp(p);
            TextureEntry e;
            e.filePath = p;
            e.displayName = fs::relative(fp, texturesRoot).generic_string();
            foundTextures.push_back(std::move(e));
        }

        // ============================================
        // Phase 1c: Resources/Models 配下から .mat を列挙
        // ============================================
        std::vector<MaterialEntry> foundMaterials;
        for (const auto& p : locator->ListByExtension(".mat", modelsRoot.generic_string())) {
            if (stopRequested_) {
                return;
            }
            fs::path fp(p);
            MaterialEntry e;
            e.filePath = p;
            e.displayName = fs::relative(fp, modelsRoot).generic_string();
            foundMaterials.push_back(std::move(e));
        }

        // ============================================
        // Phase 1d: Resources/Models 配下から .anim を列挙
        // ============================================
        std::vector<AnimEntry> foundAnims;
        for (const auto& p : locator->ListByExtension(".anim", modelsRoot.generic_string())) {
            if (stopRequested_) {
                return;
            }
            fs::path fp(p);
            AnimEntry e;
            e.filePath = p;
            e.displayName = fs::relative(fp, modelsRoot).generic_string();
            foundAnims.push_back(std::move(e));
        }

        // 結果を共有領域へ
        {
            std::lock_guard<std::mutex> lock(discoveredMutex_);
            discoveredModels_ = std::move(foundModels);
            discoveredTextures_ = std::move(foundTextures);
            discoveredAnimated_ = std::move(foundAnimated);
            discoveredMaterials_ = std::move(foundMaterials);
            discoveredAnims_ = std::move(foundAnims);
        }
    } catch (...) {
        // スキャン全体での例外は無視
    }
}

void SceneEditorWindow::RefreshEffectsIfChanged() {
    namespace fs = std::filesystem;
    const fs::path effectsDir = fs::path("Resources") / "Json" / "Effects";
    std::error_code ec;
    if (!fs::exists(effectsDir, ec)) {
        // ディレクトリ未作成。一覧は空のまま
        if (!discoveredEffects_.empty()) {
            discoveredEffects_.clear();
        }
        return;
    }

    // ディレクトリ自体の最終書込時刻でホットリロード判定（ファイル追加/削除/書込で更新される）
    auto lwt = fs::last_write_time(effectsDir, ec);
    if (ec) {
        return;
    }

    if (effectsInitialized_ && lwt == effectsLastWriteTime_) {
        return; // 変化なし
    }
    effectsLastWriteTime_ = lwt;
    effectsInitialized_ = true;

    // EffectManager に再ロードさせる（保存済み .json → defs_ にロード）
    EffectManager::GetInstance()->LoadAllDefsInDirectory(effectsDir.generic_string());

    // 一覧を再構築
    discoveredEffects_.clear();
    for (const auto& entry : fs::directory_iterator(effectsDir, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_regular_file()) {
            continue;
        }
        if (entry.path().extension() != ".json") {
            continue;
        }
        EffectEntry e;
        e.displayName = entry.path().stem().string();
        e.filePath    = entry.path().generic_string();
        discoveredEffects_.push_back(std::move(e));
    }
    std::sort(discoveredEffects_.begin(), discoveredEffects_.end(),
        [](const EffectEntry& a, const EffectEntry& b) { return a.displayName < b.displayName; });
}

void SceneEditorWindow::RefreshModelsIfChanged() {
    namespace fs = std::filesystem;

    // 初回スキャンの完了前は何もしない（ワーカーと二重にスキャンしても無駄なため）
    if (!scanDone_) {
        return;
    }

    const fs::path modelsDir = fs::path("Resources") / "Models";
    const fs::path texturesDir = fs::path("Resources") / "Textures";

    std::error_code ec;
    auto modelsTime = fs::last_write_time(modelsDir, ec);
    if (ec) {
        return;
    }
    auto texturesTime = fs::last_write_time(texturesDir, ec);
    if (ec) { // Textures が無くても Models だけで監視は続ける
        texturesTime = {};
    }

    if (!modelsWatchInitialized_) {
        modelsLastWriteTime_ = modelsTime;
        texturesLastWriteTime_ = texturesTime;
        modelsWatchInitialized_ = true;
        return;
    }

    if (modelsTime == modelsLastWriteTime_ && texturesTime == texturesLastWriteTime_) {
        return;  // 変化なし
    }
    modelsLastWriteTime_ = modelsTime;
    texturesLastWriteTime_ = texturesTime;

    // 変化時だけ再列挙（ファイル列挙のみなので同期実行で問題ない）
    ScanModelsAndTextures();
}

void SceneEditorWindow::MarkSceneFileSynced() {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto t = fs::last_write_time(scenePathBuf_, ec);
    if (ec) {
        return;
    }
    sceneLastWriteTime_ = t;
    sceneWatchInitialized_ = true;
}

void SceneEditorWindow::RefreshSceneIfChanged() {
    if (!autoReloadScene_) {
        return;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    auto t = fs::last_write_time(scenePathBuf_, ec);
    if (ec) { // ファイルがまだ無い等
        return;
    }

    if (!sceneWatchInitialized_) {
        sceneLastWriteTime_ = t;
        sceneWatchInitialized_ = true;
        return;
    }
    if (t == sceneLastWriteTime_) {
        return;
    }

    // 読み込みの成否に関わらず記録を進める。失敗時に毎フレ再試行してログを埋めないため。
    // 書き込み途中の中途半端な JSON を掴んでも、LoadSceneFromJson はパースに失敗した時点で
    // 何も壊さずに false を返すだけ。書き込み完了で時刻が再び動くので次のフレームで拾い直せる。
    sceneLastWriteTime_ = t;
    if (auto* scene = manager_->GetActiveScene()) {
        scene->LoadSceneFromJson(scenePathBuf_);
        // 読込直後は「その内容が最新」なので自動保存の基準を合わせる。
        // これをしないと、読み込んだばかりの内容を「編集された」と誤検出して
        // 書き戻し→相手が再読込→…の反響が起きる。
        ResetSceneContentBaseline();
    }
}

void SceneEditorWindow::ResetSceneContentBaseline() {
    auto* scene = manager_->GetActiveScene();
    if (!scene) {
        return;
    }
    const std::string s = scene->SerializeSceneToString();
    sceneContentHash_ = std::hash<std::string>{}(s);
    sceneHashInitialized_ = true;
    sceneDirtyDebounce_ = -1.0f;   // 進行中のデバウンスも打ち切る
}

void SceneEditorWindow::AutoSaveSceneIfDirty(float dt) {
    if (!autoSaveScene_) {
        return;
    }

    auto* scene = manager_->GetActiveScene();
    if (!scene) {
        return;
    }

    // シーンが切り替わったら基準を取り直す。前のシーンの基準のままだと
    // 「内容が変わった」と見なし、新しいシーンの内容で保存先を上書きしてしまう。
    if (scene != autoSaveBaselineScene_) {
        autoSaveBaselineScene_ = scene;
        sceneHashInitialized_ = false;
        sceneDirtyDebounce_ = -1.0f;
    }

    const std::string s = scene->SerializeSceneToString();
    if (s.empty()) { // 保存非対応シーン（Title/Hub 等）
        return;
    }

    const size_t h = std::hash<std::string>{}(s);

    if (!sceneHashInitialized_) {
        sceneContentHash_ = h;
        sceneHashInitialized_ = true;
        return;
    }

    if (h != sceneContentHash_) {
        // 内容が変わった。ドラッグ中は毎フレhere に来るのでデバウンスを張り直し、
        // 手が止まって 0.3 秒経ってから 1 回だけ保存する。
        sceneContentHash_ = h;
        sceneDirtyDebounce_ = kSceneSaveDebounceSeconds;
        return;
    }

    if (sceneDirtyDebounce_ > 0.0f) {
        sceneDirtyDebounce_ -= dt;
        if (sceneDirtyDebounce_ <= 0.0f) {
            sceneDirtyDebounce_ = -1.0f;
            if (!IsSameSceneAsFile(s)) {
                return;
            }
            scene->SaveSceneToJson(scenePathBuf_);
            MarkSceneFileSynced();   // 自分の保存で自動再読込を誘発しない（反響防止）
        }
    }
}

bool SceneEditorWindow::IsSameSceneAsFile(const std::string& serialized) const {
    std::error_code ec;
    if (!std::filesystem::exists(scenePathBuf_, ec)) {
        return true;   // まだ無いファイルは上書きにならない
    }

    const JsonParser::Result file = JsonParser::ParseFile(scenePathBuf_);
    const JsonParser::Result current = JsonParser::Parse(serialized);
    // 読めない時は中身を確かめられないので書かない（壊れたファイルを空で上書きしないため）
    if (!file.success || !current.success) {
        LogBuffer::GetInstance()->Add(
            std::string("Scene auto save skipped (cannot read): ") + scenePathBuf_,
            LogBuffer::Level::kWarning);
        return false;
    }

    const std::string& fileScene = file.value["scene"].AsString();
    const std::string& currentScene = current.value["scene"].AsString();
    if (fileScene != currentScene) {
        LogBuffer::GetInstance()->Add(
            "Scene auto save skipped: " + currentScene + " != " + fileScene + " (" + scenePathBuf_ + ")",
            LogBuffer::Level::kWarning);
        return false;
    }
    return true;
}

namespace {
    /// <summary>検索で絞り込みつつ (displayName, index) を集めてツリーにする</summary>
    /// <param name="entries">一覧（displayName を持つ要素の配列）</param>
    /// <param name="search">検索の文字列（空なら全部）</param>
    /// <returns>ツリーの根</returns>
    template <class Entries>
    AssetTreeNode BuildFilteredAssetTree(const Entries& entries, const char* search) {
        std::vector<std::pair<std::string, int>> items;
        for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
            if (search[0] != '\0' && entries[i].displayName.find(search) == std::string::npos) {
                continue;
            }
            items.emplace_back(entries[i].displayName, i);
        }
        return BuildAssetTree(items);
    }
}

void SceneEditorWindow::OnDraw() {
#ifdef _DEBUG

    // エフェクト一覧をホットリロード（ディレクトリ変更検出時のみ実行されるので軽い）
    RefreshEffectsIfChanged();
    // モデル / テクスチャ一覧も同様にホットリロード（クックしたてを再起動なしで拾う）
    RefreshModelsIfChanged();
    // シーン JSON も監視（Blender の Export を手動操作なしで反映する）
    RefreshSceneIfChanged();
    // エディタで動かしたら自動で JSON へ書き戻す（Blender 側自動同期と対で双方向）
    AutoSaveSceneIfDirty(ImGui::GetIO().DeltaTime);

    DrawScanStatus();

    ImGui::Separator();

    DrawSceneFileButtons();
    ImGui::Separator();

    // ============================================
    // ホストが登録したセクション（プレハブ一覧・ゲーム固有の配置ボタン等）
    // ============================================
    for (const auto& section : manager_->GetAssetBrowserSections()) {
        if (section.draw) {
            section.draw();
            ImGui::Separator();
        }
    }


    // 検索フィルタ
    ImGui::InputText("Search", searchBuf_, sizeof(searchBuf_));
    ImGui::Separator();

    // スナップショットを取ってロック解除
    std::vector<ModelEntry> models;
    std::vector<TextureEntry> textures;
    std::vector<AnimatedEntry> animated;
    std::vector<MaterialEntry> materials;
    std::vector<AnimEntry> anims;
    {
        std::lock_guard<std::mutex> lock(discoveredMutex_);
        models = discoveredModels_;
        textures = discoveredTextures_;
        animated = discoveredAnimated_;
        materials = discoveredMaterials_;
        anims = discoveredAnims_;
    }

    const bool searching = (searchBuf_[0] != '\0');


    DrawModelAssets(models, searching);

    DrawSpriteAssets(textures, searching);

    DrawMaterialAssets(materials, searching);

    DrawPrimitiveAssets();

    // Effect Components パレットは EffectHierarchyWindow（エンジン側）へ移設済み。

    DrawAnimationAssets(anims, searching);

    DrawAnimatedAssets(animated, searching);

    DrawEffectAssets(searching);

#endif // _DEBUG
}

#ifdef _DEBUG
void SceneEditorWindow::DrawScanStatus() {
    // ============================================
    // ヘッダー: スキャン状況
    // ============================================
    if (!scanDone_) {
        ImGui::Text("Scanning Resources ...");
    } else {
        {
            std::lock_guard<std::mutex> lock(discoveredMutex_);
            ImGui::Text("Models: %d   Textures: %d   Animated: %d",
                static_cast<int>(discoveredModels_.size()),
                static_cast<int>(discoveredTextures_.size()),
                static_cast<int>(discoveredAnimated_.size()));
        }
        // 新規追加はディレクトリ監視が自動で拾うが、同名ファイルの上書きは
        // ディレクトリの書込時刻が動かず拾えないので手動更新の口を用意する
        ImGui::SameLine();
        if (ImGui::Button("Rescan Models")) {
            ScanModelsAndTextures();
        }
    }
}

void SceneEditorWindow::DrawSceneFileButtons() {
    // ============================================
    // シーン保存 / 読込
    // ============================================
    {
        if (ImGui::InputText("Scene File", scenePathBuf_, sizeof(scenePathBuf_))) {
            sceneWatchInitialized_ = false;  // 監視対象が変わったので張り直す
        }
        if (ImGui::Button("Save Scene")) {
            if (auto* scene = manager_->GetActiveScene()) {
                scene->SaveSceneToJson(scenePathBuf_);
                MarkSceneFileSynced();          // 自分の保存で自動リロードを誘発しない
                ResetSceneContentBaseline();    // 自動保存も直後に再発火させない
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Load Scene")) {
            if (auto* scene = manager_->GetActiveScene()) {
                scene->LoadSceneFromJson(scenePathBuf_);
                MarkSceneFileSynced();
                ResetSceneContentBaseline();
            }
        }
        ImGui::Checkbox("Auto Reload", &autoReloadScene_);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("シーンファイルが書き換わったら自動で読み直す\n"
                              "（Blender 側の変更をリアルタイムに反映する用）");
        }
        ImGui::SameLine();
        ImGui::Checkbox("Auto Save", &autoSaveScene_);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("エディタで動かしたら少し待って JSON へ自動保存する\n"
                              "（Blender 側と対で双方向リアルタイム編集になる）");
        }
    }
}

void SceneEditorWindow::DrawModelAssets(const std::vector<ModelEntry>& models, bool searching) {
    // ============================================
    // Models セクション（Object3D 用 .mesh）
    // ============================================
    if (ImGui::CollapsingHeader("Models  (.mesh)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("drag onto Scene to add");
        AssetTreeNode tree = BuildFilteredAssetTree(models, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = models[i];
            ImGui::PushID(i + kModelIdOffset);

            const bool gpuReady = ModelManager::GetInstance()->IsGPUReady(entry.filename);
            const bool cpuReady = ModelManager::GetInstance()->IsCPUReady(entry.filename);
            const char* icon = gpuReady ? "[v]" : (cpuReady ? "[~]" : "[.]");
            std::string label = std::string(icon) + " " + leafName;

            ImGui::Selectable(label.c_str(), false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                ModelDropPayload payload{};
                CopyToPayload(payload.dirPath, entry.dirPath);
                CopyToPayload(payload.filename, entry.filename);
                ImGui::SetDragDropPayload(MODEL_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }, searching);
    }
}

void SceneEditorWindow::DrawSpriteAssets(const std::vector<TextureEntry>& textures, bool searching) {
    // ============================================
    // Sprites セクション（.dds）
    // ============================================
    if (ImGui::CollapsingHeader("Sprites  (.dds)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("drag onto Scene to place at cursor");
        AssetTreeNode tree = BuildFilteredAssetTree(textures, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = textures[i];
            ImGui::PushID(i + kSpriteIdOffset);

            ImGui::Selectable(leafName.c_str(), false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                SpriteDropPayload payload{};
                CopyToPayload(payload.texturePath, entry.filePath);
                ImGui::SetDragDropPayload(SPRITE_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }, searching);
    }
}

void SceneEditorWindow::DrawMaterialAssets(const std::vector<MaterialEntry>& materials, bool searching) {
    // ============================================
    // Materials セクション（.mat）
    // ============================================
    if (ImGui::CollapsingHeader("Materials  (.mat)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("drag onto Object3D/Animated Inspector to apply");
        AssetTreeNode tree = BuildFilteredAssetTree(materials, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = materials[i];
            ImGui::PushID(i + kMaterialIdOffset);

            ImGui::Selectable(leafName.c_str(), false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                MaterialDropPayload payload{};
                CopyToPayload(payload.materialPath, entry.filePath);
                ImGui::SetDragDropPayload(MATERIAL_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }, searching);
    }
}

void SceneEditorWindow::DrawPrimitiveAssets() {
    // ============================================
    // Primitives セクション（Plane / Box / Sphere / Ring / Cylinder）
    // ============================================
    if (ImGui::CollapsingHeader("Primitives", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("drag onto Scene to add");

        const int kPrimitiveCount = static_cast<int>(PrimitiveInstance::PrimitiveType::kCount);
        for (int i = 0; i < kPrimitiveCount; ++i) {
            const auto type = static_cast<PrimitiveInstance::PrimitiveType>(i);
            const char* label = PrimitiveInstance::PrimitiveTypeToString(type);

            ImGui::PushID(i + kPrimitiveIdOffset);

            ImGui::Selectable(label, false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                PrimitiveDropPayload payload{};
                payload.primitiveType = i;
                ImGui::SetDragDropPayload(PRIMITIVE_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(label);
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }
    }
}

void SceneEditorWindow::DrawAnimationAssets(const std::vector<AnimEntry>& anims, bool searching) {
    // ============================================
    // Animated セクション（.gltf / .glb / .fbx）
    // ============================================
    // ============================================
    // Animations セクション（.anim）— AnimatedObject3D Inspector へ D&D で適用
    // ============================================
    if (ImGui::CollapsingHeader("Animations  (.anim)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("drag onto AnimatedObject's Animation slot");
        if (anims.empty()) {
            ImGui::TextDisabled("(none found)");
        }
        AssetTreeNode tree = BuildFilteredAssetTree(anims, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = anims[i];
            ImGui::PushID(i + kAnimationIdOffset);
            ImGui::Selectable(leafName.c_str(), false);
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                AnimDropPayload payload{};
                CopyToPayload(payload.animPath, entry.filePath);
                ImGui::SetDragDropPayload(ANIM_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
        }, searching);
    }
}

void SceneEditorWindow::DrawAnimatedAssets(const std::vector<AnimatedEntry>& animated, bool searching) {
    if (ImGui::CollapsingHeader("Animated  (.mesh w/ skin)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("scanned across all Resources/Models/ subfolders");
        if (animated.empty()) {
            ImGui::TextDisabled("(none found)");
        }
        AssetTreeNode tree = BuildFilteredAssetTree(animated, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = animated[i];
            ImGui::PushID(i + kAnimatedIdOffset);

            ImGui::Selectable(leafName.c_str(), false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                AnimatedDropPayload payload{};
                CopyToPayload(payload.dirPath, entry.dirPath);
                CopyToPayload(payload.filename, entry.filename);
                ImGui::SetDragDropPayload(ANIMATED_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }, searching);
    }
}

void SceneEditorWindow::DrawEffectAssets(bool searching) {
    // ============================================
    // Effects（Effect Editor で保存したエフェクトの一覧。DnD でプレハブスロットへ）
    // ============================================
    if (ImGui::CollapsingHeader("Effects", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextDisabled("Resources/Json/Effects/  (saved via Effect Editor)");
        if (discoveredEffects_.empty()) {
            ImGui::TextDisabled("(none found)");
        }
        AssetTreeNode tree = BuildFilteredAssetTree(discoveredEffects_, searchBuf_);
        RenderAssetTree(tree, [&](const std::string& leafName, int i) {
            const auto& entry = discoveredEffects_[i];
            ImGui::PushID(i + kEffectIdOffset);

            ImGui::Selectable(leafName.c_str(), false);

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                EffectResDropPayload payload{};
                CopyToPayload(payload.effectName, entry.displayName);
                ImGui::SetDragDropPayload(EFFECT_RES_DROP_PAYLOAD_TYPE, &payload, sizeof(payload));
                ImGui::TextUnformatted(entry.displayName.c_str());
                ImGui::EndDragDropSource();
            }

            ImGui::PopID();
        }, searching);
    }
}
#endif // _DEBUG

} // namespace ArcanaEngine
