#include "EtherState.h"

#include "Json/JsonValue.h"
#include "Json/JsonTuningIO.h"
#include <algorithm>
#include <cmath>
#include <string>

#ifdef _DEBUG
#include "imgui.h"
#endif

using namespace ArcanaEngine;

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EtherState.json";
	// 純度の刻み（0.1 単位）
	constexpr float kDifficultyStep = 0.1f;
	// 純度の 1 あたりの刻みの数（0.1 単位で切り捨てる）
	constexpr float kDifficultyStepsPerUnit = 10.0f;
	// 純度を刻みで探すときの上限の誤差
	constexpr float kDifficultySearchTolerance = 1e-4f;
	// 消費が手元を越えたか比べるときの誤差
	constexpr float kCostTolerance = 1e-3f;
	// 死んだときの純度を切り捨てる前に足す誤差（÷ の誤差で 1 つ下へ落ちないように）
	constexpr float kFloorTolerance = 1e-3f;
	// これより少ない賭け分は賭けていないとみなす
	constexpr float kMinBet = 1e-4f;
	// 液面の計算に使う IX の消費の下限（0 割りを防ぐ）
	constexpr float kMinCapacity = 1e-3f;
	// 液面の指数の下限
	constexpr float kMinFillExponent = 0.05f;
	// 純度の幅の下限（0 割りを防ぐ）
	constexpr float kMinDifficultyRange = 1e-3f;
	// 文字盤の V の純度（デバッグ表示・賭ける純度の初期値）
	constexpr float kMidPurity = 5.0f;

	using JsonTuning::ReadFloat;
	using JsonTuning::WriteFloat;
}

EtherState::EtherState() {
	LoadTuning();
	Reset();
}

void EtherState::Reset() {
	hand_ = initialHand_;
	bet_ = 0.0f;
	betPlaced_ = false;
	difficulty_ = initialDifficulty_;
	PlaceDefaultBetIfEmpty();
}

void EtherState::PlaceDefaultBetIfEmpty() {
	// 賭ける画面を通らずに始めた（デバッグの起動など）ときの代わり
	if (betPlaced_) {
		return;
	}
	PlaceBet(initialDifficulty_);
}

float EtherState::CostOf(float difficulty) const {
	const float n = std::clamp(difficulty, difficultyMin_, difficultyMax_);
	return (std::max)(costScale_ * (n - 1.0f) * (n + 2.0f), 0.0f);
}

float EtherState::GetMaxAffordableDifficulty() const {
	if (infiniteHand_) {
		return difficultyMax_;
	}
	// 今の賭け分は手元へ戻してから引くので、使えるのは手元＋賭け分。消費は単調に増えるので 0.1 刻みで下から探す
	const float budget = hand_ + bet_;
	float best = difficultyMin_;
	// float に 0.1 を足し続けると誤差がたまるので、何歩目かを整数で数えて毎回かけ算で出す
	for (int step = 0;; ++step) {
		const float d = difficultyMin_ + static_cast<float>(step) * kDifficultyStep;
		if (d > difficultyMax_ + kDifficultySearchTolerance) {
			break;
		}
		if (CostOf(d) > budget + kCostTolerance) {
			break;
		}
		best = d;
	}
	return best;
}

void EtherState::PlaceBet(float difficulty) {
	difficulty_ = std::clamp(difficulty, difficultyMin_, difficultyMax_);
	const float cost = CostOf(difficulty_);
	if (!infiniteHand_) {
		hand_ += bet_;
		hand_ = (std::max)(hand_ - cost, 0.0f);
	}
	bet_ = cost;
	betPlaced_ = true;
}

EtherState::DeathResult EtherState::ApplyDeath() {
	PlaceDefaultBetIfEmpty();
	DeathResult result;
	result.betBefore = bet_;
	result.difficultyBefore = difficulty_;
	// 減った分は「戻ってくるために使った」（§2.1）。手元へは戻さない
	bet_ = (std::max)(bet_ * (1.0f - std::clamp(betLossRatio_, 0.0f, 1.0f)), 0.0f);
	// 元の純度 ÷ 1.17 を小数第 2 位以下で切り捨て（例 5.0 → 4.2 → 3.5 → 2.9）。÷ の誤差で 1 つ下へ落ちないよう少し足してから切る
	const float divided = difficulty_ / (std::max)(difficultyDivisor_, 1.0f);
	difficulty_ = (std::max)(std::floor(divided * kDifficultyStepsPerUnit + kFloorTolerance) / kDifficultyStepsPerUnit, difficultyMin_);
	betPlaced_ = bet_ > kMinBet;
	result.betAfter = bet_;
	result.difficultyAfter = difficulty_;
	return result;
}

void EtherState::Withdraw() {
	if (!infiniteHand_) {
		hand_ += bet_;
	}
	bet_ = 0.0f;
	betPlaced_ = false;
}

