#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include "Matrix3x3.h"
#include "Matrix4x4.h"
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "Transform.h"
#include "TransformationMatrix.h"

namespace ArcanaEngine {

//===================================
// 角度変換ヘルパー
//   内部表現・保存はラジアンのまま。人間が触れるUI層でのみ度数⇔ラジアンを変換する。
//===================================
// 円周率（半周 [rad]）
inline constexpr float kPi = 3.14159265358979323846f;
// 一周 [rad]
inline constexpr float kTwoPi = 2.0f * kPi;

//===================================
// 形の数
//===================================
// xyz の軸の数
inline constexpr int kAxisCount = 3;
// 三角形 1 つの頂点の数
inline constexpr uint32_t kTriangleVertexCount = 3;
// 4×4 行列の行と列の数
inline constexpr int kMatrixSize = 4;

/// <summary>度をラジアンにする</summary>
/// <param name="deg">角度 [度]</param>
/// <returns>角度 [ラジアン]</returns>
inline constexpr float DegToRad(float deg) { return deg * (kPi / 180.0f); }
/// <summary>ラジアンを度にする</summary>
/// <param name="rad">角度 [ラジアン]</param>
/// <returns>角度 [度]</returns>
inline constexpr float RadToDeg(float rad) { return rad * (180.0f / kPi); }

/// <summary>3 軸まとめて度をラジアンにする</summary>
/// <param name="deg">角度 [度]</param>
/// <returns>角度 [ラジアン]</returns>
inline Vector3 DegToRad(const Vector3& deg) { return { DegToRad(deg.x), DegToRad(deg.y), DegToRad(deg.z) }; }
/// <summary>3 軸まとめてラジアンを度にする</summary>
/// <param name="rad">角度 [ラジアン]</param>
/// <returns>角度 [度]</returns>
inline Vector3 RadToDeg(const Vector3& rad) { return { RadToDeg(rad.x), RadToDeg(rad.y), RadToDeg(rad.z) }; }

//===================================
// MT3でも使う関数の宣言
//===================================

/// <summary>
/// 余接（1 / tan）を求める
/// </summary>
/// <param name="theta">角度 [ラジアン]</param>
/// <returns>cotangent</returns>
float Cotangent(float theta);

/// <summary>
/// 4x4 行列の積 matrix1 * matrix2 を求める（行ベクトル規約なので matrix1 の変換が先にかかる）
/// </summary>
/// <param name="matrix1">1つ目の行列</param>
/// <param name="matrix2">2つ目の行列</param>
/// <returns>4x4行列の積</returns>
Matrix4x4 Multiply(const Matrix4x4& matrix1, const Matrix4x4& matrix2);

/// <summary>
/// 4x4 単位行列を作る
/// </summary>
/// <returns>4x4単位行列</returns>
Matrix4x4 MakeIdentity4x4();

/// <summary>
/// 4x4 の全要素 0 の行列を作る。
/// 描画用の変換行列の初期値に使うと頂点が w=0 になってクリップされ、最初の Update までは何も描かれない
/// </summary>
/// <returns>全要素 0 の行列</returns>
Matrix4x4 MakeZero4x4();

/// <summary>
/// 点を行列で変換し、w で割って同次座標から戻す（w が 0 なら assert）
/// </summary>
/// <param name="vector3">変換する点</param>
/// <param name="matrix4x4">変換行列</param>
/// <returns>変換後の点（デカルト座標）</returns>
Vector3 TransformCoordinate(const Vector3& vector3, const Matrix4x4& matrix4x4);

/// <summary>
/// 拡縮 → 回転（Rx·Ry·Rz）→ 平行移動の順のアフィン行列を作る（カメラ・Object3D と同じ回転順）
/// </summary>
/// <param name="transform">拡縮・回転 [ラジアン]・平行移動</param>
/// <returns>アフィン行列</returns>
Matrix4x4 MakeAffineMatrix(const Transform& transform);

/// <summary>
/// 透視投影行列を作る（左手系・深度 [0,1]）
/// </summary>
/// <param name="fovY">縦の画角 [ラジアン]</param>
/// <param name="aspectRatio">アスペクト比</param>
/// <param name="nearClip">近平面への距離</param>
/// <param name="farClip">遠平面への距離</param>
/// <returns>透視投影行列</returns>
Matrix4x4 MakePerspectiveFovMatrix(float fovY, float aspectRatio, float nearClip, float farClip);

/// <summary>
/// 正射影行列を作る（深度 [0,1]）
/// </summary>
/// <param name="left">左側の座標</param>
/// <param name="top">上側の座標</param>
/// <param name="right">右側の座標</param>
/// <param name="bottom">下側の座標</param>
/// <param name="nearClip">近平面への距離</param>
/// <param name="farClip">遠平面への距離</param>
/// <returns>正射影行列</returns>
Matrix4x4 MakeOrthographicMatrix(float left, float top, float right, float bottom, float nearClip, float farClip);

/// <summary>
/// 左手系のビュー行列（LookAt）を作成する。
/// </summary>
/// <param name="eye">視点（ワールド座標）</param>
/// <param name="target">注視点（ワールド座標）</param>
/// <param name="up">上方向</param>
/// <returns>ワールド→ビューの変換行列</returns>
Matrix4x4 MakeLookAtMatrix(const Vector3& eye, const Vector3& target, const Vector3& up);

/// <summary>
/// 4x4逆行列を求める関数
/// </summary>
/// <param name="matrix4x4">逆行列を求めたい行列</param>
/// <returns>4x4逆行列</returns>
Matrix4x4 Inverse(const Matrix4x4& matrix4x4);

/// <summary>
/// 転置行列を求める関数
/// </summary>
/// <param name="matrix">転置行列を求めたい行列</param>
/// <returns>4x4転置行列</returns>
Matrix4x4 Transpose(const Matrix4x4& matrix);

/// <summary>拡縮行列を作る</summary>
/// <param name="transform">scale だけを使う</param>
/// <returns>拡縮行列</returns>
Matrix4x4 MakeScaleMatrix(const Transform& transform);

/// <summary>Rz·Ry·Rx 順の回転行列を作る（カメラの基底には MakeCameraRotateMatrix を使う）</summary>
/// <param name="rotate">各軸の回転角 [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateMatrix(const Vector3& rotate);

/// <summary>X 軸まわりの回転行列を作る</summary>
/// <param name="rotate">x だけを使う [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateXMatrix(const Vector3& rotate);

/// <summary>Y 軸まわりの回転行列を作る</summary>
/// <param name="rotate">y だけを使う [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateYMatrix(const Vector3& rotate);

/// <summary>Z 軸まわりの回転行列を作る</summary>
/// <param name="rotate">z だけを使う [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateZMatrix(const Vector3& rotate);

/// <summary>
/// カメラのワールド行列（Camera::Update → MakeAffineMatrix）と同じ Rx·Ry·Rz 順の回転行列を作る。
/// MakeRotateMatrix(Vector3) は Rz·Ry·Rx なので、ピッチとヨーが同時に掛かる姿勢では描画上のカメラ基底（右/上/前）とずれる。
/// カメラの基底が欲しいときはこちらを使う
/// </summary>
/// <param name="rotate">各軸の回転角 [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeCameraRotateMatrix(const Vector3& rotate);

/// <summary>平行移動行列を作る</summary>
/// <param name="transform">translate だけを使う</param>
/// <returns>平行移動行列</returns>
Matrix4x4 MakeTranslateMatrix(const Transform& transform);

/// <summary>点を行列で変換し、w で割る（TransformCoordinate と同じ。w が 0 なら assert）</summary>
/// <param name="vector">変換する点</param>
/// <param name="matrix">変換行列</param>
/// <returns>変換後の点</returns>
Vector3 TransformMatrix(const Vector3& vector, const Matrix4x4& matrix);

/// <summary>3 次元ベクトルの内積</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>内積</returns>
inline float Dot(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/// <summary>ベクトルの長さ</summary>
/// <param name="vector">ベクトル</param>
/// <returns>長さ</returns>
inline float Length(const Vector3& vector) { return std::sqrt(Dot(vector, vector)); }

/// <summary>ベクトルの長さの 2 乗（比べるだけなら sqrt が要らない）</summary>
/// <param name="vector">ベクトル</param>
/// <returns>長さの 2 乗</returns>
inline float LengthSquared(const Vector3& vector) { return Dot(vector, vector); }

/// <summary>2 つのベクトルが成分まで完全に同じか</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>同じなら true</returns>
inline bool IsEqual(const Vector3& a, const Vector3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

/// <summary>2 つのベクトルが成分まで完全に同じか</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>同じなら true</returns>
inline bool IsEqual(const Vector4& a, const Vector4& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }

/// <summary>ベクトルの和</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>a + b</returns>
inline Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }

/// <summary>ベクトルの差</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>a - b</returns>
inline Vector3 Subtract(const Vector3& a, const Vector3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }

/// <summary>ベクトルをスカラー倍する</summary>
/// <param name="v">ベクトル</param>
/// <param name="s">倍率</param>
/// <returns>v * s</returns>
inline Vector3 Scale(const Vector3& v, float s) { return { v.x * s, v.y * s, v.z * s }; }

/// <summary>3 次元ベクトルの外積</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>a × b</returns>
inline Vector3 Cross(const Vector3& a, const Vector3& b) {
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

// SafeNormalize で「長さ 0」とみなす長さの既定値
inline constexpr float kDefaultMinNormalizeLength = 1e-6f;

/// <summary>長さ 1 にする。短すぎて向きが決まらない時は fallback を返す</summary>
/// <param name="v">ベクトル</param>
/// <param name="fallback">向きが決まらない時に返す向き</param>
/// <param name="minLength">これ以下の長さは向きが決まらないとみなす</param>
/// <returns>正規化したベクトル、または fallback</returns>
inline Vector3 SafeNormalize(const Vector3& v, const Vector3& fallback, float minLength = kDefaultMinNormalizeLength) {
	const float length = Length(v);
	return length > minLength ? Scale(v, 1.0f / length) : fallback;
}

/// <summary>from を to の方へ、最大 maxAngle だけ回した向きを返す（どちらも長さ 1 の向き）</summary>
/// <param name="from">今の向き</param>
/// <param name="to">向けたい向き</param>
/// <param name="maxAngle">1 回に回せる角度 [ラジアン]</param>
/// <returns>回した後の向き（届く時は to）</returns>
inline Vector3 TurnToward(const Vector3& from, const Vector3& to, float maxAngle) {
	// 向きがほぼ同じとみなす角度、正規化で長さ 0 とみなす長さ
	constexpr float kNearZero = 1e-5f;
	const float angle = std::acos((std::min)((std::max)(Dot(from, to), -1.0f), 1.0f));
	if (angle <= maxAngle || angle < kNearZero) {
		return to;
	}
	const float t = maxAngle / angle;
	return SafeNormalize(Add(Scale(from, 1.0f - t), Scale(to, t)), to, kNearZero);
}

/// <summary>向き（長さ不問）から、ピッチとヨーのオイラー角を求める（ロールは 0）</summary>
/// <param name="dir">向き</param>
/// <returns>{ ピッチ, ヨー, 0 } [ラジアン]</returns>
inline Vector3 DirectionToEuler(const Vector3& dir) {
	const float yaw = std::atan2(dir.x, dir.z);
	const float horizLen = std::sqrt(dir.x * dir.x + dir.z * dir.z);
	const float pitch = std::atan2(-dir.y, horizLen);
	return { pitch, yaw, 0.0f };
}

/// <summary>行列の 1 行のうち x, y, z の 3 成分を取り出す（行ベクトル規約なので 0〜2 行目は基底、3 行目は位置）</summary>
/// <param name="m">行列</param>
/// <param name="row">行の番号</param>
/// <returns>その行の x, y, z</returns>
inline Vector3 MatrixRow(const Matrix4x4& m, int row) { return { m.m[row][0], m.m[row][1], m.m[row][2] }; }

/// <summary>行列の 1 列を取り出す</summary>
/// <param name="m">行列</param>
/// <param name="column">列の番号（0〜3）</param>
/// <returns>列（x〜w が 0〜3 行目）</returns>
inline Vector4 MatrixColumn(const Matrix4x4& m, int column) { return { m.m[0][column], m.m[1][column], m.m[2][column], m.m[3][column] }; }

/// <summary>角度を -π〜π に収める</summary>
/// <param name="angle">角度 [ラジアン]</param>
/// <returns>-π〜π の角度</returns>
inline float WrapAngle(float angle) {
	while (angle > kPi) {
		angle -= kTwoPi;
	}
	while (angle < -kPi) {
		angle += kTwoPi;
	}
	return angle;
}

/// <summary>角度を近い回り方で補間する</summary>
/// <param name="a">t=0 の角度 [ラジアン]</param>
/// <param name="b">t=1 の角度 [ラジアン]</param>
/// <param name="t">進み具合</param>
/// <returns>補間した角度 [ラジアン]</returns>
inline float LerpAngle(float a, float b, float t) { return a + WrapAngle(b - a) * t; }

/// <summary>値の小数部分だけを残して 0〜1 に収める（負の値も 0〜1 に回り込む）</summary>
/// <param name="v">値</param>
/// <returns>0 以上 1 未満の値</returns>
inline float Wrap01(float v) { return v - std::floor(v); }

/// <summary>指数で追いかける時の、1 フレームで寄る割合を求める</summary>
/// <param name="deltaTime">経過時間 [秒]</param>
/// <param name="smoothTime">約 63% 寄るまでの時間 [秒]（ほぼ 0 なら即座に寄る）</param>
/// <returns>寄る割合（0〜1）</returns>
inline float ExpBlend(float deltaTime, float smoothTime) {
	// これより短い追いかけ時間は即座に寄るとみなす [秒]
	constexpr float kMinSmoothTime = 1e-4f;
	return smoothTime > kMinSmoothTime ? 1.0f - std::exp(-deltaTime / smoothTime) : 1.0f;
}

/// <summary>色のアルファだけに倍率を掛ける</summary>
/// <param name="color">色</param>
/// <param name="alpha">アルファに掛ける倍率</param>
/// <returns>アルファを掛けた色</returns>
inline Vector4 WithAlpha(const Vector4& color, float alpha) { return { color.x, color.y, color.z, color.w * alpha }; }

/// <summary>色の RGB に成分ごとの倍率を掛ける（アルファはそのまま）</summary>
/// <param name="color">掛ける色（書き換える）</param>
/// <param name="tint">RGB ごとの倍率</param>
inline void TintRgb(Vector4& color, const Vector3& tint) {
	color.x *= tint.x;
	color.y *= tint.y;
	color.z *= tint.z;
}

/// <summary>長さ 1 にする</summary>
/// <param name="vector">ベクトル</param>
/// <returns>正規化したベクトル（長さ 0 のベクトルは向きが決まらないので 0 ベクトル）</returns>
Vector3 Normalize(const Vector3& vector);

namespace MathDetail {
	/// <summary>float / Vector2 / Vector3 / Vector4 の成分ごとに同じ計算をする（型ごとに同じ式を書き分けないための土台）</summary>
	/// <param name="op">1 成分ぶんの計算（引数は各値の同じ成分）</param>
	/// <param name="first">1 つ目の値（この型で結果を返す）</param>
	/// <param name="rest">2 つ目以降の値（first と同じ型）</param>
	/// <returns>成分ごとに計算した値</returns>
	template<class T, class Op, class... Rest>
	inline T ComponentWise(Op op, const T& first, const Rest&... rest) {
		if constexpr (std::is_same_v<T, float>) {
			return op(first, rest...);
		} else if constexpr (std::is_same_v<T, Vector2>) {
			return { op(first.x, rest.x...), op(first.y, rest.y...) };
		} else if constexpr (std::is_same_v<T, Vector3>) {
			return { op(first.x, rest.x...), op(first.y, rest.y...), op(first.z, rest.z...) };
		} else {
			static_assert(std::is_same_v<T, Vector4>, "float / Vector2 / Vector3 / Vector4 のどれかを渡す");
			return { op(first.x, rest.x...), op(first.y, rest.y...), op(first.z, rest.z...), op(first.w, rest.w...) };
		}
	}
}

/// <summary>成分ごとの足し算（Vector2 / Vector4。Vector3 は上の Add）</summary>
/// <param name="a">値</param>
/// <param name="b">値</param>
/// <returns>a + b</returns>
template<class T>
inline T Add(const T& a, const T& b) { return MathDetail::ComponentWise([](float x, float y) { return x + y; }, a, b); }

/// <summary>成分ごとの引き算（Vector2 / Vector4。Vector3 は上の Subtract）</summary>
/// <param name="a">値</param>
/// <param name="b">値</param>
/// <returns>a - b</returns>
template<class T>
inline T Subtract(const T& a, const T& b) { return MathDetail::ComponentWise([](float x, float y) { return x - y; }, a, b); }

/// <summary>成分ごとに定数倍する（Vector2 / Vector4。Vector3 は上の Scale）</summary>
/// <param name="v">値</param>
/// <param name="s">倍率</param>
/// <returns>v * s</returns>
template<class T>
inline T Scale(const T& v, float s) { return MathDetail::ComponentWise([s](float x) { return x * s; }, v); }

/// <summary>内積（Vector2 / Vector4。Vector3 は上の Dot）</summary>
/// <param name="a">値</param>
/// <param name="b">値</param>
/// <returns>内積</returns>
template<class T>
inline float Dot(const T& a, const T& b) {
	if constexpr (std::is_same_v<T, Vector2>) {
		return a.x * b.x + a.y * b.y;
	} else {
		static_assert(std::is_same_v<T, Vector4>, "Vector2 / Vector4 のどちらかを渡す");
		return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
	}
}

/// <summary>線形補間（a + (b - a) * t）</summary>
/// <param name="a">t=0 の値</param>
/// <param name="b">t=1 の値</param>
/// <param name="t">進み具合（クランプしない）</param>
/// <returns>補間した値</returns>
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }

/// <summary>成分ごとの線形補間（Vector2 / Vector3 / Vector4。位置・色など）</summary>
/// <param name="a">t=0 の値</param>
/// <param name="b">t=1 の値</param>
/// <param name="t">進み具合（クランプしない）</param>
/// <returns>補間した値</returns>
template<class T>
inline T Lerp(const T& a, const T& b, float t) {
	return MathDetail::ComponentWise([t](float x, float y) { return Lerp(x, y, t); }, a, b);
}

/// <summary>Catmull-Rom 補間（張り 0.5）。p1→p2 の間を、前後の p0・p3 でなめらかにつなぐ</summary>
/// <param name="p0">p1 の 1 つ前の点</param>
/// <param name="p1">t=0 の点</param>
/// <param name="p2">t=1 の点</param>
/// <param name="p3">p2 の 1 つ後の点</param>
/// <param name="t">進み具合（0〜1）</param>
/// <returns>補間した値</returns>
inline float CatmullRom(float p0, float p1, float p2, float p3, float t) {
	// 張り 0.5 の Catmull-Rom を t の 3 次式に展開した係数
	constexpr float kHalf = 0.5f;
	constexpr float kTwo = 2.0f;
	constexpr float kThree = 3.0f;
	constexpr float kFour = 4.0f;
	constexpr float kFive = 5.0f;
	const float t2 = t * t;
	const float t3 = t2 * t;
	return kHalf * ((kTwo * p1) + (-p0 + p2) * t
		+ (kTwo * p0 - kFive * p1 + kFour * p2 - p3) * t2
		+ (-p0 + kThree * p1 - kThree * p2 + p3) * t3);
}

/// <summary>Catmull-Rom 補間。ただし p1 と p2 がほぼ同じ区間は p1 のまま（止まっている区間で行き過ぎない）</summary>
/// <param name="p0">p1 の 1 つ前の点</param>
/// <param name="p1">t=0 の点</param>
/// <param name="p2">t=1 の点</param>
/// <param name="p3">p2 の 1 つ後の点</param>
/// <param name="t">進み具合（0〜1）</param>
/// <param name="minSegmentDelta">p2 - p1 の大きさがこれ未満なら止まっている区間とみなす</param>
/// <returns>補間した値</returns>
inline float CatmullRomHoldFlat(float p0, float p1, float p2, float p3, float t, float minSegmentDelta) {
	if (std::fabs(p2 - p1) < minSegmentDelta) {
		return p1;
	}
	return CatmullRom(p0, p1, p2, p3, t);
}

/// <summary>成分ごとの Catmull-Rom 補間（Vector2 / Vector3 / Vector4）</summary>
/// <param name="p0">p1 の 1 つ前の点</param>
/// <param name="p1">t=0 の点</param>
/// <param name="p2">t=1 の点</param>
/// <param name="p3">p2 の 1 つ後の点</param>
/// <param name="t">進み具合（0〜1）</param>
/// <returns>補間した値</returns>
template<class T>
inline T CatmullRom(const T& p0, const T& p1, const T& p2, const T& p3, float t) {
	return MathDetail::ComponentWise([t](float a, float b, float c, float d) { return CatmullRom(a, b, c, d, t); }, p0, p1, p2, p3);
}
/// <summary>位置・前方向・上方向のめやす・拡大率から、その向きを向くワールド行列を作る（+Z を forward に合わせる）</summary>
/// <param name="pos">位置</param>
/// <param name="forward">前方向（長さ不問）</param>
/// <param name="upHint">上方向のめやす（forward と平行でなければよい）</param>
/// <param name="scale">3 軸そろえた拡大率</param>
/// <returns>ワールド行列</returns>
inline Matrix4x4 MakeLookWorldMatrix(const Vector3& pos, const Vector3& forward, const Vector3& upHint, float scale) {
	// 正規化で長さ 0 とみなす長さ
	constexpr float kMinLength = 1e-5f;
	constexpr Vector3 kForwardAxis{ 0.0f, 0.0f, 1.0f };
	constexpr Vector3 kRightAxis{ 1.0f, 0.0f, 0.0f };
	const Vector3 f = SafeNormalize(forward, kForwardAxis, kMinLength);
	const Vector3 r = SafeNormalize(Cross(upHint, f), kRightAxis, kMinLength);
	const Vector3 u = Cross(f, r);
	Matrix4x4 m = MakeIdentity4x4();
	m.m[0][0] = r.x * scale; m.m[0][1] = r.y * scale; m.m[0][2] = r.z * scale;
	m.m[1][0] = u.x * scale; m.m[1][1] = u.y * scale; m.m[1][2] = u.z * scale;
	m.m[2][0] = f.x * scale; m.m[2][1] = f.y * scale; m.m[2][2] = f.z * scale;
	m.m[3][0] = pos.x; m.m[3][1] = pos.y; m.m[3][2] = pos.z;
	return m;
}

/// <summary>2 点の距離</summary>
/// <param name="a">点</param>
/// <param name="b">点</param>
/// <returns>距離</returns>
inline float Distance(const Vector3& a, const Vector3& b) { return Length(Subtract(a, b)); }

/// <summary>向きのベクトルを行列で回す（行ベクトル規約。平行移動は効かせない）</summary>
/// <param name="v">向き</param>
/// <param name="m">行列</param>
/// <returns>回した向き</returns>
inline Vector3 TransformDirection(const Vector3& v, const Matrix4x4& m) {
	return {
		v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
		v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
		v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] };
}

/// <summary>行列の平行移動の成分（3 行目）を取り出す</summary>
/// <param name="m">行列</param>
/// <returns>位置</returns>
inline Vector3 MatrixTranslation(const Matrix4x4& m) {
	// 行ベクトル規約で平行移動が入っている行
	constexpr int kTranslationRow = 3;
	return MatrixRow(m, kTranslationRow);
}

/// <summary>平行移動だけの行列を作る</summary>
/// <param name="translate">平行移動</param>
/// <returns>平行移動行列</returns>
inline Matrix4x4 MakeTranslateMatrix(const Vector3& translate) {
	Matrix4x4 m = MakeIdentity4x4();
	m.m[3][0] = translate.x;
	m.m[3][1] = translate.y;
	m.m[3][2] = translate.z;
	return m;
}

/// <summary>単位ベクトルの軸まわりに回す（ロドリゲスの回転公式）</summary>
/// <param name="v">回すベクトル</param>
/// <param name="unitAxis">回転軸（長さ 1）</param>
/// <param name="angle">角度 [ラジアン]</param>
/// <returns>回したベクトル</returns>
inline Vector3 RotateAroundUnitAxis(const Vector3& v, const Vector3& unitAxis, float angle) {
	const float c = std::cos(angle);
	const float s = std::sin(angle);
	return Add(Add(Scale(v, c), Scale(Cross(unitAxis, v), s)), Scale(unitAxis, Dot(unitAxis, v) * (1.0f - c)));
}

/// <summary>軸まわりに回す（軸は長さ不問。ほぼ 0 なら回さない）</summary>
/// <param name="v">回すベクトル</param>
/// <param name="axis">回転軸</param>
/// <param name="angle">角度 [ラジアン]</param>
/// <param name="minAxisLength">軸の長さがこれ未満なら回さない</param>
/// <returns>回したベクトル</returns>
inline Vector3 RotateAroundAxis(const Vector3& v, const Vector3& axis, float angle, float minAxisLength) {
	const float length = Length(axis);
	if (length < minAxisLength) {
		return v;
	}
	return RotateAroundUnitAxis(v, Scale(axis, 1.0f / length), angle);
}

/// <summary>軸に垂直な成分だけを残して正規化する</summary>
/// <param name="v">ベクトル</param>
/// <param name="axis">軸（長さ 1）</param>
/// <param name="fallback">垂直な成分がほぼ 0 の時に返す向き</param>
/// <returns>軸に垂直な単位ベクトル</returns>
inline Vector3 PerpendicularTo(const Vector3& v, const Vector3& axis, const Vector3& fallback) {
	return SafeNormalize(Subtract(v, Scale(axis, Dot(v, axis))), fallback);
}

/// <summary>Y 軸まわりに回す（+Z を +X へ向ける向きが正）</summary>
/// <param name="v">ベクトル</param>
/// <param name="yaw">角度 [ラジアン]</param>
/// <returns>回したベクトル</returns>
inline Vector3 RotateYaw(const Vector3& v, float yaw) {
	const float c = std::cos(yaw);
	const float s = std::sin(yaw);
	return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c };
}

