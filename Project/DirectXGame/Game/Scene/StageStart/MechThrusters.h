#pragma once
#include "Vector3.h"
#include <array>
#include <cstdint>
#include <string>

namespace ArcanaEngine {
class AnimatedObject3DInstance;
class JsonValue;
} // namespace ArcanaEngine

/// <summary>
/// 自機の 4 基のスラスターの噴射（16_StageStart.md §3.2、F5）。2026-10-19 ユーザー決定：
///   背中 2 基・ふくらはぎ 2 基（翼は機械ではないので付けない）。エフェクトは大・中・小の 3 つ
///   （Resources/Json/Effects/Thruster_S / M / L.json。動きを確かめてから EffectEditor でユーザーが直す）。
///   射出の SPACE では出力に合わせて小 → 中 → 大。
///   移動はポイント制（2026-10-19 ユーザー：斜めの入力を組み合わせるため）：ニュートラルは全基 1（中）、
///   W は背中 2 基 +1、S は全基 −1、A は右 2 基 +1・左 2 基 −1、D は左 2 基 +1・右 2 基 −1、0（小）〜 2（大）でクランプ。
/// 各基は機体のボーンの位置＋ずらし（ワールドの向き・m。機体は +Z を向いて回さない）に置き、噴く向きはオイラー角（度）で持つ。
/// エフェクトのローカルは噴き出し口が原点・噴射が -Y。大きさが変わったら今のを止めて別のを再生する。
/// 調整値は StagePlay.json の "stageStart" → "thrusters"。
/// ゲーム中の自機（大きさ 1・向きが変わる）も同じ部品を使う（StagePlay.json の "playerThrusters"、エフェクトは PlayerThruster_S/M/L）。
/// そのときは followBody で、ずらしと噴く向きを機体の回転（GetRotate）で回す。
/// </summary>
class MechThrusters {
public:
	enum class Size { kOff, kSmall, kMedium, kLarge };
	// Size の数（Off を含む）
	static constexpr std::size_t kSizeCount = static_cast<std::size_t>(Size::kLarge) + 1;
	enum Index { kBackLeft, kBackRight, kCalfLeft, kCalfRight, kCount };
	using Sizes = std::array<Size, kCount>;

	/// <summary>既定値の組（JSON に無いときに使う）。Catapult＝演出の 10.625 倍の機体、Player＝ゲームの自機（大きさ 1・向きに合わせる）</summary>
	enum class Preset { kCatapult, kPlayer };

	/// <summary>既定値の組で 4 基の付ける所（ボーン・ずらし・噴く向き）を決める</summary>
	/// <param name="preset">Catapult＝演出の 10.625 倍の機体、Player＝ゲームの自機（大きさ 1・向きに合わせる）</param>
	explicit MechThrusters(Preset preset = Preset::kCatapult);
	~MechThrusters();

	/// <summary>全部止める（演出の終わり・一人称に切り替えたとき）</summary>
	void StopAll();
	/// <summary>4 基を機体のボーンの位置に置き、大きさが変わった基は今のエフェクトを止めて別のを再生する（mech が無ければ止める）</summary>
	/// <param name="mech">機体</param>
	/// <param name="sizes">4 基それぞれの大きさ</param>
	void Update(const ArcanaEngine::AnimatedObject3DInstance* mech, const Sizes& sizes);

	/// <summary>移動の入力から大きさを決める（機体確認・ゲーム中の移動。ポイント制）</summary>
	/// <param name="up">W（上）を押しているか</param>
	/// <param name="left">A（左）を押しているか</param>
	/// <param name="down">S（下）を押しているか</param>
	/// <param name="right">D（右）を押しているか</param>
	/// <returns>4 基の大きさ</returns>
	Sizes FromMove(bool up, bool left, bool down, bool right) const;
	/// <summary>移動の量から大きさを決める。各軸が moveThreshold を越えたらその向きを押したとみなす（ゲーム中の WASD・左スティック）</summary>
	/// <param name="x">右の量 -1〜1</param>
	/// <param name="y">上の量 -1〜1</param>
	/// <returns>4 基の大きさ</returns>
	Sizes FromMoveAxis(float x, float y) const;
	/// <summary>出力から全部同じ大きさを決める（射出の SPACE。0 でも小から）</summary>
	/// <param name="thrust">出力 0〜1</param>
	/// <returns>4 基の大きさ</returns>
	Sizes FromThrust(float thrust) const;
	/// <summary>4 基とも同じ大きさの組を作る</summary>
	/// <param name="size">大きさ</param>
	/// <returns>4 基の大きさ</returns>
	static Sizes All(Size size) { return { size, size, size, size }; }

	/// <summary>調整値（StagePlay.json の "stageStart" → "thrusters"／"playerThrusters"）を読む</summary>
	/// <param name="node">読み込み元の JSON ノード</param>
	void LoadTuning(const ArcanaEngine::JsonValue& node);
	/// <summary>調整値を JSON へ書く</summary>
	/// <param name="node">書き込み先の JSON ノード</param>
	void SaveTuning(ArcanaEngine::JsonValue& node) const;
	/// <summary>調整値のキーと変数の一覧（JsonTuning::Reader で読み、Writer で書く）</summary>
	/// <param name="self">対象（読む時は書き換え可、書く時は const）</param>
	/// <param name="v">Reader か Writer</param>
	template <class Self, class Visitor>
	static void VisitTuning(Self& self, const Visitor& v);
	/// <summary>調整値の ImGui を表示する</summary>
	void OnImGui();

private:
	struct Mount {
		std::string bone;
		ArcanaEngine::Vector3 offset;              // ボーンの位置からのずらし [m]
		ArcanaEngine::Vector3 rotationDegrees;     // 噴く向き（-Y をこの角度で回す）
	};
	/// <summary>大きさに合うエフェクトの名前を返す</summary>
	/// <param name="size">大きさ（Small / Medium / Large）</param>
	/// <returns>エフェクトの名前</returns>
	const std::string& EffectName(Size size) const;

	std::array<Mount, kCount> mounts_;
	std::array<uint64_t, kCount> handles_{};
	std::array<Size, kCount> playing_{};

	// 調整値
	// 大きさごとのエフェクトの名前（添字 = Size の値。Off は使わない）
	std::array<std::string, kSizeCount> effects_ = { "", "Thruster_S", "Thruster_M", "Thruster_L" };
	float smallBelow_ = 0.34f;    // 射出の出力がこれ未満で小
	float mediumBelow_ = 0.67f;   // これ未満で中、以上で大
	int neutralLevel_ = 1;        // 移動のニュートラルのポイント（0 小 / 1 中 / 2 大）
	float moveThreshold_ = 0.3f;  // FromMoveAxis で押したとみなす移動の量
	bool followBody_ = false;     // ずらし・噴く向きを機体の回転で回す（カタパルトの機体は回さないので false）
};
