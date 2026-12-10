#include "GameInspectorSections.h"

#include "ImGuiManager.h"
#include "IImGuiEditable.h"
#include "SceneEditorWindow.h"
#include "Components/Gameplay.h"
#include "Components/EntityTag.h"
#include "Components/CollisionMatrix.h"
#include "Components/SphereCollider.h"
#include "Components/HP.h"
#include "Components/DamageDealer.h"
#include "Components/Prefab.h"
#include "Components/PrefabManager.h"
#include "Object3DInstance.h"
#include "AnimatedObject3DInstance.h"
#include "PrimitiveInstance.h"
#include "LogBuffer.h"

#include "imgui.h"
#include "ImGuiInputString.h"

#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

using namespace ArcanaEngine;

namespace {

// 名前・パスを編集する入力欄の文字バッファの大きさ [文字]
constexpr int kNameBufferSize = 128;
// 新しいエフェクトスロット名の入力欄の文字バッファの大きさ [文字]
constexpr int kNewSlotBufferSize = 64;
// 弾・近接の攻撃スロットの数（slotNames の要素数）
constexpr int kAttackSlotCount = 8;
// 入力欄の幅 [px]
constexpr float kInputFieldWidth = 200.0f;
// 新しいエフェクトスロット名の入力欄の幅 [px]
constexpr float kNewSlotFieldWidth = 120.0f;
// 弾スロット名の後ろに入力欄を並べる位置 [px]
constexpr float kBulletSlotLabelWidth = 90.0f;
// エフェクトスロット名の後ろに入力欄を並べる位置 [px]
constexpr float kEffectSlotLabelWidth = 120.0f;

#ifdef _DEBUG
// Inspector に出す欄を決める、選択中のタグと表示フラグ
struct GameInspectorView {
    bool isPlayer = false;
    bool isPlayerBullet = false;
    bool isPlayerMelee = false;
    bool isEnemy = false;
    bool isEnemyAttack = false;
    bool isBoss = false;
    bool showHP = false;
    bool showAttackPower = false;
    bool showRawDamage = false;
    bool showAtkMultiplier = false;
    bool showBullet = false;
    bool showMelee = false;
    bool showCarrier = false;
    bool showMovement = false;
    bool showCharge = false;
    bool showPrecision = false;
    bool showWeapon = false;
    bool showBulletSlots = false;
    bool showScore = false;
    bool showEffects = false;
    bool showBattle = false;
};

/// <summary>選択中のエンティティのタグから、どの欄を出すかを決める</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <returns>タグと表示フラグ</returns>
GameInspectorView MakeGameInspectorView(IImGuiEditable* selected) {
    GameInspectorView view;
    // ----- タグごとに表示する設定項目を決める -----
    // 各タグに必要なコンポーネントだけを Inspector / Prefab 保存に出す。
    const EntityTag inspTag = Gameplay::Of(selected).GetTag();
    view.isPlayer = (inspTag == EntityTag::kPlayer);
    view.isPlayerBullet = (inspTag == EntityTag::kPlayerBullet);
    view.isPlayerMelee = (inspTag == EntityTag::kPlayerMelee);
    view.isEnemy = (inspTag == EntityTag::kEnemy);
    view.isEnemyAttack = (inspTag == EntityTag::kEnemyAttack);
    view.isBoss = (inspTag == EntityTag::kBoss);

    view.showHP = view.isPlayer || view.isEnemy || view.isBoss;
    view.showAttackPower = view.isPlayer;                        // 攻撃力の実数値（プレイヤーのみ）
    view.showRawDamage = view.isEnemy || view.isEnemyAttack || view.isBoss; // 固定ダメージ（敵側）
    view.showAtkMultiplier = view.isPlayerBullet;                  // 攻撃倍率（弾）。近接は MeleeParams 側で倍率を持つ
    view.showBullet = view.isPlayerBullet || view.isEnemyAttack; // 弾パラメータ
    view.showMelee = view.isPlayerMelee;                   // 近接パラメータ（持続/オフセット/コンボ/本・持続あて）
    view.showCarrier = view.isEnemy || view.isBoss;
    view.showMovement = view.isEnemy;                         // 登場/移動の方法と速度（敵のみ）
    view.showCharge = view.isPlayer;
    view.showPrecision = view.isPlayer;
    view.showWeapon = view.isPlayer;                        // 武器（ボーンソケット追従）
    view.showBulletSlots = view.isPlayer;
    view.showScore = view.isEnemy || view.isBoss;
    view.showEffects = view.isPlayer || view.isPlayerBullet || view.isPlayerMelee
                                 || view.isEnemy || view.isEnemyAttack || view.isBoss;
    view.showBattle = view.showHP || view.showAttackPower || view.showRawDamage || view.showAtkMultiplier
                         || view.showBullet || view.showMelee || view.showCarrier || view.showMovement || view.showCharge || view.showPrecision
                         || view.showWeapon || view.showBulletSlots || view.showScore;
    return view;
}

/// <summary>前に欄があれば区切り線を引き、以降の欄のために印を付ける</summary>
/// <param name="needSep">前に欄があるか（呼んだ後は true）</param>
void SeparateSection(bool& needSep) {
    if (needSep) {
        ImGui::Separator();
    }
    needSep = true;
}

/// <summary>Battle 欄：HP・攻撃力・固定ダメージ・攻撃倍率</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="needSep">前に欄があるか</param>
void DrawBattleHealthAndDamage(IImGuiEditable* selected, const GameInspectorView& view, bool& needSep) {
    // HP（Player / Enemy / Boss）
    if (view.showHP) {
        SeparateSection(needSep);
        HP& hp = Gameplay::Of(selected).GetHP();
        ImGui::Checkbox("HP Enabled", &hp.enabled);
        if (hp.enabled) {
            ImGui::DragInt("Max HP", &hp.maxHP, 1, 1, 99999);
            if (hp.currentHP > hp.maxHP) {
                hp.currentHP = hp.maxHP;
            }
            ImGui::DragInt("Current HP", &hp.currentHP, 1, 0, hp.maxHP);
            const float frac = hp.maxHP > 0
                ? static_cast<float>(hp.currentHP) / static_cast<float>(hp.maxHP)
                : 0.0f;
            ImGui::ProgressBar(frac);
        }
    }

    // AttackPower（Player のみ：攻撃力の実数値）
    if (view.showAttackPower) {
        SeparateSection(needSep);
        bool hasAP = Gameplay::Of(selected).HasAttackPower();
        if (ImGui::Checkbox("AttackPower Enabled", &hasAP)) {
            Gameplay::Of(selected).SetHasAttackPower(hasAP);
        }
        if (hasAP) {
            int ap = Gameplay::Of(selected).GetAttackPower();
            if (ImGui::DragInt("Attack Power", &ap, 1, 0, 99999)) {
                Gameplay::Of(selected).SetAttackPower(ap);
            }
        }
        ImGui::TextDisabled("(弾・近接の攻撃倍率と掛けて敵へのダメージになる)");
    }

    // 固定ダメージ（Enemy / EnemyAttack / Boss）
    if (view.showRawDamage) {
        SeparateSection(needSep);
        DamageDealer& dd = Gameplay::Of(selected).GetDamageDealer();
        ImGui::Checkbox("Damage Enabled", &dd.enabled);
        if (dd.enabled) {
            ImGui::DragInt("Damage", &dd.damage, 1, 0, 99999);
            ImGui::TextDisabled("(敵側の固定ダメージ)");
            ImGui::Checkbox("Guardable", &dd.guardable);
            ImGui::Checkbox("Dodgeable", &dd.dodgeable);
            ImGui::Checkbox("Just Dodgeable", &dd.justDodgeable);
            ImGui::TextDisabled("(Dodgeable を外すと無敵もバリアも効かない＝ボスの必殺技)");
        }
    }

    // 攻撃倍率（PlayerBullet / PlayerMelee：攻撃力 × 倍率 = 敵へのダメージ）
    if (view.showAtkMultiplier) {
        SeparateSection(needSep);
        DamageDealer& dd = Gameplay::Of(selected).GetDamageDealer();
        ImGui::Checkbox("Damage Enabled", &dd.enabled);
        if (dd.enabled) {
            ImGui::DragFloat("Attack Multiplier", &dd.multiplier, 0.05f, 0.0f, 100.0f, "%.2f");
            ImGui::TextDisabled("(発射/ヒット時に AttackPower * Multiplier を Damage に焼き込む)");
        }
    }
}

/// <summary>Battle 欄：弾と近接のパラメータ</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="needSep">前に欄があるか</param>
void DrawBattleAttackParams(IImGuiEditable* selected, const GameInspectorView& view, bool& needSep) {
    // BulletParams（PlayerBullet / EnemyAttack）
    if (view.showBullet) {
        SeparateSection(needSep);
        BulletParams bp = Gameplay::Of(selected).GetBulletParams();
        ImGui::Checkbox("BulletParams Enabled", &bp.enabled);
        if (bp.enabled) {
            ImGui::DragFloat("Bullet Speed", &bp.speed, 0.5f, 0.0f, 1000.0f, "%.2f");
            ImGui::DragFloat("Bullet Lifetime", &bp.lifetime, 0.1f, 0.0f, 60.0f, "%.2f sec");
            ImGui::DragFloat("Homing (nearest)", &bp.homingStrength, 0.05f, 0.0f, 20.0f, "%.2f /sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("軽ホーミング：レティクル付近の最近敵へ向かう強さ");
            }
            ImGui::DragFloat("Strong Homing (locked)", &bp.strongHomingStrength, 0.05f, 0.0f, 20.0f, "%.2f /sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("強ホーミング：レティクルが重なってロック中の敵へ向かう強さ");
            }
            ImGui::DragFloat("Collider Growth /m", &bp.colliderGrowth, 0.005f, 0.0f, 1.0f, "%.3f");
            ImGui::Checkbox("Penetrate", &bp.penetrate);
            if (bp.penetrate) {
                ImGui::DragFloat("Penetrate Damage Rate", &bp.penetrateDamageRate, 0.01f, 0.0f, 5.0f, "%.2f sec");
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("貫通中、同じ敵に多段ヒットする間隔 (秒)");
                }
                ImGui::SetNextItemWidth(kInputFieldWidth);
                ImGuiInput::InputString<kNameBufferSize>("Penetrate Effect", bp.penetrateEffect);
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(EFFECT_RES_DROP_PAYLOAD_TYPE)) {
                        const auto* pld = static_cast<const EffectResDropPayload*>(p->Data);
                        bp.penetrateEffect = pld->effectName;
                    }
                    ImGui::EndDragDropTarget();
                }
            }
        }
        Gameplay::Of(selected).SetBulletParams(bp);
    }

    // MeleeParams（PlayerMelee：持続・オフセット・コンボ・本/持続あて倍率）
    if (view.showMelee) {
        SeparateSection(needSep);
        MeleeParams mp = Gameplay::Of(selected).GetMeleeParams();
        ImGui::Checkbox("MeleeParams Enabled", &mp.enabled);
        if (mp.enabled) {
            ImGui::DragFloat("Startup", &mp.startup, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("入力から判定が発生するまでの時間");
            }
            ImGui::DragFloat("Active Duration", &mp.activeDuration, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("判定の持続時間");
            }
            ImGui::DragFloat("Recovery", &mp.recovery, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("判定終了から次の行動（射撃/回避/近接）までの後隙");
            }
            ImGui::DragFloat3("Offset (R/U/F)", &mp.offset.x, 0.05f, -50.0f, 50.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("aim 基準オフセット 右(X)/上(Y)/前(Z)");
            }
            ImGui::DragFloat("Combo Window", &mp.comboWindow, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("後隙終了後、次段入力を受け付ける猶予");
            }
            ImGui::Separator();
            ImGui::DragFloat("Clean Window", &mp.cleanWindow, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("判定発生からこの秒数までを「本あて」扱い");
            }
            ImGui::DragFloat("Clean Multiplier", &mp.cleanMultiplier, 0.05f, 0.0f, 100.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("本あて倍率：AttackPower × これ = ダメージ");
            }
            ImGui::DragFloat("Late Multiplier", &mp.lateMultiplier, 0.05f, 0.0f, 100.0f, "%.2f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("持続あて（遅れ当て）倍率");
            }
        }
        Gameplay::Of(selected).SetMeleeParams(mp);
    }
}

