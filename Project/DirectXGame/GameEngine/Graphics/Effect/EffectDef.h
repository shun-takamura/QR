#pragma once
#include "Vector2.h"
#include "Vector3.h"
#include "Vector4.h"
#include "BillboardMode.h"
#include "PrimitiveGenerator.h"  // RingParams / CylinderParams / HelixParams
#include <cstdint>
#include <string>
#include <vector>

namespace ArcanaEngine {

/// <summary>
/// エフェクト1コンポーネントの種別
/// </summary>
enum class EffectComponentType {
    kPrimitive,
    kParticle,
    kLight,
};

/// <summary>
/// LightComponent の種別
/// </summary>
enum class EffectLightKind {
    kPoint,
    kSpot,
};

// ライトの種類の名前（添字 = EffectLightKind の値）。保存・ImGui のコンボで共通に使う
inline constexpr const char* kEffectLightKindNames[] = { "Point", "Spot" };
static_assert(std::size(kEffectLightKindNames) == static_cast<std::size_t>(EffectLightKind::kSpot) + 1,
    "kEffectLightKindNames が EffectLightKind と合っていない");

/// <summary>
/// アニメーションカーブ（イージング）。
/// 横軸 x=正規化時間(0..1)、縦軸 y=出力(0..1)。制御点は x 昇順、x/y は 0..1。
/// 既定は (0,0)-(1,1) の直線＝恒等（enabled=false なら線形そのまま）。
/// </summary>
struct EffectCurve {
    bool                 enabled = false;
    std::vector<Vector2> points  = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };

    /// <summary>t を区分線形で評価する。t が端点より外なら端点の y</summary>
    /// <param name="t">正規化時間（0〜1）</param>
    /// <returns>カーブの出力。enabled=false や点が 2 個未満なら t そのまま</returns>
    float Evaluate(float t) const;
};

class JsonValue;

/// <summary>EffectCurve を読む（{ "enabled": bool, "points": [[x,y], ...] }。points は 2 点以上の時だけ置き換える）</summary>
/// <param name="v">読む JSON 値</param>
/// <param name="fallback">オブジェクトでない時の値</param>
/// <returns>読んだカーブ。オブジェクトでなければ fallback</returns>
EffectCurve ReadEffectCurve(const JsonValue& v, const EffectCurve& fallback);
/// <summary>EffectCurve を { "enabled", "points": [[x,y], ...] } にする</summary>
/// <param name="c">書き出すカーブ</param>
/// <returns>JSON オブジェクト</returns>
JsonValue MakeEffectCurve(const EffectCurve& c);
/// <summary>リングの形状パラメータを読む。オブジェクトでなければ何もしない</summary>
/// <param name="o">読む JSON オブジェクト</param>
/// <param name="p">書き込み先（無いキーは元の値のまま）</param>
void ReadRingParams(const JsonValue& o, PrimitiveGenerator::RingParams& p);
/// <summary>リングの形状パラメータを JSON にする</summary>
/// <param name="p">書き出すパラメータ</param>
/// <returns>JSON オブジェクト</returns>
JsonValue MakeRingParams(const PrimitiveGenerator::RingParams& p);
/// <summary>円柱の形状パラメータを読む。オブジェクトでなければ何もしない</summary>
/// <param name="o">読む JSON オブジェクト</param>
/// <param name="p">書き込み先（無いキーは元の値のまま）</param>
void ReadCylinderParams(const JsonValue& o, PrimitiveGenerator::CylinderParams& p);
/// <summary>円柱の形状パラメータを JSON にする</summary>
/// <param name="p">書き出すパラメータ</param>
/// <returns>JSON オブジェクト</returns>
JsonValue MakeCylinderParams(const PrimitiveGenerator::CylinderParams& p);
/// <summary>らせんの形状パラメータを読む。オブジェクトでなければ何もしない</summary>
/// <param name="o">読む JSON オブジェクト</param>
/// <param name="p">書き込み先（無いキーは元の値のまま）</param>
void ReadHelixParams(const JsonValue& o, PrimitiveGenerator::HelixParams& p);
/// <summary>らせんの形状パラメータを JSON にする</summary>
/// <param name="p">書き出すパラメータ</param>
/// <returns>JSON オブジェクト</returns>
JsonValue MakeHelixParams(const PrimitiveGenerator::HelixParams& p);

