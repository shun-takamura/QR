#pragma once
#include <algorithm>

namespace ArcanaEngine {

namespace Easing {

    // イージングの種類
    enum class Type {
        kLinear,
        kEaseOutCubic,
    };

    /// <summary>そのまま返す（等速）</summary>
    /// <param name="t">進み具合（0.0〜1.0）</param>
    /// <returns>t</returns>
    float Linear(float t);
    /// <summary>1 - (1-t)^3。最後にゆっくり止まる</summary>
    /// <param name="t">進み具合（0.0〜1.0）</param>
    /// <returns>イージング後の値（0.0〜1.0）</returns>
    float EaseOutCubic(float t);

    /// <summary>0〜1 に収める</summary>
    /// <param name="t">値</param>
    /// <returns>0〜1 の値</returns>
    inline float Clamp01(float t) { return (std::clamp)(t, 0.0f, 1.0f); }

    /// <summary>0〜1 に収めてから 1 - (1-t)^3 を掛ける</summary>
    /// <param name="t">進み具合（0〜1 の外は端に収める）</param>
    /// <returns>イージング後の値（0.0〜1.0）</returns>
    inline float EaseOutCubic01(float t) { return EaseOutCubic(Clamp01(t)); }

    /// <summary>1 - (1-t)^2。最後にゆっくり止まる（クランプしない）</summary>
    /// <param name="t">進み具合（0〜1）</param>
    /// <returns>イージング後の値</returns>
    inline float EaseOutQuad(float t) {
        const float u = 1.0f - t;
        return 1.0f - u * u;
    }

    /// <summary>終端で少しだけ行き過ぎて戻る ease-out-back（クランプしない）</summary>
    /// <param name="t">進み具合（0〜1）</param>
    /// <returns>補間した値（途中で 1 を少し超える）</returns>
    inline float EaseOutBack(float t) {
        // 行き過ぎの強さ（一般的な ease-out-back の値）
        constexpr float kOvershoot = 1.70158f;
        const float c3 = kOvershoot + 1.0f;
        const float u = t - 1.0f;
        return 1.0f + c3 * u * u * u + kOvershoot * u * u;
    }

    /// <summary>始めは等速（傾き 1）、終わりは止まる（傾き 0）。t + t^2 - t^3</summary>
    /// <param name="t">進み具合（0〜1 の外は端に収める）</param>
    /// <returns>写像した値（0〜1）</returns>
    inline float EaseOutKeepStart01(float t) {
        t = Clamp01(t);
        return t + t * t - t * t * t;
    }

    /// <summary>0〜1 に収めてから 3t^2 - 2t^3 を掛ける。始めと終わりがゆっくり</summary>
    /// <param name="t">進み具合（0〜1 の外は端に収める）</param>
    /// <returns>イージング後の値（0.0〜1.0）</returns>
    inline float SmoothStep01(float t) {
        // 3t^2 - 2t^3 の係数
        constexpr float kSquareCoef = 3.0f;
        constexpr float kCubeCoef = 2.0f;
        t = Clamp01(t);
        return t * t * (kSquareCoef - kCubeCoef * t);
    }

    /// <summary>0〜1 に収めてから 6t^5 - 15t^4 + 10t^3 を掛ける。SmoothStep01 より始めと終わりがなめらか</summary>
    /// <param name="t">進み具合（0〜1 の外は端に収める）</param>
    /// <returns>イージング後の値（0.0〜1.0）</returns>
    inline float SmootherStep01(float t) {
        // 6t^5 - 15t^4 + 10t^3 の係数
        constexpr float kQuinticCoef = 6.0f;
        constexpr float kQuarticCoef = 15.0f;
        constexpr float kCubicCoef = 10.0f;
        t = Clamp01(t);
        return t * t * t * (t * (t * kQuinticCoef - kQuarticCoef) + kCubicCoef);
    }

    /// <summary>経過時間を長さに対する進み具合にする</summary>
    /// <param name="time">経過 [秒]</param>
    /// <param name="duration">長さ [秒]</param>
    /// <returns>0〜1。長さが 0 以下なら 1</returns>
    inline float Progress01(float time, float duration) {
        return (duration > 0.0f) ? Clamp01(time / duration) : 1.0f;
    }

    /// <summary>edge0〜edge1 の間をなめらかに 0〜1 へ補間する（HLSL の smoothstep と同じ）</summary>
    /// <param name="edge0">0 になる値</param>
    /// <param name="edge1">1 になる値</param>
    /// <param name="x">値</param>
    /// <param name="minRange">edge1 - edge0 の下限（0 割りを防ぐ）</param>
    /// <returns>0〜1 の値</returns>
    inline float SmoothStep(float edge0, float edge1, float x, float minRange) {
        return SmoothStep01((x - edge0) / (std::max)(edge1 - edge0, minRange));
    }

    // SpanProgress01 で「長さ 0」とみなす長さの既定値 [秒]
    inline constexpr float kDefaultMinSpanLength = 1e-4f;

    /// <summary>区間 [start, start + length] の中での進み具合を求める</summary>
    /// <param name="time">今の時刻 [秒]</param>
    /// <param name="start">区間の始まり [秒]</param>
    /// <param name="length">区間の長さ [秒]</param>
    /// <param name="minLength">これ以下の長さは 0 とみなし、start を過ぎたら 1 にする</param>
    /// <returns>0〜1</returns>
    inline float SpanProgress01(float time, float start, float length, float minLength = kDefaultMinSpanLength) {
        if (length <= minLength) {
            return time >= start ? 1.0f : 0.0f;
        }
        return Clamp01((time - start) / length);
    }

    /// <summary>種類に対応するイージングを掛ける</summary>
    /// <param name="type">イージングの種類</param>
    /// <param name="t">進み具合（0.0〜1.0）</param>
    /// <returns>イージング後の値（知らない種類なら t のまま）</returns>
    float Apply(Type type, float t);

}

} // namespace ArcanaEngine
