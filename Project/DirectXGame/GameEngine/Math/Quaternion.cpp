#include "Quaternion.h"
#include <cmath>

namespace ArcanaEngine {

namespace {
    // cos(yaw) がこれ以下ならジンバル特異点（yaw=±90°）とみなす
    constexpr float kGimbalLockCosEpsilon = 1e-6f;
}

Quaternion IdentityQuaternion()
{
    return { 0.0f, 0.0f, 0.0f, 1.0f };
}

Quaternion Normalize(const Quaternion& q)
{
    float length = std::sqrt(Dot(q, q));
    if (length == 0.0f) {
        return IdentityQuaternion();
    }
    return { q.x / length, q.y / length, q.z / length, q.w / length };
}

float Dot(const Quaternion& a, const Quaternion& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

Quaternion Multiply(const Quaternion& q1, const Quaternion& q2)
{
    Quaternion result;
    result.x = q1.w * q2.x + q1.x * q2.w + q1.y * q2.z - q1.z * q2.y;
    result.y = q1.w * q2.y - q1.x * q2.z + q1.y * q2.w + q1.z * q2.x;
    result.z = q1.w * q2.z + q1.x * q2.y - q1.y * q2.x + q1.z * q2.w;
    result.w = q1.w * q2.w - q1.x * q2.x - q1.y * q2.y - q1.z * q2.z;
    return result;
}

Quaternion Slerp(const Quaternion& q1, const Quaternion& q2, float t)
{
    // 内積を計算
    float dot = Dot(q1, q2);

    // 内積が負なら片方を反転して「最短経路」で補間する
    Quaternion q2Adjusted = q2;
    if (dot < 0.0f) {
        q2Adjusted = { -q2.x, -q2.y, -q2.z, -q2.w };
        dot = -dot;
    }

    // ほぼ同じ向きなら線形補間にフォールバック（ゼロ除算を避ける）
    constexpr float kLerpFallbackEpsilon = 0.0005f;
    if (dot >= 1.0f - kLerpFallbackEpsilon) {
        Quaternion result = {
            (1.0f - t) * q1.x + t * q2Adjusted.x,
            (1.0f - t) * q1.y + t * q2Adjusted.y,
            (1.0f - t) * q1.z + t * q2Adjusted.z,
            (1.0f - t) * q1.w + t * q2Adjusted.w
        };
        return Normalize(result);
    }

    // 球面線形補間
    float theta = acosf(dot);
    float sinTheta = sinf(theta);
    float scale1 = sinf((1.0f - t) * theta) / sinTheta;
    float scale2 = sinf(t * theta) / sinTheta;

    return {
        scale1 * q1.x + scale2 * q2Adjusted.x,
        scale1 * q1.y + scale2 * q2Adjusted.y,
        scale1 * q1.z + scale2 * q2Adjusted.z,
        scale1 * q1.w + scale2 * q2Adjusted.w
    };
}

Quaternion MakeRotateAxisAngleQuaternion(const Vector3& axis, float angle)
{
    Vector3 normalizedAxis = Normalize(axis);
    float halfAngle = angle / 2.0f;
    float halfSin = sinf(halfAngle);
    float halfCos = cosf(halfAngle);
    return {
        normalizedAxis.x * halfSin,
        normalizedAxis.y * halfSin,
        normalizedAxis.z * halfSin,
        halfCos
    };
}

Quaternion QuaternionFromEuler(const Vector3& euler)
{
    // 行列が Z*Y*X（X が最初に点へ適用）なので、合成も q = qz * qy * qx
    Quaternion qx = MakeRotateAxisAngleQuaternion({ 1.0f, 0.0f, 0.0f }, euler.x);
    Quaternion qy = MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, euler.y);
    Quaternion qz = MakeRotateAxisAngleQuaternion({ 0.0f, 0.0f, 1.0f }, euler.z);
    return Multiply(Multiply(qz, qy), qx);
}

Vector3 EulerFromQuaternion(const Quaternion& q)
{
    // 回転行列に直してから Rz*Ry*Rx 規約で逆抽出する。
    const Matrix4x4 m = MakeRotateMatrix(q);
    // m[2][0]=sin(yaw), cos(yaw)=sqrt(m00^2+m10^2)
    const float cosYaw = std::sqrt(m.m[0][0] * m.m[0][0] + m.m[1][0] * m.m[1][0]);
    const float yaw = std::atan2(m.m[2][0], cosYaw);

    float pitch, roll;
    if (cosYaw > kGimbalLockCosEpsilon) {
        pitch = std::atan2(-m.m[2][1], m.m[2][2]);
        roll  = std::atan2(-m.m[1][0], m.m[0][0]);
    } else {
        // ジンバル特異点（yaw=±90°）：roll を 0 に固定し pitch を別経路で求める
        pitch = std::atan2(m.m[1][2], m.m[1][1]);
        roll  = 0.0f;
    }
    return { pitch, yaw, roll };
}

Matrix4x4 MakeRotateMatrix(const Quaternion& q)
{
    Matrix4x4 result;

    float xx = q.x * q.x;
    float yy = q.y * q.y;
    float zz = q.z * q.z;
    float xy = q.x * q.y;
    float xz = q.x * q.z;
    float yz = q.y * q.z;
    float wx = q.w * q.x;
    float wy = q.w * q.y;
    float wz = q.w * q.z;

    result.m[0][0] = 1.0f - 2.0f * (yy + zz);
    result.m[0][1] = 2.0f * (xy + wz);
    result.m[0][2] = 2.0f * (xz - wy);
    result.m[0][3] = 0.0f;

    result.m[1][0] = 2.0f * (xy - wz);
    result.m[1][1] = 1.0f - 2.0f * (xx + zz);
    result.m[1][2] = 2.0f * (yz + wx);
    result.m[1][3] = 0.0f;

    result.m[2][0] = 2.0f * (xz + wy);
    result.m[2][1] = 2.0f * (yz - wx);
    result.m[2][2] = 1.0f - 2.0f * (xx + yy);
    result.m[2][3] = 0.0f;

    result.m[3][0] = 0.0f;
    result.m[3][1] = 0.0f;
    result.m[3][2] = 0.0f;
    result.m[3][3] = 1.0f;

    return result;
}

Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Quaternion& rotate, const Vector3& translate)
{
    // スケール行列
    Matrix4x4 scaleMatrix = {};
    scaleMatrix.m[0][0] = scale.x;
    scaleMatrix.m[1][1] = scale.y;
    scaleMatrix.m[2][2] = scale.z;
    scaleMatrix.m[3][3] = 1.0f;

    // 回転行列（Quaternionから）
    Matrix4x4 rotateMatrix = MakeRotateMatrix(rotate);

    // 平行移動行列
    Matrix4x4 translateMatrix = MakeIdentity4x4();
    translateMatrix.m[3][0] = translate.x;
    translateMatrix.m[3][1] = translate.y;
    translateMatrix.m[3][2] = translate.z;

    // 拡縮 → 回転 → 平行移動 の順
    return Multiply(Multiply(scaleMatrix, rotateMatrix), translateMatrix);
}