/// <summary>
/// Primitive コンポーネント
/// 単発の幾何描画。lifetime 中に scale/color を補間する。
/// </summary>
struct EffectPrimitiveComponent {
    // Inspector / Hierarchy で表示する名前（空ならデフォルト "Primitive"）
    std::string displayName;

    // 形状（EffectMeshType の値。EffectPrimitiveRenderer.h）
    int meshType = 0;

    // ----- 形状ごとのジオメトリパラメータ（meshType が該当する場合のみ使用。PrimitiveInstance と同等） -----
    PrimitiveGenerator::RingParams         ringParams;
    PrimitiveGenerator::CylinderParams     cylinderParams;
    PrimitiveGenerator::HelixParams        helixParams;
    PrimitiveGenerator::BeamParams         beamParams;
    PrimitiveGenerator::LightningBoltParams lightningParams;
    PrimitiveGenerator::FrameParams        frameParams;

    // エフェクト中心からのオフセット
    Vector3 offset = { 0.0f, 0.0f, 0.0f };
    Vector3 rotate = { 0.0f, 0.0f, 0.0f }; // ローカル基準回転（degreeではなくradian）
    // 付ける所（EffectBeamAnchor の値。0=エフェクトの中心 / 1=ビームの先。ビームの先は着弾点の光などに使う）
    int beamAnchor = 0;

    // ----- 回転アニメーション（内部はクオータニオンで合成。ジンバルロック回避） -----
    // 出現時ランダム回転：spawn 時に各軸 ±randomRotateRange の範囲で1回サンプルし、基準 rotate に加える。
    bool    randomRotateOnSpawn = false;
    Vector3 randomRotateRange   = { 0.0f, 0.0f, 0.0f }; // 各軸の最大ランダム角（radian）
    // 持続回転：lifetime 中、角速度ベクトル rotateSpeed を毎フレーム積分して回し続ける（rad/s）。
    Vector3 rotateSpeed = { 0.0f, 0.0f, 0.0f };

    // 時間制御（エフェクト再生開始からの絶対秒）
    float startTime = 0.0f;
    float lifetime  = 1.0f;

    // スケールと色の補間
    Vector3 startScale = { 1.0f, 1.0f, 1.0f };
    Vector3 endScale   = { 1.0f, 1.0f, 1.0f };
    Vector4 startColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    Vector4 endColor   = { 1.0f, 1.0f, 1.0f, 0.0f };

    // Scale 補間のイージングカーブ（enabled 時、t を scaleCurve で再マップしてから Lerp）
    EffectCurve scaleCurve;

    // ----- Hue 回転（生存中のシームレス色変化） -----
    // hueShiftEnable のとき、start→end 補間後の色相を時間に沿って回す（パッと変わらず滑らか）。
    // hueShiftSpeed は 1秒あたりの回転数（1.0=毎秒1周）。彩度/明度/アルファは保つ。
    bool  hueShiftEnable = false;
    float hueShiftSpeed  = 0.2f;

    // ----- 位置アニメ（StartPos→EndPos を時間で補間。Plane 等を動かす用途） -----
    // usePositionAnim が true のとき offset の代わりに Lerp(startPos,endPos, posCurve(t)) を使う。
    bool        usePositionAnim = false;
    Vector3     startPos = { 0.0f, 0.0f, 0.0f };
    Vector3     endPos   = { 0.0f, 0.0f, 0.0f };
    EffectCurve posCurve;

    // テクスチャ（空文字は white1x1 扱い）
    std::string texturePath;

    // ブレンドモード（PrimitivePipeline::BlendMode と互換。None=0, Normal=1, Add=2, Subtract=3, Multiply=4, Screen=5）
    int blendMode = 2; // Add

