#pragma once
#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"

#include <string>
#include <utility>
#include <vector>

// 装備の一覧（MainWeapon.json / Shield.json など）を読み書きする共通の流れ。
// ファイルは { "_comment", "default": 既定の id, <listKey>: [ { "id", "displayName", ... }, ... ] } の形。
// 1 つ分のキーと変数の一覧（visitDef）は各カタログが JsonTuning::Reader / Writer に通す形で持つ。
namespace CatalogFile {

	/// <summary>一覧を読む（id が無い要素は飛ばす。表示名が無ければ id。既定の id が一覧に無ければ先頭）</summary>
	/// <param name="path">読むファイルのパス</param>
	/// <param name="listKey">一覧の配列のキー</param>
	/// <param name="defs">読み込み先（読めた時だけ作り直す）</param>
	/// <param name="defaultId">既定の id の読み込み先</param>
	/// <param name="visitDef">1 つ分の Visit（Def と Reader を受け取る）</param>
	/// <returns>ファイルと一覧の配列があれば true</returns>
	template <class Def, class VisitDef>
	bool Load(const std::string& path, const char* listKey, std::vector<Def>& defs, std::string& defaultId, VisitDef&& visitDef) {
		ArcanaEngine::JsonValue root;
		if (!ArcanaEngine::JsonTuning::LoadFile(path, root)) {
			return false;
		}
		const ArcanaEngine::JsonValue& list = root[listKey];
		if (!list.IsArray()) {
			return false;
		}

		std::vector<Def> loaded;
		for (size_t i = 0; i < list.Size(); ++i) {
			const ArcanaEngine::JsonValue& node = list[i];
			if (!node.IsObject()) {
				continue;
			}
			Def def;
			visitDef(def, ArcanaEngine::JsonTuning::Reader(node));
			if (def.id.empty()) {
				continue;
			}
			// 表示名が無ければ id を出す
			if (!node["displayName"].IsString()) {
				def.displayName = def.id;
			}
			loaded.push_back(std::move(def));
		}
		defs = std::move(loaded);

		defaultId = root["default"].AsString(std::string());
		bool found = false;
		for (const Def& def : defs) {
			if (def.id == defaultId) {
				found = true;
				break;
			}
		}
		if (!found) {
			defaultId = defs.empty() ? std::string() : defs.front().id;
		}
		return true;
	}

	/// <summary>一覧を書く</summary>
	/// <param name="path">書くファイルのパス</param>
	/// <param name="comment">先頭の "_comment"</param>
	/// <param name="listKey">一覧の配列のキー</param>
	/// <param name="defs">書く一覧</param>
	/// <param name="defaultId">既定の id</param>
	/// <param name="visitDef">1 つ分の Visit（const Def と Writer を受け取る）</param>
	/// <returns>書けたら true</returns>
	template <class Def, class VisitDef>
	bool Save(const std::string& path, const char* comment, const char* listKey, const std::vector<Def>& defs,
		const std::string& defaultId, VisitDef&& visitDef) {
		ArcanaEngine::JsonValue root = ArcanaEngine::JsonValue::MakeObject();
		root["_comment"] = ArcanaEngine::JsonValue(std::string(comment));
		root["default"] = ArcanaEngine::JsonValue(defaultId);
		ArcanaEngine::JsonTuning::Writer(root).List(listKey, defs, visitDef);
		return ArcanaEngine::JsonTuning::SaveFile(path, root);
	}

} // namespace CatalogFile
