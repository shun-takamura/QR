#include "Gizmo.h"
#include "IImGuiEditable.h"
#include "Camera.h"
#include "MathUtility.h"
#include <cmath>

namespace ArcanaEngine {

namespace {
    // クリップ空間の w がこれ以下ならカメラの後ろとみなす
    constexpr float kMinClipW = 0.0001f;
    // スクリーン上の長さの 2 乗がこれ以下なら長さ 0 とみなす [px^2]
    constexpr float kMinLengthSq = 0.0001f;
    // 中央ハンドル（自由移動）を表す軸の番号（0=X, 1=Y, 2=Z の次）
    constexpr int kCenterAxis = 3;
    // 軸の先端の丸の半径 [px]
    constexpr float kAxisTipRadius = 5.0f;
    // 中央ハンドルの色（白）
    constexpr ImU32 kCenterColor = IM_COL32(255, 255, 255, 255);
    // 軸の色（X=赤・Y=緑・Z=青）
    constexpr ImU32 kAxisColors[kAxisCount] = {
        IM_COL32(255, 60, 60, 255),
        IM_COL32(60, 220, 60, 255),
        IM_COL32(60, 130, 255, 255),
    };
    // マウスが乗っている・ドラッグ中の軸の色（黄）
    constexpr ImU32 kHoverColor = IM_COL32(255, 255, 60, 255);

    /// <summary>同次座標の 4 成分（クリップ空間用）</summary>
    struct Vec4 { float x, y, z, w; };
    /// <summary>行ベクトル (v, w) と 4x4 行列の積</summary>
    /// <param name="v">xyz</param>
    /// <param name="w">w</param>
    /// <param name="m">行列</param>
    /// <returns>クリップ空間の座標</returns>
    Vec4 MulRowVec4Mat4(const Vector3& v, float w, const Matrix4x4& m) {
        Vec4 r;
        r.x = v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + w * m.m[3][0];
        r.y = v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + w * m.m[3][1];
        r.z = v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + w * m.m[3][2];
        r.w = v.x * m.m[0][3] + v.y * m.m[1][3] + v.z * m.m[2][3] + w * m.m[3][3];
        return r;
    }

}

bool Gizmo::WorldToScreen(const Vector3& worldPos, const Matrix4x4& viewProj,
                          ImVec2 imagePos, ImVec2 imageSize, ImVec2& outScreen) {
    Vec4 clip = MulRowVec4Mat4(worldPos, 1.0f, viewProj);
    if (clip.w <= kMinClipW) { // カメラ後方
        return false;
    }

    float ndcX = clip.x / clip.w;
    float ndcY = clip.y / clip.w;

    outScreen.x = imagePos.x + (ndcX + 1.0f) * 0.5f * imageSize.x;
    outScreen.y = imagePos.y + (1.0f - ndcY) * 0.5f * imageSize.y;
    return true;
}

float Gizmo::DistancePointToLineSegment(ImVec2 p, ImVec2 a, ImVec2 b) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float lenSq = dx * dx + dy * dy;
    if (lenSq < kMinLengthSq) {
        float ddx = p.x - a.x, ddy = p.y - a.y;
        return std::sqrt(ddx * ddx + ddy * ddy);
    }
    float t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / lenSq;
    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    float closestX = a.x + t * dx;
    float closestY = a.y + t * dy;
    float ddx = p.x - closestX, ddy = p.y - closestY;
    return std::sqrt(ddx * ddx + ddy * ddy);
}