    // 時間グループ（TimeGroup と互換。World=0/Player=1/UI=2/Effect=3）。この成分のアニメ進行倍率を選ぶ。
    // 既定 World（シーンのスローに従う）。必殺技の全停止中でも動かしたい演出は Effect を選ぶ。
    int timeGroup = 0; // World

    // ビルボード
    BillboardMode billboardMode = BillboardMode::kFull;

    // ----- 静的マテリアル設定（PrimitiveInstance Inspector と同じ項目） -----
    bool  depthWrite = false;
    float alphaReference = 0.0f;
    bool  cullBackface = false;
    int   samplerMode = 0; // 0=WrapAll, 1=WrapU+ClampV, 2=ClampAll
    float viewAngleFadePower = 0.0f; // 0=無効、雷/レーザーで斜め面をフェードさせたい時 2〜4 推奨

    // ----- UV 設定 -----
    bool    uvAutoScroll = false;
    Vector2 uvScrollSpeed = { 0.0f, 0.0f }; // 1秒あたりのスクロール量
    Vector2 uvOffset      = { 0.0f, 0.0f };
    Vector2 uvScale       = { 1.0f, 1.0f };
    bool    uvFlipU = false;
    bool    uvFlipV = false;

    // ----- Distortion（歪みエフェクト） -----
    // useDistortion が true のときだけ、distortionRT に DistortionMesh.PS でこのプリミティブを描き込む。
    // distortionTexturePath はノーマルマップ風 RG テクスチャ（指定が無ければ歪まない）。
    bool        useDistortion        = false;
    std::string distortionTexturePath;
    float       distortionStrength      = 0.5f; // 0..1。per-instance の歪み強度（texture.a × vertex.color.a と乗算）
    // true のとき、寿命の間に distortionStrength → distortionEndStrength へ線形補間する（歪みを徐々に消す用。
    // 一定のままだと寿命が切れた瞬間に歪みがパッと消える）
    bool        distortionStrengthAnim  = false;
    float       distortionEndStrength   = 0.0f;
    bool        distortionUvAutoScroll  = false;
    Vector2     distortionUvScrollSpeed = { 0.0f, 0.0f };
    Vector2     distortionUvOffset      = { 0.0f, 0.0f };
    Vector2     distortionUvScale       = { 1.0f, 1.0f };
    bool        distortionUvFlipU = false;
    bool        distortionUvFlipV = false;

    // ----- Bloom（発光） -----
    // useBloom のとき、Bloom パスで発光 RT に「見た目 × bloomIntensity」を描き、ぼかしてシーンに足す。
    bool  useBloom       = false;
    float bloomIntensity = 1.0f;

    // ----- Dissolve（オブジェクト単位のディゾルブ） -----
    // useDissolve かつ dissolveMaskPath が指定されているとき、マスク(グレースケール)を読み、
    // mask.r < threshold のピクセルを discard する（threshold: 0=完全表示 / 1=完全に消えた）。
    // threshold は In（出現:1→0）と Out（消滅:0→1）の max で時間合成する。
    bool        useDissolve = false;       // マスター（マスクをバインドするか）
    std::string dissolveMaskPath;          // In/Out で共用するマスク
    // 出現（In）：コンポーネント出現から InStartTime 後、InDuration 秒かけて threshold を 1→0（ディゾルブで出てくる）
    bool        dissolveInEnable    = false;
    float       dissolveInStartTime = 0.0f;
    float       dissolveInDuration  = 0.5f;
    // 消滅（Out）：OutStartTime 後、OutDuration 秒かけて threshold を 0→1（ディゾルブで消えていく）
    bool        dissolveOutEnable    = false;
    float       dissolveOutStartTime = 0.0f;
    float       dissolveOutDuration  = 0.5f;
    // ディゾルブ進行度(0..1)のイージングカーブ（In/Out 共用。enabled 時に progress を再マップ）
    EffectCurve dissolveCurve;
    // アウトライン（燃えるエッジ）：In/Out 共用。閾値近傍の帯を発光色で塗る。
    bool        dissolveEdgeEnable = false;
    Vector4     dissolveEdgeColor  = { 1.0f, 0.4f, 0.1f, 1.0f };
    float       dissolveEdgeWidth  = 0.05f;
};