/// <summary>オイラー角（Object3D と同じ回転順）で回す</summary>
/// <param name="v">ベクトル</param>
/// <param name="rotate">オイラー角 [ラジアン]</param>
/// <returns>回したベクトル</returns>
inline Vector3 RotateByEuler(const Vector3& v, const Vector3& rotate) {
	const Matrix4x4 m = MakeAffineMatrix(Transform{ { 1.0f, 1.0f, 1.0f }, rotate, { 0.0f, 0.0f, 0.0f } });
	return TransformMatrix(v, m);
}

/// <summary>色の色相を回す（RGB を灰色の軸 (1,1,1) まわりに回す。GPU 版 UpdateParticle.CS.hlsl の HueRotate と同じ式）</summary>
/// <param name="color">色（a はそのまま）</param>
/// <param name="angle">角度 [ラジアン]</param>
/// <returns>色相を回した色</returns>
inline Vector4 HueRotate(const Vector4& color, float angle) {
	// 灰色の軸 (1,1,1) / √3
	constexpr float kGrayAxis = 0.57735026f;
	const Vector3 rgb = RotateAroundUnitAxis({ color.x, color.y, color.z }, { kGrayAxis, kGrayAxis, kGrayAxis }, angle);
	return { rgb.x, rgb.y, rgb.z, color.w };
}

