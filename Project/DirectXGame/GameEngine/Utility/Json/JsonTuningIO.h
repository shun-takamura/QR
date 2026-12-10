#pragma once
#include "Json/JsonValue.h"
#include "Json/JsonVector.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ArcanaEngine {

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
		/// <summary>キーの値（数値の配列）を float の配列として読む（足りない要素・数値でない要素は今の値のまま）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		template <size_t N>
		void operator()(const char* key, float (&v)[N]) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			for (size_t i = 0; i < array.Size() && i < N; ++i) {
				v[i] = static_cast<float>(array[i].AsDouble(v[i]));
			}
		}
		/// <summary>キーの値（数値の配列）を float の配列として読む（足りない要素・数値でない要素は今の値のまま）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		template <size_t N>
		void operator()(const char* key, std::array<float, N>& v) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			for (size_t i = 0; i < array.Size() && i < N; ++i) {
				v[i] = static_cast<float>(array[i].AsDouble(v[i]));
			}
		}
		/// <summary>キーの値（文字列の配列）を文字列の配列として読む（足りない要素・文字列でない要素は今の値のまま）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		template <size_t N>
		void operator()(const char* key, std::string (&v)[N]) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			for (size_t i = 0; i < array.Size() && i < N; ++i) {
				v[i] = array[i].AsString(v[i]);
			}
		}
		/// <summary>キーの値（文字列の配列）を文字列の配列として読む（足りない要素・文字列でない要素は今の値のまま）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		template <size_t N>
		void operator()(const char* key, std::array<std::string, N>& v) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			for (size_t i = 0; i < array.Size() && i < N; ++i) {
				v[i] = array[i].AsString(v[i]);
			}
		}
		/// <summary>キーの値（文字列の配列）を文字列の一覧として読み直す（配列でなければ今のまま。文字列でない要素は空文字）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		void operator()(const char* key, std::vector<std::string>& v) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			v.clear();
			for (size_t i = 0; i < array.Size(); ++i) {
				v.push_back(array[i].AsString(std::string()));
			}
		}
		/// <summary>キーの欄（オブジェクト）を、同じ Visit の書き方で読む（オブジェクトでなければ何もしない）</summary>
		/// <param name="key">キー</param>
		/// <param name="visit">欄の Visit（Reader を受け取る）</param>
		template <class Visit>
		void Section(const char* key, Visit&& visit) const {
			const JsonValue& section = json_[key];
			if (section.IsObject()) {
				visit(Reader(section));
			}
		}
		/// <summary>キーの欄を、自分で調整値を読む部品（LoadTuning(const JsonValue&) を持つ）に読ませる</summary>
		/// <param name="key">キー</param>
		/// <param name="part">部品</param>
		template <class T>
		void Part(const char* key, T& part) const {
			part.LoadTuning(json_[key]);
		}
		/// <summary>キーの値（名前の文字列）を列挙の値として読む（names の添字＝列挙の値。知らない名前・無い時は今の値のまま）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">読み込み先</param>
		/// <param name="names">列挙の値の順の名前</param>
		template <class E, size_t N>
		void Enum(const char* key, E& v, const char* const (&names)[N]) const {
			const JsonValue& value = json_[key];
			if (!value.IsString()) {
				return;
			}
			const std::string& name = value.AsString();
			for (size_t i = 0; i < N; ++i) {
				if (name == names[i]) {
					v = static_cast<E>(i);
					return;
				}
			}
		}
		/// <summary>キーの配列の先頭 count 個のオブジェクトを、同じ Visit の書き方で読む（オブジェクトでない要素は飛ばす）</summary>
		/// <param name="key">キー</param>
		/// <param name="count">読む要素の数</param>
		/// <param name="visit">要素の Visit（添字と Reader を受け取る）</param>
		template <class Visit>
		void Elements(const char* key, size_t count, Visit&& visit) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			for (size_t i = 0; i < count; ++i) {
				const JsonValue& element = array[i];
				if (element.IsObject()) {
					visit(i, Reader(element));
				}
			}
		}
		/// <summary>キーの配列のオブジェクトを 1 つずつ要素にして list を作り直す（配列でなければ今のまま。オブジェクトでない要素は飛ばす）</summary>
		/// <param name="key">キー</param>
		/// <param name="list">読み込み先</param>
		/// <param name="visit">要素の Visit（要素と Reader を受け取る）</param>
		template <class T, class Visit>
		void List(const char* key, std::vector<T>& list, Visit&& visit) const {
			const JsonValue& array = json_[key];
			if (!array.IsArray()) {
				return;
			}
			list.clear();
			for (size_t i = 0; i < array.Size(); ++i) {
				const JsonValue& element = array[i];
				if (!element.IsObject()) {
					continue;
				}
				T item{};
				visit(item, Reader(element));
				list.push_back(std::move(item));
			}
		}
		/// <summary>ある時だけ書く欄かを返す。読む時はいつも読むので常に true</summary>
		/// <param name="writeCondition">書く時の条件</param>
		/// <returns>常に true</returns>
		bool IncludeIf(bool writeCondition) const {
			(void)writeCondition;
			return true;
		}
		/// <summary>読み込み元の JSON（部品の LoadTuning など、Visit で書けない欄に渡す）</summary>
		/// <returns>読み込み元の JSON</returns>
		const JsonValue& Json() const { return json_; }

		// Visit の中で読みと書きを分ける時の目印（if constexpr (Visitor::kIsReader)）
		static constexpr bool kIsReader = true;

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
		void operator()(const char* key, float v) const { json_[key] = JsonValue(static_cast<double>(v)); }
		/// <summary>int の値をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, int v) const { json_[key] = JsonValue(static_cast<int64_t>(v)); }
		/// <summary>bool の値をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, bool v) const { json_[key] = JsonValue(v); }
		/// <summary>文字列をキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const std::string& v) const { json_[key] = JsonValue(v); }
		/// <summary>Vector2 を [x, y] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, Vector2 v) const { json_[key] = MakeVector2(v); }
		/// <summary>Vector3 を [x, y, z] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const Vector3& v) const { json_[key] = MakeVector3(v); }
		/// <summary>Vector4 を [x, y, z, w] にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const Vector4& v) const { json_[key] = MakeVector4(v); }
		/// <summary>float の配列を数値の配列にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		template <size_t N>
		void operator()(const char* key, const float (&v)[N]) const {
			JsonValue array = JsonValue::MakeArray();
			for (size_t i = 0; i < N; ++i) {
				array.Push(JsonValue(static_cast<double>(v[i])));
			}
			json_[key] = std::move(array);
		}
		/// <summary>float の配列を数値の配列にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		template <size_t N>
		void operator()(const char* key, const std::array<float, N>& v) const {
			JsonValue array = JsonValue::MakeArray();
			for (const float value : v) {
				array.Push(JsonValue(static_cast<double>(value)));
			}
			json_[key] = std::move(array);
		}
		/// <summary>文字列の配列を文字列の配列にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		template <size_t N>
		void operator()(const char* key, const std::string (&v)[N]) const {
			JsonValue array = JsonValue::MakeArray();
			for (size_t i = 0; i < N; ++i) {
				array.Push(JsonValue(v[i]));
			}
			json_[key] = std::move(array);
		}
		/// <summary>文字列の配列を文字列の配列にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		template <size_t N>
		void operator()(const char* key, const std::array<std::string, N>& v) const {
			JsonValue array = JsonValue::MakeArray();
			for (const std::string& value : v) {
				array.Push(JsonValue(value));
			}
			json_[key] = std::move(array);
		}
		/// <summary>文字列の一覧を文字列の配列にしてキーへ書く</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		void operator()(const char* key, const std::vector<std::string>& v) const {
			JsonValue array = JsonValue::MakeArray();
			for (const std::string& value : v) {
				array.Push(JsonValue(value));
			}
			json_[key] = std::move(array);
		}
		/// <summary>キーの欄（オブジェクト）を、同じ Visit の書き方で書く（欄は作り直す）</summary>
		/// <param name="key">キー</param>
		/// <param name="visit">欄の Visit（Writer を受け取る）</param>
		template <class Visit>
		void Section(const char* key, Visit&& visit) const {
			JsonValue section = JsonValue::MakeObject();
			visit(Writer(section));
			json_[key] = std::move(section);
		}
		/// <summary>キーの欄へ、自分で調整値を書く部品（SaveTuning(JsonValue&) const を持つ）に書かせる</summary>
		/// <param name="key">キー</param>
		/// <param name="part">部品（const でも可）</param>
		template <class T>
		void Part(const char* key, T& part) const {
			part.SaveTuning(json_[key]);
		}
		/// <summary>列挙の値を名前の文字列にしてキーへ書く（names の添字＝列挙の値）</summary>
		/// <param name="key">キー</param>
		/// <param name="v">書く値</param>
		/// <param name="names">列挙の値の順の名前</param>
		template <class E, size_t N>
		void Enum(const char* key, const E& v, const char* const (&names)[N]) const {
			json_[key] = JsonValue(std::string(names[static_cast<size_t>(v)]));
		}
		/// <summary>count 個のオブジェクトの配列を、同じ Visit の書き方で書く</summary>
		/// <param name="key">キー</param>
		/// <param name="count">書く要素の数</param>
		/// <param name="visit">要素の Visit（添字と Writer を受け取る）</param>
		template <class Visit>
		void Elements(const char* key, size_t count, Visit&& visit) const {
			JsonValue array = JsonValue::MakeArray();
			for (size_t i = 0; i < count; ++i) {
				JsonValue element = JsonValue::MakeObject();
				visit(i, Writer(element));
				array.Push(std::move(element));
			}
			json_[key] = std::move(array);
		}
		/// <summary>list の要素を 1 つずつオブジェクトにした配列を書く</summary>
		/// <param name="key">キー</param>
		/// <param name="list">書く値</param>
		/// <param name="visit">要素の Visit（要素と Writer を受け取る）</param>
		template <class T, class Visit>
		void List(const char* key, const std::vector<T>& list, Visit&& visit) const {
			JsonValue array = JsonValue::MakeArray();
			for (const T& item : list) {
				JsonValue element = JsonValue::MakeObject();
				visit(item, Writer(element));
				array.Push(std::move(element));
			}
			json_[key] = std::move(array);
		}
		/// <summary>ある時だけ書く欄かを返す</summary>
		/// <param name="writeCondition">書く時の条件</param>
		/// <returns>writeCondition</returns>
		bool IncludeIf(bool writeCondition) const { return writeCondition; }
		/// <summary>書き込み先の JSON（部品の SaveTuning など、Visit で書けない欄に渡す）</summary>
		/// <returns>書き込み先の JSON</returns>
		JsonValue& Json() const { return json_; }

		// Visit の中で読みと書きを分ける時の目印（if constexpr (Visitor::kIsReader)）
		static constexpr bool kIsReader = false;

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

} // namespace ArcanaEngine