Quaternion QuaternionFromEulerAxes(const Vector3& euler)
{
	const Quaternion qx = MakeRotateAxisAngleQuaternion({ 1.0f, 0.0f, 0.0f }, euler.x);
	const Quaternion qy = MakeRotateAxisAngleQuaternion({ 0.0f, 1.0f, 0.0f }, euler.y);
	const Quaternion qz = MakeRotateAxisAngleQuaternion({ 0.0f, 0.0f, 1.0f }, euler.z);
	return Multiply(Multiply(qx, qy), qz);
}

Quaternion QuaternionFromRows(const Vector3& x, const Vector3& y, const Vector3& z)
{
	// Shepperd の方法の係数
	constexpr float kHalf = 0.5f;
	constexpr float kQuarter = 0.25f;
	const float m00 = x.x, m01 = x.y, m02 = x.z;
	const float m10 = y.x, m11 = y.y, m12 = y.z;
	const float m20 = z.x, m21 = z.y, m22 = z.z;
	const float trace = m00 + m11 + m22;
	Quaternion q{ 0.0f, 0.0f, 0.0f, 1.0f };
	if (trace > 0.0f) {
		const float w = kHalf * std::sqrt(1.0f + trace);
		const float k = kQuarter / w;
		q = { (m12 - m21) * k, (m20 - m02) * k, (m01 - m10) * k, w };
	} else if (m00 >= m11 && m00 >= m22) {
		const float qx = kHalf * std::sqrt(1.0f + m00 - m11 - m22);
		const float k = kQuarter / qx;
		q = { qx, (m01 + m10) * k, (m20 + m02) * k, (m12 - m21) * k };
	} else if (m11 >= m22) {
		const float qy = kHalf * std::sqrt(1.0f - m00 + m11 - m22);
		const float k = kQuarter / qy;
		q = { (m01 + m10) * k, qy, (m12 + m21) * k, (m20 - m02) * k };
	} else {
		const float qz = kHalf * std::sqrt(1.0f - m00 - m11 + m22);
		const float k = kQuarter / qz;
		q = { (m20 + m02) * k, (m12 + m21) * k, qz, (m01 - m10) * k };
	}
	return q;
}

bool EulerFromSpanAndForward(Vector3& span, const Vector3& forward, Vector3& outEuler, Quaternion& outQuat)
{
	// 軸の長さがこれ以下なら向きが決まらない
	constexpr float kMinAxisLength = 1e-6f;
	Vector3 x = Subtract(span, Scale(forward, Dot(span, forward)));
	const float xl = Length(x);
	if (xl <= kMinAxisLength) {
		return false;
	}
	x = Scale(x, 1.0f / xl);
	// 行が X×Y＝Z になる回転：Z＝X×前、Y＝Z×X
	Vector3 z = Cross(x, forward);
	const float zl = Length(z);
	if (zl <= kMinAxisLength) {
		return false;
	}
	z = Scale(z, 1.0f / zl);
	const Vector3 y = Cross(z, x);
	outEuler = {
		std::atan2(-z.y, z.z),
		std::asin(std::clamp(z.x, -1.0f, 1.0f)),
		std::atan2(-y.x, x.x),
	};
	outQuat = QuaternionFromRows(x, y, z);
	span = x;
	return true;
}

Vector3 EulerRotatingFromTo(const Vector3& from, const Vector3& to, float alignedCos, const Vector3& fallbackAxis, float minAxisLength)
{
	const Vector3 dir = Normalize(to);
	const float c = Dot(from, dir);
	if (c > alignedCos) {
		return { 0.0f, 0.0f, 0.0f };
	}
	const Vector3 axis = SafeNormalize(Cross(from, dir), fallbackAxis, minAxisLength);
	const float angle = std::acos(c < -1.0f ? -1.0f : c);
	Quaternion q = MakeRotateAxisAngleQuaternion(axis, angle);
	if (Dot(TransformMatrix(from, MakeRotateMatrix(q)), dir) < 0.0f) {
		q = MakeRotateAxisAngleQuaternion(axis, -angle);
	}
	return EulerFromQuaternion(q);
}

} // namespace ArcanaEngine