/// <summary>Battle 欄：運び屋と移動（敵）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="needSep">前に欄があるか</param>
void DrawBattleEnemyParams(IImGuiEditable* selected, const GameInspectorView& view, bool& needSep) {
    // CarrierParams（Enemy / Boss）
    if (view.showCarrier) {
        SeparateSection(needSep);
        CarrierParams cp = Gameplay::Of(selected).GetCarrierParams();
        ImGui::Checkbox("CarrierParams Enabled", &cp.enabled);
        if (cp.enabled) {
            ImGui::DragFloat("Child Lifetime", &cp.childLifetimeSec, 0.5f, 0.5f, 120.0f, "%.1f sec");
            ImGui::DragFloat("Child Wander Radius", &cp.childWanderRadius, 0.5f, 0.5f, 50.0f, "%.1f");
            ImGui::DragFloat("Child Move Speed", &cp.childMoveSpeed, 0.5f, 0.0f, 50.0f, "%.1f /sec");
            ImGui::DragFloat("Child Spawn Drop", &cp.childSpawnDrop, 0.05f, 0.0f, 20.0f, "%.2f m");
            ImGui::DragFloat("Child Drop Distance", &cp.childDropDistance, 0.1f, 0.0f, 30.0f, "%.1f m");
            ImGui::DragFloat("Child Drop Time", &cp.childDropTime, 0.05f, 0.0f, 5.0f, "%.2f sec");
        }
        Gameplay::Of(selected).SetCarrierParams(cp);
    }

    // MovementParams（Enemy：登場/移動の方法と速度）
    if (view.showMovement) {
        SeparateSection(needSep);
        MovementParams mv = Gameplay::Of(selected).GetMovementParams();
        ImGui::Checkbox("MovementParams Enabled", &mv.enabled);
        if (mv.enabled) {
            int mtIdx = static_cast<int>(mv.movementType);
            if (ImGui::Combo("Movement Type", &mtIdx, kMovementTypeNames, IM_ARRAYSIZE(kMovementTypeNames))) {
                mv.movementType = static_cast<MovementType>(mtIdx);
            }
            ImGui::DragFloat("Move Speed", &mv.moveSpeed, 0.5f, 0.0f, 200.0f, "%.1f /sec");
            if (mv.movementType == MovementType::kScreenHover) {
                ImGui::DragFloat("Hover Approach Speed", &mv.hoverApproachSpeed, 0.5f, 0.0f, 200.0f, "%.1f /sec");
                ImGui::DragFloat("Hover Hold Duration", &mv.hoverHoldDuration, 0.1f, 0.0f, 60.0f, "%.1f sec");
                ImGui::Checkbox("Hover Teleport", &mv.hoverTeleport);
            }
        }
        Gameplay::Of(selected).SetMovementParams(mv);
    }
}