/// <summary>
/// グラデーションの色キー（位置 0..1 と色）。Fixed カラーモードで複数置くと多色補間になる。
/// </summary>
struct EffectColorKey {
    float   location = 0.0f;                     // 0..1
    Vector4 color    = { 1.0f, 1.0f, 1.0f, 1.0f };
};

/// <summary>
/// Particle コンポーネント
/// 指定した GPU Particle グループへバースト発射する。
/// </summary>
struct EffectParticleComponent {
    // Inspector / Hierarchy で表示する名前（空ならデフォルト "Particle"）
    std::string displayName;

    // 参照する GPU Particle グループ名（GPUParticleManager の登録名）。
    // 未登録の名前なら再生時に texturePath で自動生成する。
    std::string gpuParticleGroupName;

    // グループ自動生成時に使うテクスチャ（既存グループがある場合は無視される）
    std::string texturePath = "Resources/Textures/circle.dds";

    // エフェクト中心からのオフセット
    Vector3 offset = { 0.0f, 0.0f, 0.0f };
    // 付ける所（EffectBeamAnchor の値。0=エフェクトの中心 / 1=ビームの先）
    int beamAnchor = 0;

    // 時間制御
    float startTime = 0.0f;
    float duration  = 0.3f;     // バースト持続時間（emit 受付期間）

    // 発生数
    uint32_t burstCount = 16;

    // ビルボード
    BillboardMode billboardMode = BillboardMode::kFull;

    // ブレンドモード（GPUParticleManager::BlendMode と互換。None=0, Normal=1, Add=2, Subtract=3, Multiply=4, Screen=5）
    // 加算(Add)では黒系の粒子が映らないため、黒い煙などは Normal を選ぶ。
    int blendMode = 2; // Add

    // 時間グループ（TimeGroup と互換。World=0/Player=1/UI=2/Effect=3）。粒子シミュレーションの進行倍率を選ぶ。
    // 既定 World。必殺技の全停止中でも動かしたい演出は Effect を選ぶ（グループ既定スケール 1.0）。
    int timeGroup = 0; // World

    // ----- 色設定 -----
    // 0=Random（startColor/endColor無視）、1=Fixed（startColor→endColorで補間）
    int     colorMode = 0;
    Vector4 startColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    Vector4 endColor   = { 1.0f, 1.0f, 1.0f, 0.0f };
    // Fixed カラーモードで使う多色グラデーション。2個以上で start/end の代わりに多色補間。
    // 空 or 1個なら従来どおり startColor→endColor の2色補間。
    std::vector<EffectColorKey> colorKeys;

    // ----- Hue 回転（生存中のシームレス色変化） -----
    // hueShiftEnable のとき、寿命補間色の色相を時間に沿って回す（虹色ドリフト）。
    // hueShiftSpeed=1秒あたりの回転数。hueShiftRandomPhase で粒子ごとに位相をばらしてシームレスに。
    bool  hueShiftEnable      = false;
    float hueShiftSpeed       = 0.2f;
    bool  hueShiftRandomPhase = true;

    // ----- スケール（粒子サイズ） -----
    Vector2 scaleMin = { 0.1f, 0.1f }; // 最小サイズ（幅, 高さ）
    Vector2 scaleMax = { 0.5f, 0.5f }; // 最大サイズ（幅, 高さ）
    bool    uniformScale = true;        // true なら 幅=高さ を強制（Xレンジを共用）
    // 寿命に沿ったサイズ倍率（Size over Lifetime）。発生時ランダムサイズ × lerp(startScale, endScale, 寿命比率)。
    // 1.0/1.0 で従来どおり変化なし。
    float   startScale = 1.0f;
    float   endScale   = 1.0f;

    // ----- 発生 -----
    float   emitRadius = 0.5f;          // 発生位置の散らばり半径（Ring では円の半径）
    float   particleLifeTime = 1.0f;    // 各粒子の寿命（秒）
    int     emitShape = 0;              // 0=Sphere / 1=Ring（円周）
    Vector3 ringNormal = { 0.0f, 0.0f, 1.0f }; // Ring 平面の法線
    float   ringThickness = 0.05f;      // Ring の太さ（円周まわりの散らばり）