/// <summary>値を刻み幅の倍数にそろえる</summary>
/// <param name="v">値</param>
/// <param name="step">刻み幅（0 以下ならそろえない）</param>
/// <returns>そろえた値</returns>
inline float SnapTo(float v, float step) {
	if (step <= 0.0f) {
		return v;
	}
	return std::round(v / step) * step;
}

/// <summary>中心値のまわりを cos で揺れる値（点滅など）</summary>
/// <param name="time">時間 [秒]</param>
/// <param name="hz">1 秒あたりの回数</param>
/// <param name="mid">中心値</param>
/// <param name="amplitude">振れ幅</param>
/// <returns>mid + amplitude * cos(2π hz time)</returns>
inline float CosineWave(float time, float hz, float mid, float amplitude) {
	return mid + amplitude * std::cos(time * hz * kTwoPi);
}

/// <summary>三角形がつぶれているか（面積がほぼ 0 か）</summary>
/// <param name="a">頂点</param>
/// <param name="b">頂点</param>
/// <param name="c">頂点</param>
/// <param name="areaEpsSq">外積の長さの 2 乗がこれ以下ならつぶれている</param>
/// <returns>つぶれていれば true</returns>
inline bool IsDegenerateTriangle(const Vector3& a, const Vector3& b, const Vector3& c, float areaEpsSq) {
	return LengthSquared(Cross(Subtract(b, a), Subtract(c, a))) <= areaEpsSq;
}

