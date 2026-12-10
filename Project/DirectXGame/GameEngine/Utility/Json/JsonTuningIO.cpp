#include "Json/JsonTuningIO.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"

#include <filesystem>
#include <system_error>

namespace ArcanaEngine {

namespace {
	// 調整値の JSON の字下げ
	constexpr int kIndentWidth = 2;
	// 各キーの意味と単位を書く欄
	constexpr const char* kCommentKey = "_comment";
}

namespace JsonTuning {

	bool LoadFile(const std::string& path, JsonValue& out) {
		std::error_code ec;
		if (!std::filesystem::exists(path, ec)) {
			return false;
		}
		JsonParser::Result result = JsonParser::ParseFile(path);
		if (!result.success) {
			return false;
		}
		out = std::move(result.value);
		return true;
	}

	bool SaveFile(const std::string& path, const JsonValue& json) {
		const std::filesystem::path filePath(path);
		if (filePath.has_parent_path()) {
			std::error_code ec;
			std::filesystem::create_directories(filePath.parent_path(), ec);
		}
		// 書く値に説明が無ければ、今のファイルの説明（_comment）を引き継ぐ（保存で説明が消えないように）
		if (json.IsObject() && !json.Contains(kCommentKey)) {
			JsonValue old;
			if (LoadFile(path, old)) {
				const JsonValue& oldRoot = old;
				if (oldRoot[kCommentKey].IsString()) {
					JsonValue withComment = JsonValue::MakeObject();
					withComment[kCommentKey] = oldRoot[kCommentKey];
					for (const auto& [key, value] : json.AsObject()) {
						withComment[key] = value;
					}
					return JsonWriter::WriteFile(path, withComment, { true, kIndentWidth });
				}
			}
		}
		return JsonWriter::WriteFile(path, json, { true, kIndentWidth });
	}

	void ReadFloat(const JsonValue& node, const char* key, float& value) {
		value = static_cast<float>(node[key].AsDouble(static_cast<double>(value)));
	}

	void ReadInt(const JsonValue& node, const char* key, int& value) {
		value = static_cast<int>(node[key].AsDouble(static_cast<double>(value)));
	}

	void ReadBool(const JsonValue& node, const char* key, bool& value) {
		value = node[key].AsBool(value);
	}

	void ReadString(const JsonValue& node, const char* key, std::string& value) {
		const JsonValue& v = node[key];
		if (v.IsString()) {
			value = v.AsString();
		}
	}

	float GetFloat(const JsonValue& node, const char* key, float fallback) {
		return static_cast<float>(node[key].AsDouble(static_cast<double>(fallback)));
	}

	void WriteFloat(JsonValue& node, const char* key, float value) {
		node[key] = JsonValue(static_cast<double>(value));
	}

	void WriteInt(JsonValue& node, const char* key, int value) {
		node[key] = JsonValue(value);
	}

} // namespace JsonTuning

} // namespace ArcanaEngine