    // ----- 初速制御 -----
    int     velocityMode = 0;           // GPUParticleManager::VelocityMode の値（全方向ランダム / 方向固定 / 放射 / 接線）
    Vector3 velocityDir = { 0.0f, 1.0f, 0.0f }; // mode=1 の向き
    float   velocitySpeed = 3.0f;       // mode=1/2/3 の初速の大きさ
    float   velocityJitter = 0.0f;      // 速度ゆらぎ量

    // ----- 回転（3D姿勢）：ビルボード None のとき板を3D回転させる（破片のようなタンブル）-----
    // 内部はクオータニオン。Full/YAxis ビルボード時は無視（常にカメラを向く）。
    bool    randomRotateOnSpawn = false;             // 出現時に各軸 ±範囲のランダム初期姿勢
    Vector3 randomRotateRange   = { 0.0f, 0.0f, 0.0f }; // 各軸の最大ランダム角（radian）
    Vector3 rotateSpeed         = { 0.0f, 0.0f, 0.0f }; // 各軸の角速度（rad/s）。出ている間回し続ける

    // ----- 周回（orbit）：粒子を中心まわりに回し続ける（外に出ない）-----
    // spin=帯上を流れる（リング法線軸）/ tumble=帯自体の回転（別軸）。両方を粒子が受ける。
    bool    orbitEnabled    = false;
    float   orbitSpinSpeed  = 1.0f;     // 帯上を流れる速度 rad/s（軸＝Ring Normal）
    float   orbitTumbleSpeed = 0.0f;    // 帯自体の回転速度 rad/s
    Vector3 orbitTumbleAxis  = { 0.0f, 1.0f, 0.0f }; // 帯回転の軸
    // 周回半径の変化：生成時の円（＝emitRadius）から最終円（orbitRadiusEnd）へ、各粒子の寿命に沿って変える。
    // 進み方は orbitRadiusCurve（0=生成時の円, 1=最終円）。burst でまとめて出すと円全体が縮む見た目になる。
    bool        orbitRadiusEnable = false;
    float       orbitRadiusEnd    = 0.0f;
    EffectCurve orbitRadiusCurve;

    // ----- 収束（移動をグラフで制御：spawn位置→エミッタ中心） -----
    // convergeEnable のとき velocity 物理/orbit を使わず、各粒子を spawn 位置から中心へ寄せる。
    // 進み具合は convergeCurve(0→1) で制御（Scale/Dissolve と同じカーブ。0=spawn, 1=中心）。
    bool        convergeEnable = false;
    EffectCurve convergeCurve;

    // ----- Bloom（発光） -----
    // useBloom のとき、Bloom パスで発光 RT に「見た目 × bloomIntensity」を描き、ぼかしてシーンに足す。
    // グループ単位の設定なので、同じ gpuParticleGroupName を使う他のコンポーネントとも共有される。
    bool  useBloom       = false;
    float bloomIntensity = 1.0f;

    // ----- Dissolve（粒子ごとの寿命ディゾルブ） -----
    // 各粒子が自分の寿命比率(0..1)に応じて、In(出現:[0,inEnd]) / Out(消滅:[outStart,1]) で
    // マスクを discard する。useDissolve かつ dissolveMaskPath 指定で有効。
    bool        useDissolve = false;
    std::string dissolveMaskPath;
    bool        dissolveInEnable = false;
    float       dissolveInEnd    = 0.3f;  // 寿命比率: ここまでに出現完了
    bool        dissolveOutEnable = false;
    float       dissolveOutStart  = 0.7f; // 寿命比率: ここから消え始める
    // アウトライン（燃えるエッジ）
    bool        dissolveEdgeEnable = false;
    Vector4     dissolveEdgeColor  = { 1.0f, 0.4f, 0.1f, 1.0f };
    float       dissolveEdgeWidth  = 0.05f;
};

/// <summary>
/// Light コンポーネント
/// PointLight / SpotLight のどちらかを動的に確保して使う。
/// </summary>
struct EffectLightComponent {
    // Inspector / Hierarchy で表示する名前（空ならデフォルト "Light"）
    std::string displayName;