float EtherState::BetToFill(float bet) const {
	const float capacity = (std::max)(CostOf(difficultyMax_), kMinCapacity);
	return std::pow(std::clamp(bet / capacity, 0.0f, 1.0f), (std::max)(fillExponent_, kMinFillExponent));
}

float EtherState::DifficultyTo01(float difficulty) const {
	const float range = (std::max)(difficultyMax_ - difficultyMin_, kMinDifficultyRange);
	return std::clamp((difficulty - difficultyMin_) / range, 0.0f, 1.0f);
}

bool EtherState::LoadTuning() {
	JsonValue loaded;
	if (!JsonTuning::LoadFile(kTuningPath, loaded)) {
		return false;
	}
	const JsonValue& root = loaded;
	ReadFloat(root, "initialHand", initialHand_);
	ReadFloat(root, "initialDifficulty", initialDifficulty_);
	infiniteHand_ = root["infiniteHand"].AsBool(infiniteHand_);
	ReadFloat(root, "costScale", costScale_);
	ReadFloat(root, "fillExponent", fillExponent_);
	ReadFloat(root, "betLossRatio", betLossRatio_);
	ReadFloat(root, "difficultyDivisor", difficultyDivisor_);
	ReadFloat(root, "difficultyMin", difficultyMin_);
	ReadFloat(root, "difficultyMax", difficultyMax_);
	return true;
}

void EtherState::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("19_GameOverAndDifficulty.md §4.8 G6。エーテルの状態の初期値と、死んだときの減り方。状態そのものはセーブしない"));
	WriteFloat(root, "initialHand", initialHand_);
	WriteFloat(root, "initialDifficulty", initialDifficulty_);
	root["infiniteHand"] = JsonValue(infiniteHand_);
	WriteFloat(root, "costScale", costScale_);
	WriteFloat(root, "fillExponent", fillExponent_);
	WriteFloat(root, "betLossRatio", betLossRatio_);
	WriteFloat(root, "difficultyDivisor", difficultyDivisor_);
	WriteFloat(root, "difficultyMin", difficultyMin_);
	WriteFloat(root, "difficultyMax", difficultyMax_);
	JsonTuning::SaveFile(kTuningPath, root);
}

void EtherState::OnImGui() {
#ifdef _DEBUG
	// 本番は HUB の賭ける画面（§4.7）。ここはデバッグで直接決める
	ImGui::Text("Hand %.1f  Bet %.1f  Difficulty %.2f  Placed %d", hand_, bet_, difficulty_, betPlaced_ ? 1 : 0);
	static float sBetDifficulty = kMidPurity;
	ImGui::SliderFloat("Purity##EtherStateBet", &sBetDifficulty, difficultyMin_, difficultyMax_, "%.1f");
	ImGui::SameLine();
	if (ImGui::Button("Place Bet##EtherState")) {
		PlaceBet(sBetDifficulty);
	}
	ImGui::DragFloat("Bet##EtherState", &bet_, 1.0f, 0.0f, CostOf(difficultyMax_));
	ImGui::SliderFloat("Difficulty##EtherState", &difficulty_, difficultyMin_, difficultyMax_);
	if (ImGui::Button("Reset##EtherState")) {
		Reset();
	}
	ImGui::SameLine();
	if (ImGui::Button("Apply Death##EtherState")) {
		ApplyDeath();
	}
	ImGui::SameLine();
	if (ImGui::Button("Withdraw##EtherState")) {
		Withdraw();
	}
	ImGui::SeparatorText("Tuning");
	ImGui::DragFloat("Initial Hand", &initialHand_, 1.0f, 0.0f, 10000.0f);
	ImGui::DragFloat("Initial Difficulty", &initialDifficulty_, 0.1f, difficultyMin_, difficultyMax_);
	ImGui::Checkbox("Infinite Hand", &infiniteHand_);
	ImGui::DragFloat("Cost Scale (x(n-1)(n+2))", &costScale_, 1.0f, 0.0f, 10000.0f);
	ImGui::DragFloat("Fill Exponent", &fillExponent_, 0.01f, 0.05f, 3.0f);
	ImGui::Text("Cost: I %.0f  V %.0f  IX %.0f", CostOf(difficultyMin_), CostOf(kMidPurity), CostOf(difficultyMax_));
	ImGui::SliderFloat("Bet Loss Ratio (death)", &betLossRatio_, 0.0f, 1.0f);
	ImGui::DragFloat("Difficulty Divisor (death)", &difficultyDivisor_, 0.01f, 1.0f, 3.0f);
	ImGui::DragFloat("Difficulty Min (I)", &difficultyMin_, 0.1f, 0.0f, 9.0f);
	ImGui::DragFloat("Difficulty Max (IX)", &difficultyMax_, 0.1f, 0.0f, 20.0f);
	if (ImGui::Button("Save##EtherStateTuning")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Reload##EtherStateTuning")) {
		LoadTuning();
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%s", kTuningPath);
#endif
}
