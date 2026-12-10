#pragma once
#include "Matrix4x4.h"

namespace ArcanaEngine {

typedef struct TransformationMatrix {
	Matrix4x4 wvp;
	Matrix4x4 world;
	Matrix4x4 worldInverseTranspose;
}TransformationMatrix;

} // namespace ArcanaEngine