void Gizmo::Draw(IImGuiEditable* selected, const Camera* camera,
                 ImVec2 imagePos, ImVec2 imageSize) {
    if (!selected || !camera) {
        return;
    }

    // ギズモ対応オブジェクトかチェック（Translate へのポインタを取得）
    Vector3* translatePtr = selected->GetEditableTranslate();
    if (!translatePtr) {
        return;
    }

    Vector3 origin = *translatePtr;
    const Matrix4x4& viewProj = camera->GetViewProjectionMatrix();

    // 各軸の先端ワールド座標
    Vector3 axisEndWorld[3] = {
        { origin.x + kHandleLength, origin.y, origin.z }, // X
        { origin.x, origin.y + kHandleLength, origin.z }, // Y
        { origin.x, origin.y, origin.z + kHandleLength }, // Z
    };

    // スクリーン座標に変換
    ScreenAxes axes;
    if (!WorldToScreen(origin, viewProj, imagePos, imageSize, axes.origin)) {
        return;
    }
    for (int i = 0; i < kAxisCount; ++i) {
        axes.visible[i] = WorldToScreen(axisEndWorld[i], viewProj, imagePos, imageSize, axes.axisEnd[i]);
    }

    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mousePos = io.MousePos;

    // ホバー判定（ドラッグ中は無視）
    const int hoverAxis = (activeAxis_ < 0) ? FindHoverAxis(mousePos, axes) : -1;

    DrawHandles(axes, hoverAxis);

    // ドラッグ開始
    if (activeAxis_ < 0 && hoverAxis >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        BeginDrag(hoverAxis, mousePos, origin, camera);
    }

    // ドラッグ中
    if (activeAxis_ >= 0) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            ImVec2 mouseDelta = ImVec2(
                mousePos.x - dragStartMousePos_.x,
                mousePos.y - dragStartMousePos_.y
            );
            Vector3 newPos{};
            const bool moved = (activeAxis_ == kCenterAxis)
                ? DragFree(mouseDelta, viewProj, imagePos, imageSize, newPos)
                : DragAlongAxis(mouseDelta, viewProj, imagePos, imageSize, newPos);
            if (moved) {
                *translatePtr = newPos;
            }
        } else {
            // ドラッグ終了
            activeAxis_ = -1;
        }
    }
}

int Gizmo::FindHoverAxis(ImVec2 mousePos, const ScreenAxes& axes) {
    // 中央ハンドル（白円）を最優先でヒット判定し、軸ハンドルは外側にある分だけを扱う
    float dxc = mousePos.x - axes.origin.x;
    float dyc = mousePos.y - axes.origin.y;
    float distCenter = std::sqrt(dxc * dxc + dyc * dyc);
    if (distCenter < kCenterRadius + kHandleHitThreshold * 0.5f) {
        return kCenterAxis;  // 中央 = 自由移動
    }
    int hoverAxis = -1;
    float minDist = kHandleHitThreshold;
    for (int i = 0; i < kAxisCount; ++i) {
        if (!axes.visible[i]) {
            continue;
        }
        float dist = DistancePointToLineSegment(mousePos, axes.origin, axes.axisEnd[i]);
        if (dist < minDist) {
            minDist = dist;
            hoverAxis = i;
        }
    }
    return hoverAxis;
}

void Gizmo::DrawHandles(const ScreenAxes& axes, int hoverAxis) const {
    // ImGuiの描画リスト（最前面）
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    for (int i = 0; i < kAxisCount; ++i) {
        if (!axes.visible[i]) {
            continue;
        }
        ImU32 col = kAxisColors[i];
        if (i == hoverAxis || i == activeAxis_) {
            col = kHoverColor;
        }
        drawList->AddLine(axes.origin, axes.axisEnd[i], col, kHandleThickness);
        drawList->AddCircleFilled(axes.axisEnd[i], kAxisTipRadius, col);
    }
    // 中央の白円（hover/drag 中は黄色）
    ImU32 centerCol = kCenterColor;
    if (hoverAxis == kCenterAxis || activeAxis_ == kCenterAxis) {
        centerCol = kHoverColor;
    }
    drawList->AddCircleFilled(axes.origin, kCenterRadius, centerCol);
}

void Gizmo::BeginDrag(int axis, ImVec2 mousePos, const Vector3& origin, const Camera* camera) {
    activeAxis_ = axis;
    dragStartMousePos_ = mousePos;
    dragStartTranslate_ = origin;

    // 自由移動の場合のみカメラ基底をキャッシュ（ドラッグ中固定）
    if (activeAxis_ == kCenterAxis) {
        Vector3 camForward = camera->GetForward();
        Vector3 camUp = camera->GetUp();
        Vector3 right = Normalize(Cross(camUp, camForward));
        Vector3 up = Cross(camForward, right);
        dragCameraRight_ = right;
        dragCameraUp_ = up;
    }
}

