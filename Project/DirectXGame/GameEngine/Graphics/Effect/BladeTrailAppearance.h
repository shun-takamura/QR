#pragma once

namespace ArcanaEngine {

/// <summary>
/// 刃の軌跡（BladeTrailRenderer）の見た目の調整値（JSON・ImGui で触る物）。
/// 色は付けた刃の色を毎フレーム渡す（SetColors）ので、ここは形と濃さだけ
/// </summary>
struct BladeTrailAppearance {
	float lifetime = 0.12f;       // 1 点が消えるまでの時間 [秒]（自機の時間。ヒットストップ中は止まって弧が残る）
	float intensity = 2.0f;       // 明るさ（HDR）
	float alpha = 0.85f;          // いちばん濃い所の不透明さ
	float fadePower = 1.5f;       // 古い所ほど薄く（(1 − 古さ)^これ）
	float edgeSharpness = 6.0f;   // 刃先側の明るい縁の細さ（大きいほど細い）
	float innerAlpha = 0.2f;      // 根元側の薄さ（0＝根元は見えない, 1＝刃先と同じ）
	float minSpeed = 4.0f;        // 刃先がこれより遅く動いた所は見えない [m/秒]（構え・歩きでは出ない）
	float fullSpeed = 14.0f;      // 刃先がこれより速く動いた所はいちばん濃い [m/秒]
	float bloomScale = 0.8f;      // 発光 RT に出す倍率
};

} // namespace ArcanaEngine
