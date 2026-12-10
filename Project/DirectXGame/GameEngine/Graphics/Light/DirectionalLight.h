#pragma once
#include "Vector3.h"
#include "Vector4.h"

namespace ArcanaEngine {

typedef struct DirectionalLight {
	Vector4 color; // ライトの色
	Vector3 direction; // ライトの向き
	float intensity; // 輝度
	int lightingType; // ライティング方式
}DirectionalLight;

enum class LightingMode {
	kNone, // ライティング無し
	kLambert, // ランバート反射
	kHalfLambert // ハーフランバート
};

} // namespace ArcanaEngine