/// <summary>Battle 欄：チャージ・精密射撃・武器（自機）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="needSep">前に欄があるか</param>
void DrawBattlePlayerParams(IImGuiEditable* selected, const GameInspectorView& view, bool& needSep) {
    // ChargeParams（Player）
    if (view.showCharge) {
        SeparateSection(needSep);
        ChargeParams chp = Gameplay::Of(selected).GetChargeParams();
        ImGui::Checkbox("ChargeParams Enabled", &chp.enabled);
        if (chp.enabled) {
            ImGui::DragFloat("Charge Stage1 Time", &chp.stage1Time, 0.05f, 0.0f, 30.0f, "%.2f sec");
            ImGui::DragFloat("Charge Stage2 Time", &chp.stage2Time, 0.05f, 0.0f, 60.0f, "%.2f sec");
            ImGui::DragFloat("Fire Rate", &chp.fireRate, 0.01f, 0.0f, 5.0f, "%.2f sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("通常弾の連射間隔 (秒)");
            }
            ImGui::TextDisabled("(stage2Time は合計時間。stage1Time より大きい値を設定する)");
        }
        Gameplay::Of(selected).SetChargeParams(chp);
    }

    // PrecisionParams（Player：精密射撃モード中の弾性能加算）
    if (view.showPrecision) {
        SeparateSection(needSep);
        PrecisionParams pp = Gameplay::Of(selected).GetPrecisionParams();
        ImGui::Checkbox("Precision Enabled", &pp.enabled);
        if (pp.enabled) {
            ImGui::DragFloat("Precision Speed +", &pp.speedAdd, 0.5f, 0.0f, 2000.0f, "%.1f /sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("精密モード中、全弾の弾速に加算");
            }
            ImGui::DragFloat("Precision Homing +", &pp.homingAdd, 0.05f, 0.0f, 20.0f, "%.2f /sec");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("精密モード中、強ホーミング（ロック弾）の強さに加算");
            }
        }
        Gameplay::Of(selected).SetPrecisionParams(pp);
    }

    // WeaponParams（Player：ボーンソケット追従武器）
    if (view.showWeapon) {
        SeparateSection(needSep);
        WeaponParams wp = Gameplay::Of(selected).GetWeaponParams();
        ImGui::Checkbox("Weapon Enabled", &wp.enabled);
        // 追従先ボーン：選択中がスケルトン持ち（AnimatedObject3D）ならジョイント名を列挙、なければテキスト入力。
        auto* anim = dynamic_cast<AnimatedObject3DInstance*>(selected);
        if (anim && anim->HasSkeleton()) {
            const Skeleton& sk = anim->GetSkeleton();
            if (ImGui::BeginCombo("Bone", wp.bone.c_str())) {
                for (const auto& kv : sk.jointMap) {
                    const bool bsel = (kv.first == wp.bone);
                    if (ImGui::Selectable(kv.first.c_str(), bsel)) {
                        wp.bone = kv.first;
                    }
                    if (bsel) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        } else {
            ImGuiInput::InputString<kNameBufferSize>("Bone", wp.bone);
        }
        ImGui::DragFloat3("Grip Translate", &wp.offsetTranslate.x, 0.01f);
        ImGui::DragFloat3("Grip Rotate",    &wp.offsetRotate.x, 0.01f);
        ImGui::DragFloat3("Grip Scale",     &wp.offsetScale.x, 0.01f, 0.0f, 10.0f);
        ImGui::TextDisabled("Model: %s / %s",
            wp.modelDir.empty() ? "(none)" : wp.modelDir.c_str(),
            wp.modelFile.empty() ? "(none)" : wp.modelFile.c_str());
        ImGui::TextDisabled("(下の Save as Prefab で player.json に保存)");
        Gameplay::Of(selected).SetWeaponParams(wp);
    }
}

/// <summary>Battle 欄：弾プレハブスロット（自機）と撃破スコア（敵・ボス）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="needSep">前に欄があるか</param>
void DrawBattleSlotsAndScore(IImGuiEditable* selected, const GameInspectorView& view, bool& needSep) {
    // 弾プレハブスロット（Player）：normal / charge1 / charge2
    if (view.showBulletSlots) {
        SeparateSection(needSep);
        ImGui::TextDisabled("Bullet Prefab Slots");
        auto bulletPrefabs = Gameplay::Of(selected).GetBulletPrefabs();
        // 弾スロットと近接スロット（攻撃スロットとして同じ map を流用）
        const char* slotNames[kAttackSlotCount] = {
            "normal", "charge1", "charge2",
            "melee_w1", "melee_w2", "melee_w3", "melee_w4", "melee_strong"
        };
        for (const char* slot : slotNames) {
            ImGui::PushID(slot);
            ImGui::TextUnformatted(slot);
            ImGui::SameLine(kBulletSlotLabelWidth);
            ImGui::SetNextItemWidth(kInputFieldWidth);
            ImGuiInput::InputString<kNameBufferSize>("##bp", bulletPrefabs[slot]);
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(PREFAB_DROP_PAYLOAD_TYPE)) {
                    const auto* pld = static_cast<const PrefabDropPayload*>(p->Data);
                    bulletPrefabs[slot] = pld->prefabName;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
        }
        Gameplay::Of(selected).SetBulletPrefabs(bulletPrefabs);
    }

    // ScoreValue（Enemy / Boss）
    if (view.showScore) {
        SeparateSection(needSep);
        int sv = Gameplay::Of(selected).GetScoreValue();
        if (ImGui::DragInt("Score Value", &sv, 1, 0, 99999)) {
            Gameplay::Of(selected).SetScoreValue(sv);
        }
        ImGui::TextDisabled("(撃破時の獲得スコア。0 で加点なし)");
    }
}

/// <summary>バトル系コンポーネント（タグごとに必要な項目だけ表示）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
void DrawBattleSection(IImGuiEditable* selected, const GameInspectorView& view) {
    if (!view.showBattle) {
        return;
    }
    if (ImGui::CollapsingHeader("Battle", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool needSep = false;
        DrawBattleHealthAndDamage(selected, view, needSep);
        DrawBattleAttackParams(selected, view, needSep);
        DrawBattleEnemyParams(selected, view, needSep);
        DrawBattlePlayerParams(selected, view, needSep);
        DrawBattleSlotsAndScore(selected, view, needSep);
    }
    ImGui::Separator();
}

/// <summary>Effects スロット欄（任意のスロット名 → EffectManager 登録名のマップ。SceneEditor の Effects 一覧からの DnD と手入力の両対応）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
void DrawEffectSlotsSection(IImGuiEditable* selected, const GameInspectorView& view) {
    if (!view.showEffects) {
        return;
    }
    if (ImGui::CollapsingHeader("Effects", ImGuiTreeNodeFlags_DefaultOpen)) {
        // コピーに書いて、欄の最後でまとめて戻す
        auto effects = Gameplay::Of(selected).GetEffects();

        // タグに応じた推奨スロット名
        std::vector<const char*> suggested;
        if (view.isPlayer) {
            // charge系 + hurt（被弾時：自分が攻撃を受けた瞬間）
            suggested = { "charge_start", "charge_hold", "charge_start2", "charge_hold2", "hurt" };
        } else if (view.isPlayerBullet || view.isEnemyAttack) {
            // 弾：trail（弾追従ループ）/ hit（着弾：この攻撃が当てた側で出す）
            suggested = { "trail", "hit" };
        } else if (view.isPlayerMelee) {
            // swing（振り：判定追従）/ hit（着弾：この攻撃が当てた側で出す）
            suggested = { "swing", "hit" };
        } else if (view.isEnemy || view.isBoss) {
            // hurt（被弾時：攻撃を受けた瞬間）/ death（撃破時）
            suggested = { "hurt", "death" };
        }

        // 既存スロットを一覧表示（順序安定のためソート）
        std::vector<std::string> keys;
        keys.reserve(effects.size());
        for (auto& kv : effects) keys.push_back(kv.first);
        std::sort(keys.begin(), keys.end());

        std::string slotToRemove;
        for (const auto& key : keys) {
            ImGui::PushID(key.c_str());

            ImGui::TextUnformatted(key.c_str());
            ImGui::SameLine(kEffectSlotLabelWidth);

            ImGui::SetNextItemWidth(kInputFieldWidth);
            ImGuiInput::InputString<kNameBufferSize>("##val", effects[key]);
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload(EFFECT_RES_DROP_PAYLOAD_TYPE)) {
                    const auto* pld = static_cast<const EffectResDropPayload*>(p->Data);
                    effects[key] = pld->effectName;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) {
                slotToRemove = key;
            }
            ImGui::PopID();
        }
        if (!slotToRemove.empty()) {
            effects.erase(slotToRemove);
        }

        // 推奨スロットをワンクリック追加
        ImGui::Separator();
        for (const char* s : suggested) {
            if (effects.count(s) == 0) {
                ImGui::PushID(s);
                if (ImGui::SmallButton((std::string("+ ") + s).c_str())) {
                    effects[s] = "";
                }
                ImGui::PopID();
                ImGui::SameLine();
            }
        }
        static char sNewSlotBuf[kNewSlotBufferSize] = "";
        ImGui::SetNextItemWidth(kNewSlotFieldWidth);
        ImGui::InputText("##newSlot", sNewSlotBuf, sizeof(sNewSlotBuf));
        ImGui::SameLine();
        if (ImGui::SmallButton("Add slot") && sNewSlotBuf[0] != '\0') {
            effects[sNewSlotBuf] = "";
            sNewSlotBuf[0] = '\0';
        }
        Gameplay::Of(selected).SetEffects(effects);
    }
    ImGui::Separator();
}

/// <summary>プレハブにモデル（静的・アニメ）かプリミティブの見た目と、既定の大きさ・向きを写す</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="isObj3D">Object3D か</param>
/// <param name="isAnimated">AnimatedObject3D か（どちらでもなければ Primitive）</param>
/// <param name="def">写す先</param>
void CapturePrefabShape(IImGuiEditable* selected, bool isObj3D, bool isAnimated, PrefabDef& def) {
    if (isObj3D) {
        def.kind = PrefabKind::kObject3D;
        def.isAnimated = false;
        auto* obj = static_cast<Object3DInstance*>(selected);
        def.modelDir = obj->GetDirectoryPath();
        def.modelFile = obj->GetModelFileName();
        def.defaultScale = obj->GetScale();
        def.defaultRotate = obj->GetRotate();
    } else if (isAnimated) {
        def.kind = PrefabKind::kAnimated;
        def.isAnimated = true;
        auto* obj = static_cast<AnimatedObject3DInstance*>(selected);
        def.modelDir = obj->GetDirectoryPath();
        def.modelFile = obj->GetModelFileName();
        def.defaultScale = obj->GetScale();
        def.defaultRotate = obj->GetRotate();
    } else { // isPrimitive
        def.kind = PrefabKind::kPrimitive;
        def.isAnimated = false;
        auto* prim = static_cast<PrimitiveInstance*>(selected);
        const auto& tr = prim->GetMesh().GetTransform();
        def.defaultScale = tr.scale;
        def.defaultRotate = tr.rotate;

        auto& pp = def.primitiveParams;
        pp.primitiveType = static_cast<int>(prim->GetPrimitiveType());
        pp.texturePath   = prim->GetTextureFilePath();
        pp.color         = prim->GetMesh().GetColor();
        pp.blendMode     = static_cast<int>(prim->GetMesh().GetBlendMode());
        pp.depthWrite    = prim->GetMesh().GetDepthWrite();
        pp.alphaReference = prim->GetAlphaReference();
        pp.cullBackface  = prim->GetCullBackface();
        pp.samplerMode   = prim->GetSamplerMode();
        pp.uvAutoScroll  = prim->GetAutoScroll();
        pp.uvScrollSpeed = prim->GetScrollSpeed();
        pp.uvOffset      = prim->GetManualUVOffset();
        pp.uvScale       = prim->GetUVScale();
        pp.uvFlipU       = prim->GetFlipU();
        pp.uvFlipV       = prim->GetFlipV();
        pp.billboardMode = prim->GetMesh().GetBillboardMode();
        pp.timeGroup     = prim->GetTimeGroup();
        pp.ringParams     = prim->GetRingParams();
        pp.cylinderParams = prim->GetCylinderParams();
        pp.helixParams    = prim->GetHelixParams();
    }
}

/// <summary>プレハブにコライダーと、タグが使うバトル系の項目・スロットを写す</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="def">写す先</param>
void CapturePrefabComponents(IImGuiEditable* selected, const GameInspectorView& view, PrefabDef& def) {
    const auto& col = Gameplay::Of(selected).GetCollider();
    if (col.enabled) {
        def.hasCollider = true;
        def.colliderShape = col.shape;
        def.colliderOffset = col.offset;
        def.colliderRadius = col.radius;
        def.colliderHalfExtents = col.halfExtents;
        def.colliderCapsuleRadius = col.capsuleRadius;
        def.colliderCapsuleHeight = col.capsuleHeight;
    }

    // バトル系：タグが使う項目だけプレハブに保存する
    const HP& hp = Gameplay::Of(selected).GetHP();
    if (view.showHP && hp.enabled) {
        def.hasHP = true;
        def.maxHP = hp.maxHP;
    }
    // ダメージ：敵側=固定ダメージ / 自機攻撃=攻撃倍率（どちらも DamageDealer）
    const DamageDealer& dd = Gameplay::Of(selected).GetDamageDealer();
    if ((view.showRawDamage || view.showAtkMultiplier) && dd.enabled) {
        def.hasDamageDealer = true;
        def.damage = dd.damage;
        def.attackMultiplier = dd.multiplier;
        def.guardable = dd.guardable;
        def.dodgeable = dd.dodgeable;
        def.justDodgeable = dd.justDodgeable;
    }
    if (view.showAttackPower && Gameplay::Of(selected).HasAttackPower()) {
        def.hasAttackPower = true;
        def.attackPower = Gameplay::Of(selected).GetAttackPower();
    }
    const BulletParams& bp = Gameplay::Of(selected).GetBulletParams();
    if (view.showBullet && bp.enabled) {
        def.hasBullet            = true;
        def.bulletSpeed          = bp.speed;
        def.bulletLifetime       = bp.lifetime;
        def.bulletHomingStrength = bp.homingStrength;
        def.bulletStrongHomingStrength = bp.strongHomingStrength;
        def.bulletColliderGrowth = bp.colliderGrowth;
        def.bulletPenetrate           = bp.penetrate;
        def.bulletPenetrateDamageRate = bp.penetrateDamageRate;
        def.bulletPenetrateEffect     = bp.penetrateEffect;
    }
    const MeleeParams& mp = Gameplay::Of(selected).GetMeleeParams();
    if (view.showMelee && mp.enabled) {
        def.hasMelee            = true;
        def.meleeStartup        = mp.startup;
        def.meleeActiveDuration = mp.activeDuration;
        def.meleeOffset         = mp.offset;
        def.meleeComboWindow    = mp.comboWindow;
        def.meleeRecovery       = mp.recovery;
        def.meleeCleanWindow     = mp.cleanWindow;
        def.meleeCleanMultiplier = mp.cleanMultiplier;
        def.meleeLateMultiplier  = mp.lateMultiplier;
    }
    const CarrierParams& cp = Gameplay::Of(selected).GetCarrierParams();
    if (view.showCarrier && cp.enabled) {
        def.hasCarrier               = true;
        def.carrierChildLifetimeSec  = cp.childLifetimeSec;
        def.carrierChildWanderRadius = cp.childWanderRadius;
        def.carrierChildMoveSpeed    = cp.childMoveSpeed;
        def.carrierChildSpawnDrop    = cp.childSpawnDrop;
        def.carrierChildDropDistance = cp.childDropDistance;
        def.carrierChildDropTime     = cp.childDropTime;
    }
    const MovementParams& mv = Gameplay::Of(selected).GetMovementParams();
    if (view.showMovement && mv.enabled) {
        def.hasMovement        = true;
        def.movementType       = mv.movementType;
        def.moveSpeed          = mv.moveSpeed;
        def.hoverApproachSpeed = mv.hoverApproachSpeed;
        def.hoverHoldDuration  = mv.hoverHoldDuration;
        def.hoverTeleport      = mv.hoverTeleport;
    }
    const ChargeParams& chp = Gameplay::Of(selected).GetChargeParams();
    if (view.showCharge && chp.enabled) {
        def.hasCharge        = true;
        def.chargeStage1Time = chp.stage1Time;
        def.chargeStage2Time = chp.stage2Time;
        def.chargeFireRate   = chp.fireRate;
    }
    const PrecisionParams& prp = Gameplay::Of(selected).GetPrecisionParams();
    if (view.showPrecision && prp.enabled) {
        def.hasPrecision       = true;
        def.precisionSpeedAdd  = prp.speedAdd;
        def.precisionHomingAdd = prp.homingAdd;
    }
    const WeaponParams& wpS = Gameplay::Of(selected).GetWeaponParams();
    if (view.showWeapon) {
        def.hasWeapon             = true;
        def.weaponEnabled         = wpS.enabled;
        def.weaponBone            = wpS.bone;
        def.weaponOffsetTranslate = wpS.offsetTranslate;
        def.weaponOffsetRotate    = wpS.offsetRotate;
        def.weaponOffsetScale     = wpS.offsetScale;
        def.weaponModelDir        = wpS.modelDir;
        def.weaponModelFile       = wpS.modelFile;
    }
    // ScoreValue（Enemy/Boss のみ反映）
    if (view.showScore) {
        def.scoreValue = Gameplay::Of(selected).GetScoreValue();
    }
    // エフェクトスロットをまるごと保存
    def.effects = Gameplay::Of(selected).GetEffects();
    // 弾プレハブスロットをまるごと保存
    def.bulletPrefabs = Gameplay::Of(selected).GetBulletPrefabs();
}

/// <summary>選択中のエンティティからプレハブを作って保存し、一覧を読み直す（同じ名前のプレハブの質感は引き継ぐ）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
/// <param name="isObj3D">Object3D か</param>
/// <param name="isAnimated">AnimatedObject3D か（どちらでもなければ Primitive）</param>
/// <param name="prefabName">プレハブの名前</param>
void SavePrefabFromSelection(IImGuiEditable* selected, const GameInspectorView& view, bool isObj3D, bool isAnimated, const char* prefabName) {
    PrefabDef def{};
    def.name = prefabName;
    def.tag = Gameplay::Of(selected).GetTag();

    CapturePrefabShape(selected, isObj3D, isAnimated, def);
    CapturePrefabComponents(selected, view, def);
    // 質感（look）は実体に持たせていないので、同じ名前のプレハブから引き継ぐ（消さない）
    if (const PrefabDef* old = PrefabManager::GetInstance()->Find(def.name)) {
        if (old->hasLook) {
            def.hasLook = true;
            def.look = old->look;
        }
    }
    std::string path = std::string(PrefabManager::GetPrefabDir())
        + "/" + def.name + ".json";
    bool ok = PrefabManager::Save(def, path);
    LogBuffer::GetInstance()->Add(
        ok ? ("Prefab saved: " + path)
           : ("Prefab save FAILED: " + path),
        ok ? LogBuffer::Level::kInfo : LogBuffer::Level::kError);
    if (ok) {
        PrefabManager::GetInstance()->Rescan();
    }
}

/// <summary>Save as Prefab 欄（Object3D / AnimatedObject3D / Primitive 対応）</summary>
/// <param name="selected">選択中のエンティティ</param>
/// <param name="view">タグと表示フラグ</param>
void DrawSavePrefabSection(IImGuiEditable* selected, const GameInspectorView& view) {
    const std::string typeName = selected->GetTypeName();
    const bool isObj3D    = (typeName == "Object3D");
    const bool isAnimated = (typeName == "AnimatedObject3D");
    const bool isPrimitive = (typeName == "Primitive");
    if (!(isObj3D || isAnimated || isPrimitive)) {
        return;
    }
    ImGui::Separator();
    if (ImGui::CollapsingHeader("Prefab", ImGuiTreeNodeFlags_DefaultOpen)) {
        static char sPrefabNameBuf[kNameBufferSize] = "";
        static IImGuiEditable* sLastSelected = nullptr;
        if (selected != sLastSelected) {
            std::snprintf(sPrefabNameBuf, sizeof(sPrefabNameBuf), "%s",
                selected->GetName().c_str());
            sLastSelected = selected;
        }
        ImGui::InputText("Prefab Name", sPrefabNameBuf, sizeof(sPrefabNameBuf));
        if (ImGui::Button("Save as Prefab")) {
            SavePrefabFromSelection(selected, view, isObj3D, isAnimated, sPrefabNameBuf);
        }
    }
}

#endif // _DEBUG

/// <summary>Inspector の「ゲーム固有欄」本体。選択中エンティティを受け取って描画する（Debug ビルドのみ）</summary>
/// <param name="selected">選択中のエンティティ</param>
void DrawGameComponents(IImGuiEditable* selected) {
#ifdef _DEBUG
    if (!selected) {
        return;
    }

    const GameInspectorView view = MakeGameInspectorView(selected);
    DrawBattleSection(selected, view);
    DrawEffectSlotsSection(selected, view);
    DrawSavePrefabSection(selected, view);

#else
    (void)selected;
#endif // _DEBUG
}

} // namespace

namespace GameInspectorSections {

void Register() {
    ImGuiManager::GetInstance()->AddInspectorSection("Game Components", &DrawGameComponents);
}

} // namespace GameInspectorSections
