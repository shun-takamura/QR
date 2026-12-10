#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "Prefab.h"

namespace ArcanaEngine {
class IImGuiEditable;
} // namespace ArcanaEngine

/// <summary>
/// Resources/Json/Prefabs/ 配下の .json プリファブをロード・キャッシュする（シングルトン）。
/// SceneEditor から Rescan() を呼んで一覧を取り直す。
/// シングルトンにする理由：プレハブの定義（JSON）を一度だけ読み、全てのシーンで共有するため。
/// </summary>
class PrefabManager {
public:
	/// <summary>唯一のインスタンスを取得する</summary>
	/// <returns>インスタンス</returns>
	static PrefabManager* GetInstance();

	/// <summary>
	/// Resources/Json/Prefabs/ をスキャンして全プリファブを読み込み直す
	/// </summary>
	void Rescan();

	/// <summary>
	/// 名前でプリファブを取得
	/// </summary>
	/// <param name="name">プリファブ名</param>
	/// <returns>プリファブ。存在しなければ nullptr</returns>
	const PrefabDef* Find(const std::string& name) const;

	/// <summary>
	/// 名前でプリファブを取得（書き換え用。ImGui でその場の調整をする時だけ使う）
	/// </summary>
	/// <param name="name">プリファブ名</param>
	/// <returns>プリファブ。存在しなければ nullptr</returns>
	PrefabDef* FindMutable(const std::string& name);

	/// <summary>
	/// プリファブの .json の "look" だけを書き換える（他の項目はファイルのまま残す）
	/// </summary>
	/// <param name="name">プリファブ名（拡張子なし）</param>
	/// <param name="look">書く質感</param>
	/// <returns>書けたら true</returns>
	static bool SaveLook(const std::string& name, const PrefabLook& look);

	/// <summary>
	/// 質感をモデルの実体に当てる（Object3D / Animated。それ以外は何もしない）。
	/// 色は colorScale（敵の .mat の色はどれも白なので、そのまま倍率になる）。アルファは今の値を残す
	/// </summary>
	/// <param name="e">当てる実体</param>
	/// <param name="look">質感</param>
	static void ApplyLook(ArcanaEngine::IImGuiEditable* e, const PrefabLook& look);

	/// <summary>
	/// 全プリファブのリスト
	/// </summary>
	/// <returns>読み込んだプリファブの一覧</returns>
	const std::vector<PrefabDef>& GetAll() const { return prefabs_; }

	/// <summary>
	/// プリファブを JSON にシリアライズしてファイル保存（Inspector の "Save as Prefab" 用）。
	/// </summary>
	/// <param name="def">保存するプリファブ</param>
	/// <param name="filePath">保存先のファイルパス</param>
	/// <returns>保存できたら true</returns>
	static bool Save(const PrefabDef& def, const std::string& filePath);

	/// <summary>
	/// 名前を指定してプリファブの .json ファイルを削除する。
	/// 呼び出し側で Rescan() して一覧を更新すること。
	/// </summary>
	/// <param name="name">プリファブ名（拡張子なし）</param>
	/// <returns>消せたら true。ファイルが無い・消せなければ false</returns>
	static bool Delete(const std::string& name);

	/// <summary>
	/// プリファブ保存先ディレクトリ
	/// </summary>
	/// <returns>"Resources/Json/Prefabs"</returns>
	static const char* GetPrefabDir();

private:
	PrefabManager() = default;
	~PrefabManager() = default;
	PrefabManager(const PrefabManager&) = delete;
	PrefabManager& operator=(const PrefabManager&) = delete;

	/// <summary>プリファブの .json を 1 つ読んで PrefabDef にする</summary>
	/// <param name="filePath">読むファイルパス</param>
	/// <param name="out">読んだ結果の書き込み先</param>
	/// <returns>読めたら true。パースに失敗したら false</returns>
	bool LoadFile(const std::string& filePath, PrefabDef& out) const;

	std::vector<PrefabDef> prefabs_;
};
