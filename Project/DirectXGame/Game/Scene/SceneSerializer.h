#pragma once

#include <string>
#include <vector>

#include "Vector2.h"
#include "Vector3.h"
#include "Components/EntityTag.h"

/// <summary>
/// シーン JSON の 1 エントリを表すただの記述子。
/// Object3DInstance などの実体とは無関係で、どのシーンにも属さない。
/// </summary>
struct SceneEntityDesc {
	enum class Kind {
		kObject3D,          // 静的モデル（dir + file）
		kAnimatedObject3D,  // スキンモデル（dir + file）
		kPrimitive,         // プリミティブ（primitiveType + texture）
		kSprite,            // 2D スプライト（texture + spritePos）
		kSpline,            // 制御点列（points）
		kPrefab,            // プレハブ由来（prefabName）。HP/弾等はプレハブ定義から復元する
	};

	Kind        kind = Kind::kObject3D;
	std::string name;
	EntityTag   tag = EntityTag::kNone;

	// 区間ごとに裏で読む物のグループ名（11 番 §3.0。例 "LowAltitude"）。空 = シーン開始時に作る
	std::string streamGroup;

	// Object3D / AnimatedObject3D
	std::string dir;
	std::string file;

	// Prefab
	std::string prefabName;

	// 3D 共通のトランスフォーム
	ArcanaEngine::Vector3 scale{ 1.0f, 1.0f, 1.0f };
	ArcanaEngine::Vector3 rotate{};
	ArcanaEngine::Vector3 translate{};

	// Primitive
	int         primitiveType = 0;
	std::string texture;

	// Sprite
	ArcanaEngine::Vector2 spritePos{};

	// Spline
	std::vector<ArcanaEngine::Vector3> points;
};

/// <summary>シーン 1 枚分の記述。</summary>
struct SceneData {
	std::string sceneName;                  // JSON の "scene" フィールド
	std::vector<SceneEntityDesc> entities;  // JSON の "objects" 配列
};

/// <summary>
/// シーン JSON の読み書き **だけ** を受け持つ。
///
/// シーンやエンティティを一切知らないので、
///   ・ゲームを起動せずに単体で試せる
///   ・JSON の形（キー名・型・新エントリ種別）の変更がこのファイルだけで閉じる
/// のが狙い。Blender 連携でシーン JSON の形は今後も増えるため、
/// 「形を知っている場所」を 1 箇所に閉じ込めておく。
///
/// 実体との対応付け（コンテナからの収集 / コンテナへの復元）は GameScene 側が持つ。
/// </summary>
namespace SceneSerializer {

	/// <summary>SceneData を JSON ファイルへ書き出す（親フォルダが無ければ作る）</summary>
	/// <param name="filePath">書き出す JSON ファイルのパス</param>
	/// <param name="data">書き出すシーンの記述</param>
	/// <returns>書けたら true、失敗時 false</returns>
	bool WriteFile(const std::string& filePath, const SceneData& data);

	/// <summary>SceneData を JSON 文字列にする（ファイルには書かない）。差分検出のハッシュ源に使う。</summary>
	/// <param name="data">文字列にするシーンの記述</param>
	/// <returns>WriteFile と同じ形の JSON 文字列</returns>
	std::string ToString(const SceneData& data);

	/// <summary>
	/// JSON ファイルを SceneData へ読み込む（未知の種別のエントリは読み飛ばす）。
	/// **パースに失敗しても呼び出し側のシーンは壊さない**のが約束（先に読み切ってから差し替える）。
	/// </summary>
	/// <param name="filePath">読む JSON ファイルのパス</param>
	/// <param name="out">読んだ結果の書き込み先（失敗時は変更しない）</param>
	/// <param name="errorMessage">失敗時にパースのエラー文を入れる先（nullptr なら入れない）</param>
	/// <returns>読めたら true、失敗時 false</returns>
	bool ReadFile(const std::string& filePath, SceneData& out, std::string* errorMessage = nullptr);

}  // namespace SceneSerializer