    EffectLightKind kind = EffectLightKind::kPoint;

    // エフェクト中心からのオフセット
    Vector3 offset = { 0.0f, 0.0f, 0.0f };

    // Spot の照射方向
    Vector3 direction = { 0.0f, -1.0f, 0.0f };

    // 時間制御
    float startTime = 0.0f;
    float lifetime  = 0.4f;

    // ライト本体
    Vector4 color          = { 1.0f, 1.0f, 1.0f, 1.0f };
    float   startIntensity = 5.0f;
    float   endIntensity   = 0.0f;
    float   range          = 5.0f;

    // Spot 専用
    float spotCosAngle        = 0.5f;
    float spotCosFalloffStart = 0.7f;
};

/// <summary>
/// Sound コンポーネント
/// 指定された SoundManager 登録名の音声を 3D 位置で再生する。
/// </summary>
struct EffectSoundComponent {
    // Inspector / Hierarchy で表示する名前（空ならデフォルト "Sound"）
    std::string displayName;

    // SoundManager::LoadFile で登録した name キー
    std::string soundName;

    // エフェクト中心からのオフセット
    Vector3 offset = { 0.0f, 0.0f, 0.0f };

    // 時間制御
    float startTime = 0.0f;

    // 3D 減衰スケール（大きいほど遠くまで聴こえる）
    float distanceScale = 20.0f;

    // ボリュームスケール（今は SoundManager の SourceVoice ボリュームを設定する形）
    float volume = 1.0f;
};

/// <summary>
/// 付ける所（Primitive / Particle の beamAnchor に入る値。JSON に数字で保存するので並びを変えない）
/// </summary>
namespace EffectBeamAnchor {
    enum : int {
        kOrigin,  // エフェクトの中心
        kBeamEnd, // ビームの先（中心から前 +Z へビームの長さだけ進んだ所）
        kCount,
    };
}

/// <summary>
/// Ribbon の動き方（EffectRibbonComponent::mode に入る値。JSON に数字で保存するので並びを変えない）
/// </summary>
namespace EffectRibbonMode {
    enum : int {
        kTrail, // エフェクトの中心が通った所をつなぐ（彗星の尾）
        kBeam,  // 中心から前 +Z へまっすぐ伸びる（ビーム）
        kCount,
    };
}

/// <summary>
/// Ribbon コンポーネント（カメラの方を向く帯）。
/// Trail は中心が通った点を残して帯にし、点は pointLifetime で古くなって消える（太さ・色は古さで決まる）。
/// Beam は中心から前へ「ビームの長さ × lengthScale」だけ伸びる（太さ・色は根元→先の位置で決まる）。
/// 帯の位置 t は 0＝先頭（Trail は今の位置 / Beam は根元）〜 1＝末尾。
/// </summary>
struct EffectRibbonComponent {
    // Inspector / Hierarchy で表示する名前（空ならデフォルト "Ribbon"）
    std::string displayName;

    int mode = EffectRibbonMode::kTrail;

    // エフェクト中心からのオフセット（エフェクトの向きで回す）
    Vector3 offset = { 0.0f, 0.0f, 0.0f };

    // 時間制御。lifetime が 0 以下ならエフェクトが止められるまでずっと出す（ループしても途切れない）
    float startTime = 0.0f;
    float lifetime  = 0.0f;

    // ----- Trail -----
    float    pointLifetime    = 0.1f;  // 点が残る時間 [秒]（尾の長さ＝速さ × これ）
    float    minPointDistance = 0.1f;  // これ以上動いたら点を足す [m]
    uint32_t maxPoints        = 32;    // 点の最大数（メッシュの大きさ。変えるとメッシュを作り直す）