/// <summary>三角形の上で点に一番近い点（Ericson『Real-Time Collision Detection』5.1.5）</summary>
/// <param name="p">点</param>
/// <param name="a">頂点</param>
/// <param name="b">頂点</param>
/// <param name="c">頂点</param>
/// <returns>三角形上の最近点</returns>
Vector3 ClosestPointOnTriangle(const Vector3& p, const Vector3& a, const Vector3& b, const Vector3& c);

/// <summary>2 本の線分の最近点どうしの距離の 2 乗</summary>
/// <param name="p1">線分 1 の始点</param>
/// <param name="q1">線分 1 の終点</param>
/// <param name="p2">線分 2 の始点</param>
/// <param name="q2">線分 2 の終点</param>
/// <param name="s">線分 1 上の最近点の位置（0〜1）を返す</param>
/// <returns>距離の 2 乗</returns>
float ClosestSegmentSegment(const Vector3& p1, const Vector3& q1, const Vector3& p2, const Vector3& q2, float& s);

/// <summary>軸と角度から回転行列を作る（行ベクトル規約）</summary>
/// <param name="unitAxis">回転軸（長さ 1）</param>
/// <param name="angle">角度 [ラジアン]</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateAxisAngleMatrix(const Vector3& unitAxis, float angle);

