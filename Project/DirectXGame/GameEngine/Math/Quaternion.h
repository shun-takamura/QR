#pragma once
#include "MathUtility.h"

namespace ArcanaEngine {

// クオータニオン（回転を表す4要素）
struct Quaternion {
    float x, y, z, w;
};

// =====================================
// クオータニオンの基本演算
// =====================================

/// <summary>単位クオータニオン（回転なし）</summary>
/// <returns>(0, 0, 0, 1)</returns>
Quaternion IdentityQuaternion();

/// <summary>長さ 1 にする</summary>
/// <param name="q">クオータニオン</param>
/// <returns>正規化したクオータニオン（長さ 0 なら単位クオータニオン）</returns>
Quaternion Normalize(const Quaternion& q);

/// <summary>4 成分の内積（Slerp で使う）</summary>
/// <param name="a">左辺</param>
/// <param name="b">右辺</param>
/// <returns>内積</returns>
float Dot(const Quaternion& a, const Quaternion& b);

/// <summary>クオータニオン同士の積（q1 * q2。q2 の回転の後に q1 の回転をかける合成）</summary>
/// <param name="q1">左辺</param>
/// <param name="q2">右辺</param>
/// <returns>積</returns>
Quaternion Multiply(const Quaternion& q1, const Quaternion& q2);

// =====================================
// 補間
// =====================================

/// <summary>球面線形補間。内積が負なら最短経路になるよう q2 を反転し、ほぼ同じ向きなら線形補間して正規化する</summary>
/// <param name="q1">t=0 の回転</param>
/// <param name="q2">t=1 の回転</param>
/// <param name="t">進み具合（0.0〜1.0）</param>
/// <returns>補間した回転</returns>
Quaternion Slerp(const Quaternion& q1, const Quaternion& q2, float t);

// =====================================
// 生成
// =====================================

/// <summary>軸と角度からクオータニオンを作る（軸は内部で正規化する）</summary>
/// <param name="axis">回転軸</param>
/// <param name="angle">回転角 [ラジアン]</param>
/// <returns>クオータニオン</returns>
Quaternion MakeRotateAxisAngleQuaternion(const Vector3& axis, float angle);

/// <summary>オイラー角（Z*Y*X 順）からクオータニオンを作る。MakeRotateMatrix(Vector3) と同じ合成順</summary>
/// <param name="euler">オイラー角 [ラジアン]</param>
/// <returns>クオータニオン</returns>
Quaternion QuaternionFromEuler(const Vector3& euler);

/// <summary>軸ごとの回転クオータニオンを qx・qy・qz の順に掛ける（X→Y→Z 順に回すオイラー角）</summary>
/// <param name="euler">オイラー角 [ラジアン]</param>
/// <returns>クオータニオン</returns>
Quaternion QuaternionFromEulerAxes(const Vector3& euler);

/// <summary>正規直交基底（行ベクトル規約の回転行列の 3 行）からクオータニオンを作る</summary>
/// <param name="x">0 行目（右）</param>
/// <param name="y">1 行目（上）</param>
/// <param name="z">2 行目（前）</param>
/// <returns>クオータニオン</returns>
Quaternion QuaternionFromRows(const Vector3& x, const Vector3& y, const Vector3& z);

/// <summary>
/// クオータニオンをオイラー角（x=pitch / y=yaw / z=roll）にする。
/// MakeRotateMatrix(Vector3)=Rz*Ry*Rx の逆抽出。yaw=±90°近傍(ジンバル)では roll=0 に固定
/// </summary>
/// <param name="q">クオータニオン（正規化済み）</param>
/// <returns>オイラー角 [ラジアン]</returns>
Vector3 EulerFromQuaternion(const Quaternion& q);

// =====================================
// 行列との連携
// =====================================

/// <summary>クオータニオンから回転行列を作る（行ベクトル規約）</summary>
/// <param name="q">クオータニオン（正規化済み）</param>
/// <returns>回転行列</returns>
Matrix4x4 MakeRotateMatrix(const Quaternion& q);

/// <summary>拡縮 → 回転 → 平行移動の順のアフィン変換行列を作る（Transform 版の MakeAffineMatrix のクオータニオン版）</summary>
/// <param name="scale">拡縮</param>
/// <param name="rotate">回転</param>
/// <param name="translate">平行移動</param>
/// <returns>アフィン変換行列</returns>
Matrix4x4 MakeAffineMatrix(const Vector3& scale, const Quaternion& rotate, const Vector3& translate);

/// <summary>
/// ローカル Y を進む向き、ローカル X を span（進む向きに直交させた物）に向ける回転を作る。
/// MakeRotateMatrix(オイラー角)＝Rz·Ry·Rx と MakeAffineMatrix＝Rx·Ry·Rz では同じオイラー角でも向きがずれる（回転順の罠）ので、
/// Rz·Ry·Rx 用のオイラー角と、クォータニオンの両方を返す
/// </summary>
/// <param name="span">ローカル X に近づける軸（使った軸をここへ書き戻す）</param>
/// <param name="forward">進む向き（正規化済み）</param>
/// <param name="outEuler">Rz·Ry·Rx のオイラー角</param>
/// <param name="outQuat">クォータニオン</param>
/// <returns>向きが決まれば true（span と進む向きが平行なら false）</returns>
bool EulerFromSpanAndForward(Vector3& span, const Vector3& forward, Vector3& outEuler, Quaternion& outQuat);

/// <summary>from の向きを to へ回すオイラー角（最短の回転）</summary>
/// <param name="from">回す前の向き（長さ 1）</param>
/// <param name="to">向けたい向き（長さ不問）</param>
/// <param name="alignedCos">from と to の内積がこれを超えたら回さない</param>
/// <param name="fallbackAxis">回転軸が決まらない（真逆を向く）時の軸</param>
/// <param name="minAxisLength">回転軸の長さがこれ以下なら fallbackAxis を使う</param>
/// <returns>オイラー角 [ラジアン]</returns>
Vector3 EulerRotatingFromTo(const Vector3& from, const Vector3& to, float alignedCos, const Vector3& fallbackAxis, float minAxisLength);

} // namespace ArcanaEngine