    // ----- Beam -----
    float    lengthScale   = 1.0f;   // ゲームから渡すビームの長さに掛ける倍率
    float    defaultLength = 10.0f;  // 長さを渡されていないとき（エディタ）の長さ [m]
    uint32_t beamSegments  = 24;     // 根元→先の分割数（変えるとメッシュを作り直す）
    float    extendTime    = 0.05f;  // 根元から先まで伸びる時間 [秒]
    float    wobbleAmplitude = 0.0f; // 太さの揺れの幅（1 に対する比）
    float    wobbleFrequency = 30.0f;// 太さの揺れの速さ [rad/s]
    float    wobbleWaveLength = 4.0f;// 揺れが先へ流れていく波の長さ [m]
    float    flareLength     = 0.0f; // 根元からこの長さをかけて太さを広げる [m]（0 で広げない）
    float    flareStartScale = 0.05f;// 根元の太さの倍率（0 なら点から広がる）
    float    segmentPower    = 1.0f; // 区切りの寄せ方（1 で等間隔、2 なら根元ほど細かい。付け根の広がりをなめらかにする）

    // ----- 消え方（Release / lifetime 切れ） -----
    float releaseTime = 0.12f;  // Beam：細くなって消える時間 [秒]（Trail は残った点が古くなって消える）

    // ----- 見た目 -----
    float       startWidth = 0.6f;  // 先頭の太さ [m]
    float       endWidth   = 0.0f;  // 末尾の太さ [m]
    EffectCurve widthCurve;         // 太さの補間（t→0..1）。既定は直線
    Vector4     startColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    Vector4     endColor   = { 0.3f, 0.6f, 1.0f, 0.0f };
    // 中間の色キー（Start(0)/End(1) の間に入る）
    std::vector<EffectColorKey> colorKeys;
    // 帯の断面は「縁・中央・縁」の 3 頂点。中央の色を白へ寄せる量（0 で無効。芯が白く光るビーム向け）
    float coreWhiteness = 0.0f;
    // 縁の頂点の不透明さ（中央に対する比。0 で縁へ向かって柔らかく消える）
    float edgeAlpha = 0.0f;

    std::string texturePath;            // 空なら white1x1
    int     blendMode = 2;              // Add（PrimitivePipeline::BlendMode と互換）
    int     timeGroup = 0;              // World（TimeGroup と互換）
    float   uvTilesPerUnit = 0.0f;      // 0 なら帯の全長で U=0..1、正なら 1m あたりのタイル数
    Vector2 uvScrollSpeed = { 0.0f, 0.0f };

    // ----- Bloom（発光） -----
    bool  useBloom       = true;
    float bloomIntensity = 1.0f;
};

/// <summary>
/// エフェクト定義（1ファイル=1 EffectDef）
/// </summary>
struct EffectDef {
    std::string name;
    float       totalDuration = 1.0f;

    // true ならエフェクト終了時に自動的に最初から再生し直す（弾丸の trail 等）。
    // 寿命を外から制御したい場合は EffectManager::Stop(handle) で止める。
    bool        loop = false;

    // false なら水面の反射 RT に描かない（既定は映す。13_RiverWater.md §4.4）
    bool        reflect = true;

    std::vector<EffectPrimitiveComponent> primitives;
    std::vector<EffectParticleComponent>  particles;
    std::vector<EffectLightComponent>     lights;
    std::vector<EffectSoundComponent>     sounds;
    std::vector<EffectRibbonComponent>    ribbons;
};

namespace EffectDefIO {
    /// <summary>
    /// 1ファイルからEffectDefを読み込む。
    /// 未指定フィールドは EffectDef のデフォルト値を維持。
    /// </summary>
    /// <param name="filePath">読む JSON ファイルのパス</param>
    /// <param name="out">書き込み先（配列キーがあればその配列は置き換える）</param>
    /// <returns>読めたら true。パース失敗・ルートがオブジェクトでない時は false</returns>
    bool LoadFromFile(const std::string& filePath, EffectDef& out);

    /// <summary>
    /// EffectDef を JSON ファイルに保存する。
    /// </summary>
    /// <param name="filePath">書き出す JSON ファイルのパス</param>
    /// <param name="def">保存するエフェクト定義</param>
    /// <returns>書き込めたら true、失敗時は false</returns>
    bool SaveToFile(const std::string& filePath, const EffectDef& def);
}

} // namespace ArcanaEngine
