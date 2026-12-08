#pragma once

#include <cstddef>
#include <iterator>
#include <string_view>

/// <summary>
/// シーン上のエンティティを分類するタグ。
/// 用途：当たり判定の有効/無効マトリクス、Inspector の出し分け、
///       Hierarchy のグルーピング、シーンJSONのフィルタなど。
/// </summary>
enum class EntityTag : int {
	None = 0,
	Player,            // 自機
	PlayerBullet,      // 自機の弾（飛び道具のヒット判定）
	PlayerMelee,       // 自機の近接攻撃（コリジョン＋ダメージのみ）
	Enemy,             // 敵全般
	EnemyAttack,       // 敵の攻撃（弾・突進・ボスの攻撃判定等）
	Boss,              // ボス（AI/HPバー扱いを Enemy と分離したい）
	Terrain,           // 地形・建物
	Skybox,            // 天球
	RailControlPoint,  // スプライン制御点（内部用、廃止予定。Spline系タグに置換中）
	SpawnPoint,        // 敵スポーン位置マーカー
	CameraPoint,       // カメラパスのキーフレーム
	FX,                // エフェクト発生源（パーティクル等）

	// ----- スプライン経路（役割ごとに分けて混在を防ぐ）-----
	PlayerRailSpline,    // プレイヤー機（およびレールカメラ）の走行レール
	EnemyPathSpline,     // 敵の移動経路
	FloatingPathSpline,  // 装飾オブジェクトの浮遊経路
	CameraPathSpline,    // カメラだけの独立経路（レールと分離したい時）
	CameraLookAtSpline,  // カメラの注視点用経路。CameraPathSpline と同じ t を共有して target を決める

	EnemyGuard,          // 敵の外殻（Rusher の頭骨。27 番 §5）。自機の弾・近接だけが当たり、ダメージは入らず弾かれる

	Count
};

/// <summary>タグ 1 つ分のデータ（保存・表示用の名前と、Hierarchy の見出しの色）</summary>
struct EntityTagInfo {
	const char* name; // 保存・表示用の名前
	float r;          // 色の赤 (0-1)
	float g;          // 色の緑 (0-1)
	float b;          // 色の青 (0-1)
};

// タグのデータ表（添字 = EntityTag の値）。タグを足したらここに 1 行足す
inline constexpr EntityTagInfo kEntityTagInfos[] = {
	{ "None",               0.75f, 0.75f, 0.75f }, // 灰
	{ "Player",             0.40f, 0.85f, 1.00f }, // 水色
	{ "PlayerBullet",       0.55f, 0.85f, 1.00f },
	{ "PlayerMelee",        0.65f, 0.80f, 1.00f },
	{ "Enemy",              1.00f, 0.55f, 0.45f }, // 赤
	{ "EnemyAttack",        1.00f, 0.70f, 0.55f },
	{ "Boss",               1.00f, 0.30f, 0.30f }, // 濃い赤
	{ "Terrain",            0.70f, 0.65f, 0.45f }, // 茶
	{ "Skybox",             0.55f, 0.55f, 0.85f },
	{ "RailControlPoint",   1.00f, 0.90f, 0.40f }, // 黄
	{ "SpawnPoint",         0.90f, 0.50f, 0.90f }, // 紫
	{ "CameraPoint",        0.60f, 1.00f, 0.60f }, // 緑
	{ "FX",                 1.00f, 0.80f, 1.00f },
	{ "PlayerRailSpline",   0.30f, 0.85f, 1.00f }, // 水色
	{ "EnemyPathSpline",    1.00f, 0.45f, 0.45f }, // 赤
	{ "FloatingPathSpline", 0.70f, 1.00f, 0.70f }, // 黄緑
	{ "CameraPathSpline",   1.00f, 1.00f, 0.40f }, // 黄
	{ "CameraLookAtSpline", 1.00f, 0.55f, 0.10f }, // 橙（カメラパスと並走する注視点用）
	{ "EnemyGuard",         0.85f, 0.75f, 0.55f }, // くすんだ金（弾く外殻）
};
static_assert(std::size(kEntityTagInfos) == static_cast<std::size_t>(EntityTag::Count), "kEntityTagInfos が EntityTag と合っていない");

/// <summary>タグのデータを取得する</summary>
/// <param name="t">タグ</param>
/// <returns>タグのデータ。範囲外なら None のデータ</returns>
inline const EntityTagInfo& GetTagInfo(EntityTag t) {
	const std::size_t index = static_cast<std::size_t>(t);
	if (index < std::size(kEntityTagInfos)) {
		return kEntityTagInfos[index];
	}
	return kEntityTagInfos[static_cast<std::size_t>(EntityTag::None)];
}

/// <summary>タグを保存・表示用の名前にする</summary>
/// <param name="t">タグ</param>
/// <returns>タグ名。範囲外なら空文字列</returns>
inline std::string_view GetTagName(EntityTag t) {
	if (static_cast<std::size_t>(t) >= std::size(kEntityTagInfos)) {
		return "";
	}
	return GetTagInfo(t).name;
}

/// <summary>名前からタグを引く（GetTagName の逆）</summary>
/// <param name="name">タグ名</param>
/// <returns>タグ。当たらなければ EntityTag::None</returns>
inline EntityTag TagFromName(std::string_view name) {
	for (std::size_t i = 0; i < std::size(kEntityTagInfos); ++i) {
		if (name == kEntityTagInfos[i].name) {
			return static_cast<EntityTag>(i);
		}
	}
	return EntityTag::None;
}

/// <summary>
/// Hierarchy のグループ見出しなどに使うタグの色を求める (RGBA 0-1)
/// </summary>
/// <param name="t">タグ</param>
/// <param name="r">赤（出力）</param>
/// <param name="g">緑（出力）</param>
/// <param name="b">青（出力）</param>
/// <param name="a">不透明度（出力。常に 1）</param>
inline void GetTagColor(EntityTag t, float& r, float& g, float& b, float& a) {
	const EntityTagInfo& info = GetTagInfo(t);
	r = info.r;
	g = info.g;
	b = info.b;
	a = 1.0f;
}