bool Gizmo::DragFree(ImVec2 mouseDelta, const Matrix4x4& viewProj, ImVec2 imagePos, ImVec2 imageSize, Vector3& outPos) {
    // 自由移動：カメラ右・上ベクトルでスクリーンプレーン投影
    ImVec2 startOriginScreen, rightTipScreen, upTipScreen;
    Vector3 rightTipWorld = {
        dragStartTranslate_.x + dragCameraRight_.x,
        dragStartTranslate_.y + dragCameraRight_.y,
        dragStartTranslate_.z + dragCameraRight_.z
    };
    Vector3 upTipWorld = {
        dragStartTranslate_.x + dragCameraUp_.x,
        dragStartTranslate_.y + dragCameraUp_.y,
        dragStartTranslate_.z + dragCameraUp_.z
    };
    if (!WorldToScreen(dragStartTranslate_, viewProj, imagePos, imageSize, startOriginScreen) ||
        !WorldToScreen(rightTipWorld, viewProj, imagePos, imageSize, rightTipScreen) ||
        !WorldToScreen(upTipWorld, viewProj, imagePos, imageSize, upTipScreen)) {
        return false;
    }

    ImVec2 rightDir2D = ImVec2(
        rightTipScreen.x - startOriginScreen.x,
        rightTipScreen.y - startOriginScreen.y);
    ImVec2 upDir2D = ImVec2(
        upTipScreen.x - startOriginScreen.x,
        upTipScreen.y - startOriginScreen.y);

    float rightLenSq = rightDir2D.x * rightDir2D.x + rightDir2D.y * rightDir2D.y;
    float upLenSq = upDir2D.x * upDir2D.x + upDir2D.y * upDir2D.y;

    float worldDxRight = (rightLenSq > kMinLengthSq)
        ? (mouseDelta.x * rightDir2D.x + mouseDelta.y * rightDir2D.y) / rightLenSq
        : 0.0f;
    float worldDyUp = (upLenSq > kMinLengthSq)
        ? (mouseDelta.x * upDir2D.x + mouseDelta.y * upDir2D.y) / upLenSq
        : 0.0f;

    outPos = {
        dragStartTranslate_.x + dragCameraRight_.x * worldDxRight + dragCameraUp_.x * worldDyUp,
        dragStartTranslate_.y + dragCameraRight_.y * worldDxRight + dragCameraUp_.y * worldDyUp,
        dragStartTranslate_.z + dragCameraRight_.z * worldDxRight + dragCameraUp_.z * worldDyUp,
    };
    return true;
}

bool Gizmo::DragAlongAxis(ImVec2 mouseDelta, const Matrix4x4& viewProj, ImVec2 imagePos, ImVec2 imageSize, Vector3& outPos) {
    // 軸拘束移動
    Vector3 axisDir = { 0, 0, 0 };
    if (activeAxis_ == 0) {
        axisDir.x = 1.0f;
    } else if (activeAxis_ == 1) {
        axisDir.y = 1.0f;
    } else {
        axisDir.z = 1.0f;
    }

    ImVec2 startOriginScreen, startAxisEndScreen;
    Vector3 startAxisEndWorld = {
        dragStartTranslate_.x + axisDir.x,
        dragStartTranslate_.y + axisDir.y,
        dragStartTranslate_.z + axisDir.z
    };
    if (!WorldToScreen(dragStartTranslate_, viewProj, imagePos, imageSize, startOriginScreen) ||
        !WorldToScreen(startAxisEndWorld, viewProj, imagePos, imageSize, startAxisEndScreen)) {
        return false;
    }

    ImVec2 axisDir2D = ImVec2(
        startAxisEndScreen.x - startOriginScreen.x,
        startAxisEndScreen.y - startOriginScreen.y
    );
    float axisLen2DSq = axisDir2D.x * axisDir2D.x + axisDir2D.y * axisDir2D.y;
    if (axisLen2DSq <= kMinLengthSq) {
        return false;
    }
    float worldDelta = (mouseDelta.x * axisDir2D.x + mouseDelta.y * axisDir2D.y) / axisLen2DSq;

    outPos = {
        dragStartTranslate_.x + axisDir.x * worldDelta,
        dragStartTranslate_.y + axisDir.y * worldDelta,
        dragStartTranslate_.z + axisDir.z * worldDelta
    };
    return true;
}

} // namespace ArcanaEngine