/// <summary>回転行列から X→Y→Z 順のオイラー角を取り出す（真上・真下を向く時は Z を 0 にする）</summary>
/// <param name="m">回転行列</param>
/// <returns>オイラー角 [ラジアン]</returns>
Vector3 EulerXYZFromMatrix(const Matrix4x4& m);

/// <summary>3 次ベジェ曲線の点（float / Vector2 / Vector3 / Vector4）</summary>
/// <param name="p">制御点 4 つ</param>
/// <param name="u">曲線の位置（0〜1）</param>
/// <returns>曲線上の点</returns>
template<class T>
inline T CubicBezier(const T (&p)[4], float u) {
	// (1-u)^3, 3(1-u)^2 u, 3(1-u)u^2, u^3 の 3
	constexpr float kBinomial = 3.0f;
	const float v = 1.0f - u;
	const float a = v * v * v, b = kBinomial * v * v * u, c = kBinomial * v * u * u, d = u * u * u;
	return MathDetail::ComponentWise([=](float p0, float p1, float p2, float p3) { return a * p0 + b * p1 + c * p2 + d * p3; },
		p[0], p[1], p[2], p[3]);
}

/// <summary>3 次ベジェ曲線の接線（u での微分。正規化しない）</summary>
/// <param name="p">制御点 4 つ</param>
/// <param name="u">曲線の位置（0〜1）</param>
/// <returns>接線</returns>
template<class T>
inline T CubicBezierTangent(const T (&p)[4], float u) {
	// 3(1-u)^2, 6(1-u)u, 3u^2 の 3 と 6
	constexpr float kBinomial = 3.0f;
	constexpr float kMid = 6.0f;
	const float v = 1.0f - u;
	const float a = kBinomial * v * v, b = kMid * v * u, c = kBinomial * u * u;
	return MathDetail::ComponentWise([=](float p0, float p1, float p2, float p3) { return a * (p1 - p0) + b * (p2 - p1) + c * (p3 - p2); },
		p[0], p[1], p[2], p[3]);
}

/// <summary>UV のずらし量を風で流す（UV は 1 で 1 周なので 0〜1 に折り返す）</summary>
/// <param name="offset">今のずらし量</param>
/// <param name="wind">風 [m/s]</param>
/// <param name="scale">UV 1 周あたりの長さ [m]</param>
/// <param name="deltaTime">経過時間 [秒]</param>
/// <returns>流したずらし量</returns>
inline Vector2 ScrollUv(Vector2 offset, Vector2 wind, float scale, float deltaTime) {
	return { Wrap01(offset.x - wind.x / scale * deltaTime), Wrap01(offset.y - wind.y / scale * deltaTime) };
}

} // namespace ArcanaEngine
