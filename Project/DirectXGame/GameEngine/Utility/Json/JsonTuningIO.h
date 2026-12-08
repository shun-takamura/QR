#pragma once
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"

#include <cstdint>
#include <string>

// 調整値の JSON（Resources/Json/Tuning/ など）を読み書きする共通の関数。
// 読み込みは「キーが無い・型が違う時は今の値（コードの既定値）のまま」にそろえ、エラーにしない。
// 書き出しはフォルダが無ければ作り、字下げ 2 の pretty で書く。
//
// キーと変数の一覧は Visit として 1 か所だけに書き、同じ一覧を Reader（JSON → 変数）と
// Writer（変数 → JSON）の両方に通す。読みと書きでキーがずれない。
//   template <class Self, class Visitor>
//   static void VisitTuning(Self& self, const Visitor& v) { v("speed", self.speed_); ... }
//   読む：VisitTuning(*this, JsonTuning::Reader(json));  書く：VisitTuning(*this, JsonTuning::Writer(json));

namespace JsonTuning {

	/// <summary>Visit に通して JSON から変数へ読む役（無いキー・型が違うキーは今の値のまま）</summary>
	class Reader {
	public:
		/// <summary>読み込み元の JSON を受け取る</summary>
		/// <param name="json">読み込み元の JSON オブジェクト（Reader より長く生きること）</param>
		explicit Reader(const JsonValue& json) : json_(json) {}
		/// <summary>キーの値を float として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, float& v) const { v = static_cast<float>(json_[key].AsDouble(static_cast<double>(v))); }
		/// <summary>キーの値を int として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, int& v) const { v = static_cast<int>(json_[key].AsInt(v)); }
		/// <summary>キーの値を bool として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, bool& v) const { v = json_[key].AsBool(v); }
		/// <summary>キーの値を文字列として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, std::string& v) const {
			if (json_[key].IsString()) {
				v = json_[key].AsString();
			}
		}
		/// <summary>キーの値（[x, y]）を Vector2 として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, Vector2& v) const { v = ReadVector2(json_[key], v); }
		/// <summary>キーの値（[x, y, z]）を Vector3 として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, Vector3& v) const { v = ReadVector3(json_[key], v); }
		/// <summary>キーの値（[x, y, z, w]）を Vector4 として読む</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, Vector4& v) const { v = ReadVector4(json_[key], v); }

	private:
		const JsonValue& json_;
	};

	/// <summary>Visit に通して変数を JSON へ書く役</summary>
	class Writer {
	public:
		/// <summary>書き込み先の JSON を受け取る</summary>
		/// <param name="json">書き込み先の JSON（Writer より長く生きること。オブジェクトでなければオブジェクトになる）</param>
		explicit Writer(JsonValue& json) : json_(json) {}
		/// <summary>float の値をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const float& v) const { json_[key] = JsonValue(static_cast<double>(v)); }
		/// <summary>int の値をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const int& v) const { json_[key] = JsonValue(static_cast<int64_t>(v)); }
		/// <summary>bool の値をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const bool& v) const { json_[key] = JsonValue(v); }
		/// <summary>文字列をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const std::string& v) const { json_[key] = JsonValue(v); }
		/// <summary>Vector2 を [x, y] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const Vector2& v) const { json_[key] = MakeVector2(v); }
		/// <summary>Vector3 を [x, y, z] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const Vector3& v) const { json_[key] = MakeVector3(v); }
		/// <summary>Vector4 を [x, y, z, w] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const Vector4& v) const { json_[key] = MakeVector4(v); }

	private:
		JsonValue& json_;
	};

	/// <summary>Settings（Visit を持つ構造体）を JSON から読む（オブジェクトでなければ何もしない）</summary>
	/// <param name="json">読み込み元の JSON オブジェクト</param>
	/// <param name="settings">読み込み先</param>
	template <class Settings>
	void Load(const JsonValue& json, Settings& settings) {
		if (!json.IsObject()) {
			return;
		}
		Reader reader(json);
		settings.Visit(reader);
	}

	/// <summary>Settings（Visit を持つ構造体）を JSON のオブジェクトにして返す</summary>
	/// <param name="settings">書き出す値</param>
	/// <returns>キーと値を並べた JSON オブジェクト</returns>
	template <class Settings>
	JsonValue Save(const Settings& settings) {
		JsonValue json = JsonValue::MakeObject();
		Writer writer(json);
		// Visit は書き換え用の参照を渡すので、写しに通す
		Settings copy = settings;
		copy.Visit(writer);
		return json;
	}

	/// <summary>JSON ファイルを読む（ファイルが無い・読めない時は false で out はそのまま）</summary>
	/// <param name="path">読むファイルのパス（フルパスの文字列で書く）</param>
	/// <param name="out">読み込み先</param>
	/// <returns>読めたら true</returns>
	bool LoadFile(const std::string& path, JsonValue& out);

	/// <summary>JSON ファイルへ書く（親フォルダが無ければ作る。字下げ 2 の pretty。
	/// 書く値に "_comment" が無く、今のファイルにあれば先頭に引き継ぐ）</summary>
	/// <param name="path">書くファイルのパス</param>
	/// <param name="json">書く値</param>
	/// <returns>書けたら true</returns>
	bool SaveFile(const std::string& path, const JsonValue& json);

	/// <summary>数値のキーを float で読む（無ければそのまま）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="value">読み込み先</param>
	void ReadFloat(const JsonValue& node, const char* key, float& value);

	/// <summary>数値のキーを int で読む（小数は切り捨て。無ければそのまま）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="value">読み込み先</param>
	void ReadInt(const JsonValue& node, const char* key, int& value);

	/// <summary>真偽のキーを読む（無ければそのまま）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="value">読み込み先</param>
	void ReadBool(const JsonValue& node, const char* key, bool& value);

	/// <summary>文字列のキーを読む（無ければそのまま）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="value">読み込み先</param>
	void ReadString(const JsonValue& node, const char* key, std::string& value);

	/// <summary>数値のキーを float で返す（無い・数値でない時は fallback）</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="fallback">無い時の値</param>
	/// <returns>読んだ値</returns>
	float GetFloat(const JsonValue& node, const char* key, float fallback);

	/// <summary>float をキーへ数値として書く</summary>
	/// <param name="node">書き込み先の JSON オブジェクト</param>
	/// <param name="key">キー</param>
	/// <param name="value">書く値</param>
	void WriteFloat(JsonValue& node, const char* key, float value);

	/// <summary>int をキーへ数値として書く</summary>
	/// <param name="node">書き込み先の JSON オブジェクト</param>
	/// <param name="key">キー</param>
	/// <param name="value">書く値</param>
	void WriteInt(JsonValue& node, const char* key, int value);

} // namespace JsonTuning
