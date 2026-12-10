#include "Frustum.h"
#include "MathUtility.h"

#include <cmath>

namespace ArcanaEngine {

namespace {
	// 平面の法線の長さがこれ以下なら正規化しない（0 で割らない）
	constexpr float kMinPlaneNormalLength = 1e-8f;
}

Frustum Frustum::FromViewProjection(const Matrix4x4& viewProjection) {
	// clip.x = v・col0, clip.y = v・col1, clip.z = v・col2, clip.w = v・col3
	// 行ベクトル規約 v*M では clip.x = v・(M の第0列) … となるので、平面は「列」から作る
	const Vector4 col0 = MatrixColumn(viewProjection, 0);
	const Vector4 col1 = MatrixColumn(viewProjection, 1);
	const Vector4 col2 = MatrixColumn(viewProjection, 2);
	const Vector4 col3 = MatrixColumn(viewProjection, 3);

	Vector4 raw[kPlaneCount];
	raw[kLeft]   = Add(col0, col3);   // clip.x >= -clip.w
	raw[kRight]  = Subtract(col3, col0);   // clip.x <=  clip.w
	raw[kBottom] = Add(col1, col3);   // clip.y >= -clip.w
	raw[kTop]    = Subtract(col3, col1);   // clip.y <=  clip.w
	raw[kNear]   = col2;              // clip.z >= 0      （深度[0,1]規約）
	raw[kFar]    = Subtract(col3, col2);   // clip.z <= clip.w

	Frustum f;
	for (int i = 0; i < kPlaneCount; ++i) {
		const Vector3 normal{ raw[i].x, raw[i].y, raw[i].z };
		const float len = Length(normal);
		// 正規化して初めて「符号付き距離」になる＝球half径との比較が成立する
		const float inv = (len > kMinPlaneNormalLength) ? (1.0f / len) : 0.0f;
		f.planes_[i].normal = Scale(normal, inv);
		f.planes_[i].d      = raw[i].w * inv;
	}
	return f;
}

bool Frustum::IntersectsSphere(const Vector3& center, float radius) const {
	for (int i = 0; i < kPlaneCount; ++i) {
		const Plane& p = planes_[i];
		const float dist = Dot(p.normal, center) + p.d;
		// どれか1枚でも外側に半径以上離れていれば交差しない
		if (dist < -radius) {
			return false;
		}
	}
	return true;
}

float Frustum::SignedDistance(PlaneIndex index, const Vector3& point) const {
	const Plane& p = planes_[index];
	return Dot(p.normal, point) + p.d;
}

} // namespace ArcanaEngine
