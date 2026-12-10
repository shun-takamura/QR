#include "CollisionGeometry.h"

#include "IImGuiEditable.h"
#include "MathUtility.h"
#include "Matrix4x4.h"

#include <algorithm>
#include <cmath>

namespace ArcanaEngine {

namespace {
	// 線分の長さの 2 乗がこれ未満なら点とみなす
	constexpr float kDegenerateSegmentLengthSq = 1e-6f;

}

namespace CollisionGeometry {

bool TryGetWorldData(IImGuiEditable* e, const Collider& c, WorldData& out) {
	Vector3* t = e->GetEditableTranslate();
	if (!t) {
		return false;
	}
	out.center = { t->x + c.offset.x, t->y + c.offset.y, t->z + c.offset.z };

	if (const Vector3* r = e->GetEditableRotate()) {
		Matrix4x4 rot = MakeRotateMatrix(*r);
		out.axes[0] = { rot.m[0][0], rot.m[0][1], rot.m[0][2] };
		out.axes[1] = { rot.m[1][0], rot.m[1][1], rot.m[1][2] };
		out.axes[2] = { rot.m[2][0], rot.m[2][1], rot.m[2][2] };
	} else {
		out.axes[0] = { 1.0f, 0.0f, 0.0f };
		out.axes[1] = { 0.0f, 1.0f, 0.0f };
		out.axes[2] = { 0.0f, 0.0f, 1.0f };
	}
	return true;
}

Vector3 ClosestPointOnOBB(const Vector3& p, const Vector3& obbCenter,
	const Vector3 axes[kAxisCount], const Vector3& halfExtents)
{
	Vector3 d = Subtract(p, obbCenter);
	Vector3 result = obbCenter;
	const float halfArr[kAxisCount] = { halfExtents.x, halfExtents.y, halfExtents.z };
	for (int i = 0; i < kAxisCount; ++i) {
		float dist = Dot(d, axes[i]);
		dist = std::clamp(dist, -halfArr[i], halfArr[i]);
		result = Add(result, Scale(axes[i], dist));
	}
	return result;
}

Vector3 ClosestPointOnSegment(const Vector3& a, const Vector3& b, const Vector3& p) {
	Vector3 ab = Subtract(b, a);
	float denom = Dot(ab, ab);
	if (denom < kDegenerateSegmentLengthSq) {
		return a;
	}
	float t = std::clamp(Dot(Subtract(p, a), ab) / denom, 0.0f, 1.0f);
	return Add(a, Scale(ab, t));
}

float SegmentSegmentDistSq(
	const Vector3& p1, const Vector3& q1,
	const Vector3& p2, const Vector3& q2)
{
	Vector3 d1 = Subtract(q1, p1);
	Vector3 d2 = Subtract(q2, p2);
	Vector3 r  = Subtract(p1, p2);
	float a = Dot(d1, d1);
	float e = Dot(d2, d2);
	float f = Dot(d2, r);
	constexpr float kEps = 1e-6f;
	float s = 0.0f, t = 0.0f;

	if (a <= kEps && e <= kEps) {
		Vector3 dd = Subtract(p1, p2);
		return Dot(dd, dd);
	}
	if (a <= kEps) {
		t = std::clamp(f / e, 0.0f, 1.0f);
	} else {
		float c = Dot(d1, r);
		if (e <= kEps) {
			s = std::clamp(-c / a, 0.0f, 1.0f);
			t = 0.0f;
		} else {
			float b = Dot(d1, d2);
			float denom = a * e - b * b;
			s = (denom != 0.0f)
				? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f)
				: 0.0f;
			t = (b * s + f) / e;
			if (t < 0.0f) { t = 0.0f; s = std::clamp(-c / a, 0.0f, 1.0f); }
			else if (t > 1.0f) { t = 1.0f; s = std::clamp((b - c) / a, 0.0f, 1.0f); }
		}
	}
	Vector3 c1 = Add(p1, Scale(d1, s));
	Vector3 c2 = Add(p2, Scale(d2, t));
	Vector3 dd = Subtract(c1, c2);
	return Dot(dd, dd);
}

bool TestSphereSphere(const Vector3& ca, float ra, const Vector3& cb, float rb) {
	Vector3 d = Subtract(ca, cb);
	float sumR = ra + rb;
	return Dot(d, d) <= sumR * sumR;
}

bool TestSphereOBB(const Vector3& sc, float sr,
	const Vector3& oc, const Vector3 axes[kAxisCount], const Vector3& he)
{
	Vector3 q = ClosestPointOnOBB(sc, oc, axes, he);
	Vector3 d = Subtract(sc, q);
	return Dot(d, d) <= sr * sr;
}

bool TestSphereCapsule(const Vector3& sc, float sr,
	const Vector3& cc, const Vector3 axes[kAxisCount], float h, float cr)
{
	float half = 0.5f * h;
	Vector3 a = Add(cc, Scale(axes[1], +half));
	Vector3 b = Add(cc, Scale(axes[1], -half));
	Vector3 q = ClosestPointOnSegment(a, b, sc);
	Vector3 d = Subtract(sc, q);
	float sum = sr + cr;
	return Dot(d, d) <= sum * sum;
}

bool TestCapsuleCapsule(
	const Vector3& cA, const Vector3 axA[kAxisCount], float hA, float rA,
	const Vector3& cB, const Vector3 axB[kAxisCount], float hB, float rB)
{
	float halfA = 0.5f * hA;
	float halfB = 0.5f * hB;
	Vector3 a0 = Add(cA, Scale(axA[1], +halfA));
	Vector3 a1 = Add(cA, Scale(axA[1], -halfA));
	Vector3 b0 = Add(cB, Scale(axB[1], +halfB));
	Vector3 b1 = Add(cB, Scale(axB[1], -halfB));
	float distSq = SegmentSegmentDistSq(a0, a1, b0, b1);
	float sum = rA + rB;
	return distSq <= sum * sum;
}

bool TestOBBOBB(const Vector3& cA, const Vector3 axA[kAxisCount], const Vector3& heA,
	const Vector3& cB, const Vector3 axB[kAxisCount], const Vector3& heB)
{
	constexpr float kEps = 1e-6f;
	float rotAB[kAxisCount][kAxisCount];
	float absRotAB[kAxisCount][kAxisCount];
	for (int i = 0; i < kAxisCount; ++i) {
		for (int j = 0; j < kAxisCount; ++j) {
			rotAB[i][j] = Dot(axA[i], axB[j]);
			absRotAB[i][j] = std::fabs(rotAB[i][j]) + kEps;
		}
	}
	Vector3 tWorld = Subtract(cB, cA);
	float t[kAxisCount] = {
		Dot(tWorld, axA[0]),
		Dot(tWorld, axA[1]),
		Dot(tWorld, axA[2])
	};
	const float aE[kAxisCount] = { heA.x, heA.y, heA.z };
	const float bE[kAxisCount] = { heB.x, heB.y, heB.z };

	// L = A axes
	for (int i = 0; i < kAxisCount; ++i) {
		float ra = aE[i];
		float rb = bE[0] * absRotAB[i][0] + bE[1] * absRotAB[i][1] + bE[2] * absRotAB[i][2];
		if (std::fabs(t[i]) > ra + rb) {
			return false;
		}
	}
	// L = B axes
	for (int j = 0; j < kAxisCount; ++j) {
		float ra = aE[0] * absRotAB[0][j] + aE[1] * absRotAB[1][j] + aE[2] * absRotAB[2][j];
		float rb = bE[j];
		if (std::fabs(t[0] * rotAB[0][j] + t[1] * rotAB[1][j] + t[2] * rotAB[2][j]) > ra + rb) {
			return false;
		}
	}
	// L = A0 x B0..B2
	{ float ra = aE[1]*absRotAB[2][0] + aE[2]*absRotAB[1][0]; float rb = bE[1]*absRotAB[0][2] + bE[2]*absRotAB[0][1];
	  if (std::fabs(t[2]*rotAB[1][0] - t[1]*rotAB[2][0]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[1]*absRotAB[2][1] + aE[2]*absRotAB[1][1]; float rb = bE[0]*absRotAB[0][2] + bE[2]*absRotAB[0][0];
	  if (std::fabs(t[2]*rotAB[1][1] - t[1]*rotAB[2][1]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[1]*absRotAB[2][2] + aE[2]*absRotAB[1][2]; float rb = bE[0]*absRotAB[0][1] + bE[1]*absRotAB[0][0];
	  if (std::fabs(t[2]*rotAB[1][2] - t[1]*rotAB[2][2]) > ra+rb) {
		return false;
	  }
	}
	// L = A1 x B0..B2
	{ float ra = aE[0]*absRotAB[2][0] + aE[2]*absRotAB[0][0]; float rb = bE[1]*absRotAB[1][2] + bE[2]*absRotAB[1][1];
	  if (std::fabs(t[0]*rotAB[2][0] - t[2]*rotAB[0][0]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[0]*absRotAB[2][1] + aE[2]*absRotAB[0][1]; float rb = bE[0]*absRotAB[1][2] + bE[2]*absRotAB[1][0];
	  if (std::fabs(t[0]*rotAB[2][1] - t[2]*rotAB[0][1]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[0]*absRotAB[2][2] + aE[2]*absRotAB[0][2]; float rb = bE[0]*absRotAB[1][1] + bE[1]*absRotAB[1][0];
	  if (std::fabs(t[0]*rotAB[2][2] - t[2]*rotAB[0][2]) > ra+rb) {
		return false;
	  }
	}
	// L = A2 x B0..B2
	{ float ra = aE[0]*absRotAB[1][0] + aE[1]*absRotAB[0][0]; float rb = bE[1]*absRotAB[2][2] + bE[2]*absRotAB[2][1];
	  if (std::fabs(t[1]*rotAB[0][0] - t[0]*rotAB[1][0]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[0]*absRotAB[1][1] + aE[1]*absRotAB[0][1]; float rb = bE[0]*absRotAB[2][2] + bE[2]*absRotAB[2][0];
	  if (std::fabs(t[1]*rotAB[0][1] - t[0]*rotAB[1][1]) > ra+rb) {
		return false;
	  }
	}
	{ float ra = aE[0]*absRotAB[1][2] + aE[1]*absRotAB[0][2]; float rb = bE[0]*absRotAB[2][1] + bE[1]*absRotAB[2][0];
	  if (std::fabs(t[1]*rotAB[0][2] - t[0]*rotAB[1][2]) > ra+rb) {
		return false;
	  }
	}
	return true;
}

bool TestOBBCapsule(
	const Vector3& oc, const Vector3 oax[kAxisCount], const Vector3& he,
	const Vector3& cc, const Vector3 cax[kAxisCount], float h, float cr)
{
	float half = 0.5f * h;
	Vector3 a = Add(cc, Scale(cax[1], +half));
	Vector3 b = Add(cc, Scale(cax[1], -half));
	constexpr int kN = 6;
	for (int i = 0; i <= kN; ++i) {
		float t = static_cast<float>(i) / static_cast<float>(kN);
		Vector3 p = Add(a, Scale(Subtract(b, a), t));
		if (TestSphereOBB(p, cr, oc, oax, he)) {
			return true;
		}
	}
	return false;
}

bool TestPair(const Collider& ca, const WorldData& wA,
	const Collider& cb, const WorldData& wB)
{
	switch (ca.shape) {
	case ColliderShape::kSphere:
		switch (cb.shape) {
		case ColliderShape::kSphere:  return TestSphereSphere(wA.center, ca.radius, wB.center, cb.radius);
		case ColliderShape::kOBB:     return TestSphereOBB(wA.center, ca.radius, wB.center, wB.axes, cb.halfExtents);
		case ColliderShape::kCapsule: return TestSphereCapsule(wA.center, ca.radius, wB.center, wB.axes, cb.capsuleHeight, cb.capsuleRadius);
		} break;
	case ColliderShape::kOBB:
		switch (cb.shape) {
		case ColliderShape::kSphere:  return TestSphereOBB(wB.center, cb.radius, wA.center, wA.axes, ca.halfExtents);
		case ColliderShape::kOBB:     return TestOBBOBB(wA.center, wA.axes, ca.halfExtents, wB.center, wB.axes, cb.halfExtents);
		case ColliderShape::kCapsule: return TestOBBCapsule(wA.center, wA.axes, ca.halfExtents, wB.center, wB.axes, cb.capsuleHeight, cb.capsuleRadius);
		} break;
	case ColliderShape::kCapsule:
		switch (cb.shape) {
		case ColliderShape::kSphere:  return TestSphereCapsule(wB.center, cb.radius, wA.center, wA.axes, ca.capsuleHeight, ca.capsuleRadius);
		case ColliderShape::kOBB:     return TestOBBCapsule(wB.center, wB.axes, cb.halfExtents, wA.center, wA.axes, ca.capsuleHeight, ca.capsuleRadius);
		case ColliderShape::kCapsule: return TestCapsuleCapsule(wA.center, wA.axes, ca.capsuleHeight, ca.capsuleRadius, wB.center, wB.axes, cb.capsuleHeight, cb.capsuleRadius);
		} break;
	}
	return false;
}

} // namespace CollisionGeometry

} // namespace ArcanaEngine
