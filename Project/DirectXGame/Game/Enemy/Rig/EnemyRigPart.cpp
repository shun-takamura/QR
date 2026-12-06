#include "EnemyRigPart.h"

#include "IEnemyRigHost.h"
#include "SurfaceSnap.h"
#include "IImGuiEditable.h"
#include "Object3DInstance.h"
#include "Components/Gameplay.h"
#include "Components/PrefabManager.h"
#include "Json/JsonValue.h"
#include "Json/JsonParser.h"
#include "Json/JsonWriter.h"
#include "Json/JsonVector.h"
#include "MathUtility.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#ifdef _DEBUG
#include "imgui.h"
#endif

namespace {
	constexpr const char* kTuningPath = "Resources/Json/Tuning/EnemyRig.json";
	// JSON の字下げ
	constexpr int kJsonIndentWidth = 2;
	// 文字列の入力欄の長さ
	constexpr size_t kNameBufferSize = 64;
	// これより短いベクトルは長さ 0 とみなす
	constexpr float kNearZeroLength = 1e-5f;
	// これより短い寄る時間は即座に寄せる [秒]
	constexpr float kMinSmoothTime = 1e-4f;
	// 抱えた球を抱え直し終えた割合
	constexpr float kHeldFull = 1.0f;

	Vector3 Add(const Vector3& a, const Vector3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	Vector3 Sub(const Vector3& a, const Vector3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	Vector3 Mul(const Vector3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	float Dot3(const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	Vector3 Cross3(const Vector3& a, const Vector3& b) {
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}
	/// <summary>正規化する（長さがほぼ 0 なら fallback）</summary>
	/// <param name="v">ベクトル</param>
	/// <param name="fallback">長さ 0 のときに返す向き</param>
	/// <returns>単位ベクトル</returns>
	Vector3 Normalized(const Vector3& v, const Vector3& fallback) {
		const float l = std::sqrt(Dot3(v, v));
		return l > kNearZeroLength ? Mul(v, 1.0f / l) : fallback;
	}

	/// <summary>右・上・前の 3 軸（左手系：右 = 上 × 前）</summary>
	struct Basis {
		Vector3 right{ 1.0f, 0.0f, 0.0f };
		Vector3 up{ 0.0f, 1.0f, 0.0f };
		Vector3 forward{ 0.0f, 0.0f, 1.0f };
	};

	/// <summary>前と、だいたいの上から 3 軸を作る</summary>
	/// <param name="forward">前</param>
	/// <param name="upHint">だいたいの上（前と平行なら別の軸を使う）</param>
	/// <returns>3 軸</returns>
	Basis MakeBasis(const Vector3& forward, const Vector3& upHint) {
		Basis b;
		b.forward = Normalized(forward, { 0.0f, 0.0f, 1.0f });
		Vector3 r = Cross3(upHint, b.forward);
		if (Dot3(r, r) < kNearZeroLength) {
			r = Cross3({ 1.0f, 0.0f, 0.0f }, b.forward);
		}
		b.right = Normalized(r, { 1.0f, 0.0f, 0.0f });
		b.up = Cross3(b.forward, b.right);
		return b;
	}

	/// <summary>敵の向き（ビルボードのピッチ・ヨー）から 3 軸を作る（GameScene のビルボードと同じ式）</summary>
	/// <param name="e">敵</param>
	/// <returns>3 軸</returns>
	Basis BasisOf(IImGuiEditable* e) {
		Vector3 rot{ 0.0f, 0.0f, 0.0f };
		if (const Vector3* r = e->GetEditableRotate()) {
			rot = *r;
		}
		const float cp = std::cos(rot.x);
		return MakeBasis({ std::sin(rot.y) * cp, -std::sin(rot.x), std::cos(rot.y) * cp }, { 0.0f, 1.0f, 0.0f });
	}

	/// <summary>右の軸まわりに回す（+ で前が下を向く）</summary>
	/// <param name="b">3 軸</param>
	/// <param name="angle">角度 [ラジアン]</param>
	/// <returns>回した 3 軸</returns>
	Basis Pitch(const Basis& b, float angle) {
		const float c = std::cos(angle), s = std::sin(angle);
		Basis o;
		o.right = b.right;
		o.up = Add(Mul(b.up, c), Mul(b.forward, s));
		o.forward = Sub(Mul(b.forward, c), Mul(b.up, s));
		return o;
	}

	/// <summary>上の軸まわりに回す</summary>
	/// <param name="b">3 軸</param>
	/// <param name="angle">角度 [ラジアン]</param>
	/// <returns>回した 3 軸</returns>
	Basis Yaw(const Basis& b, float angle) {
		const float c = std::cos(angle), s = std::sin(angle);
		Basis o;
		o.up = b.up;
		o.forward = Add(Mul(b.forward, c), Mul(b.right, s));
		o.right = Sub(Mul(b.right, c), Mul(b.forward, s));
		return o;
	}

	/// <summary>3 軸で表した点をワールドへ</summary>
	/// <param name="origin">3 軸の原点</param>
	/// <param name="b">3 軸</param>
	/// <param name="local">右・上・前の成分</param>
	/// <returns>ワールドの点</returns>
	Vector3 ToWorld(const Vector3& origin, const Basis& b, const Vector3& local) {
		return Add(origin, Add(Mul(b.right, local.x), Add(Mul(b.up, local.y), Mul(b.forward, local.z))));
	}

	/// <summary>部品の位置・向き・大きさを行列で当てる（描画）。位置は当たり判定にも使うので Translate にも書く</summary>
	/// <param name="e">部品</param>
	/// <param name="pos">原点（ワールド）</param>
	/// <param name="b">3 軸</param>
	/// <param name="scale">大きさ</param>
	void ApplyPose(IImGuiEditable* e, const Vector3& pos, const Basis& b, float scale) {
		if (!e) {
			return;
		}
		if (Vector3* t = e->GetEditableTranslate()) {
			*t = pos;
		}
		auto* obj = dynamic_cast<Object3DInstance*>(e);
		if (!obj) {
			return;
		}
		// 行ベクトル規約：0〜2 行目が拡大込みの右・上・前、3 行目が位置
		Matrix4x4 m = MakeIdentity4x4();
		const Vector3 axes[] = { Mul(b.right, scale), Mul(b.up, scale), Mul(b.forward, scale) };
		for (int i = 0; i < 3; ++i) {
			m.m[i][0] = axes[i].x;
			m.m[i][1] = axes[i].y;
			m.m[i][2] = axes[i].z;
			m.m[i][3] = 0.0f;
		}
		m.m[3][0] = pos.x;
		m.m[3][1] = pos.y;
		m.m[3][2] = pos.z;
		m.m[3][3] = 1.0f;
		obj->SetWorldMatrixOverride(m);
	}

	/// <summary>指数で目標へ寄せる時の、このフレームの補間率</summary>
	/// <param name="dt">経過時間 [秒]</param>
	/// <param name="smoothTime">寄る時間の目安 [秒]</param>
	/// <returns>補間率（0〜1）</returns>
	float ExpBlend(float dt, float smoothTime) {
		return smoothTime > kMinSmoothTime ? 1.0f - std::exp(-dt / smoothTime) : 1.0f;
	}

	/// <summary>JSON の数を float で読む</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="v">読み込み先（無ければそのまま）</param>
	void ReadFloat(const JsonValue& node, const char* key, float& v) {
		v = static_cast<float>(node[key].AsDouble(v));
	}
	/// <summary>JSON の 3 要素の配列を読む</summary>
	/// <param name="node">読む欄</param>
	/// <param name="key">キー</param>
	/// <param name="v">読み込み先（無ければそのまま）</param>
	void ReadVec(const JsonValue& node, const char* key, Vector3& v) {
		v = ReadVector3(node[key], v);
	}
#ifdef _DEBUG
	/// <summary>文字列の入力欄</summary>
	/// <param name="label">見出し</param>
	/// <param name="s">編集する文字列</param>
	void InputString(const char* label, std::string& s) {
		char buf[kNameBufferSize];
		std::snprintf(buf, sizeof(buf), "%s", s.c_str());
		if (ImGui::InputText(label, buf, sizeof(buf))) {
			s = buf;
		}
	}
#endif
}

void EnemyRigPart::Initialize(IEnemyRigHost* host) {
	host_ = host;
	LoadTuning();
}

bool EnemyRigPart::KindOf(const std::string& prefab, Kind& out) const {
	if (prefab.empty()) {
		return false;
	}
	if (prefab == turretPrefab_) {
		out = Kind::Turret;
		return true;
	}
	if (prefab == rusherPrefab_) {
		out = Kind::Rusher;
		return true;
	}
	if (prefab == createBallPrefab_) {
		out = Kind::CreateBall;
		return true;
	}
	return false;
}

void EnemyRigPart::Update(float dt) {
	if (!host_) {
		return;
	}
	// ----- 消えた敵（・同じ番地に別の敵が出た）の部品を消す -----
	for (Rig& rig : rigs_) {
		const bool alive = rig.owner && host_->IsRigEntityAlive(rig.owner)
			&& Gameplay::Of(rig.owner).GetPrefabName() == rig.prefab;
		if (!alive) {
			DestroyPieces(rig);
			owners_.erase(rig.owner);
			rig.owner = nullptr;
		}
	}
	rigs_.erase(std::remove_if(rigs_.begin(), rigs_.end(), [](const Rig& r) { return r.owner == nullptr; }), rigs_.end());

	// ----- 新しく出た敵に部品を付ける -----
	enemiesScratch_.clear();
	host_->CollectRigEnemies(enemiesScratch_);
	for (IImGuiEditable* e : enemiesScratch_) {
		if (!e || owners_.contains(e)) {
			continue;
		}
		const std::string& prefab = Gameplay::Of(e).GetPrefabName();
		Kind kind{};
		if (KindOf(prefab, kind)) {
			Attach(e, kind, prefab);
		}
	}

	// ----- 部品をコアに合わせて動かす -----
	for (Rig& rig : rigs_) {
		Pose(rig, dt);
	}
}

void EnemyRigPart::Attach(IImGuiEditable* owner, Kind kind, const std::string& prefab) {
	const Vector3* op = owner->GetEditableTranslate();
	if (!op) {
		return;
	}
	Rig rig;
	rig.owner = owner;
	rig.prefab = prefab;
	rig.kind = kind;
	auto spawn = [&](const std::string& piecePrefab) -> IImGuiEditable* {
		IImGuiEditable* p = host_->SpawnRigEntity(piecePrefab, *op);
		if (p) {
			pieces_.insert(p);
			// 外殻に当たった攻撃の重複判定はコア単位で数える
			Gameplay::Of(p).SetDamageOwner(owner);
		}
		return p;
	};

	switch (kind) {
	case Kind::Turret: {
		rig.pieceA = spawn(turret_.bodyPrefab);
		// 近くの地形・置物の面へ吸着する。見つからなければコアの真下に地面があるものとして置く
		Vector3 point{}, normal{};
		if (host_->FindNearestSurface(*op, turret_.snapDistance, point, normal)) {
			rig.mountPoint = point;
			rig.mountNormal = normal;
		} else {
			rig.mountPoint = { op->x, op->y - turret_.coreHeight, op->z };
			rig.mountNormal = { 0.0f, 1.0f, 0.0f };
		}
		// 三脚の前は、面に沿ってカメラ（自機の来る方）へ向ける
		const Vector3 toCam = Sub(host_->GetRigCameraPos(), rig.mountPoint);
		Vector3 along = Sub(toCam, Mul(rig.mountNormal, Dot3(toCam, rig.mountNormal)));
		rig.mountForward = MakeBasis(Normalized(along, { 0.0f, 0.0f, 1.0f }), rig.mountNormal).forward;
		// コアは三脚の上（面から coreHeight）。固定砲台なのでこの後は動かない
		Vector3* t = owner->GetEditableTranslate();
		*t = Add(rig.mountPoint, Mul(rig.mountNormal, turret_.coreHeight));
		break;
	}
	case Kind::Rusher:
		rig.pieceA = spawn(rusher_.skullPrefab);
		rig.pieceB = spawn(rusher_.jawPrefab);
		break;
	case Kind::CreateBall:
		rig.pieceA = spawn(createBall_.ballPrefab);
		Gameplay::Of(owner).GetRigState().heldBall = kHeldFull;
		break;
	default:
		break;
	}
	owners_.insert(owner);
	rigs_.push_back(rig);
	Pose(rigs_.back(), 0.0f);
}

void EnemyRigPart::DestroyPieces(Rig& rig) {
	for (IImGuiEditable** p : { &rig.pieceA, &rig.pieceB }) {
		if (*p) {
			pieces_.erase(*p);
			if (host_ && host_->IsRigEntityAlive(*p)) {
				host_->DestroyRigEntity(*p);
			}
			*p = nullptr;
		}
	}
}

void EnemyRigPart::Pose(Rig& rig, float dt) {
	IImGuiEditable* owner = rig.owner;
	const Vector3* op = owner ? owner->GetEditableTranslate() : nullptr;
	if (!op) {
		return;
	}
	EnemyRigState& state = Gameplay::Of(owner).GetRigState();

	switch (rig.kind) {
	case Kind::Turret: {
		// 三脚は面に付いたまま（モデルの原点は底面の中心、+Y が面の外）
		const Basis mount = MakeBasis(rig.mountForward, rig.mountNormal);
		Basis body;
		body.up = rig.mountNormal;
		body.forward = mount.forward;
		body.right = Cross3(body.up, body.forward);
		ApplyPose(rig.pieceA, rig.mountPoint, body, turret_.bodyScale);
		break;
	}
	case Kind::Rusher: {
		state.open += (state.openTarget - state.open) * ExpBlend(dt, rusher_.openSmoothTime);
		state.armored = state.open < rusher_.armoredBelow;
		const Basis core = BasisOf(owner);
		const float skullPitch = rusher_.skullClosedPitch + (rusher_.skullOpenPitch - rusher_.skullClosedPitch) * state.open;
		const float jawPitch = rusher_.jawClosedPitch + (rusher_.jawOpenPitch - rusher_.jawClosedPitch) * state.open;
		ApplyPose(rig.pieceA, ToWorld(*op, core, rusher_.skullHinge), Pitch(core, skullPitch), rusher_.skullScale);
		ApplyPose(rig.pieceB, ToWorld(*op, core, rusher_.jawHinge), Pitch(core, jawPitch), rusher_.jawScale);
		// 外殻の判定（球）。口が開いている間は切る（前から撃つとコアに届く）
		if (rig.pieceA) {
			GameplayComponents& g = Gameplay::Of(rig.pieceA);
			g.GetCollider().radius = rusher_.shellRadius;
			g.GetCollider().enabled = state.armored;
			const Vector3 axes[] = { core.right, core.up, core.forward };
			g.SetColliderPose(ToWorld(*op, core, rusher_.shellCenter), axes);
		}
		break;
	}
	case Kind::CreateBall: {
		// 投げた球が残っている間は抱え直さない（球が消えてから作り始める）
		if (!state.ballOut) {
			const float regrow = createBall_.regrowTime > kMinSmoothTime ? dt / createBall_.regrowTime : kHeldFull;
			state.heldBall = (std::min)(kHeldFull, state.heldBall + regrow);
		}
		rig.spin += createBall_.spinSpeed * dt;
		const Basis core = BasisOf(owner);
		ApplyPose(rig.pieceA, ToWorld(*op, core, createBall_.ballOffset), Yaw(core, rig.spin),
			createBall_.ballScale * state.heldBall);
		break;
	}
	default:
		break;
	}
}

void EnemyRigPart::Clear() {
	for (Rig& rig : rigs_) {
		DestroyPieces(rig);
	}
	rigs_.clear();
	owners_.clear();
	pieces_.clear();
	SurfaceSnap::ClearCache();
}

bool EnemyRigPart::IsRigEntity(const IImGuiEditable* e) const {
	return e && pieces_.contains(e);
}

bool EnemyRigPart::GetHeldBallPose(IImGuiEditable* owner, Vector3& outPos, float& outScale) const {
	for (const Rig& rig : rigs_) {
		if (rig.owner != owner || rig.kind != Kind::CreateBall) {
			continue;
		}
		const Vector3* op = owner->GetEditableTranslate();
		if (!op) {
			return false;
		}
		outPos = ToWorld(*op, BasisOf(owner), createBall_.ballOffset);
		outScale = createBall_.ballScale;
		return true;
	}
	return false;
}

bool EnemyRigPart::GetMuzzle(IImGuiEditable* owner, float muzzle, Vector3& outPos, Vector3& outForward) {
	const Vector3* op = owner ? owner->GetEditableTranslate() : nullptr;
	if (!op) {
		return false;
	}
	outForward = BasisOf(owner).forward;
	outPos = Add(*op, Mul(outForward, muzzle));
	return true;
}

bool EnemyRigPart::LoadTuning() {
	if (!std::filesystem::exists(kTuningPath)) {
		return false;
	}
	const auto result = JsonParser::ParseFile(kTuningPath);
	if (!result.success) {
		return false;
	}
	const JsonValue& root = result.value;
	if (const JsonValue& n = root["turret"]; n.IsObject()) {
		turretPrefab_ = n["prefab"].AsString(turretPrefab_);
		turret_.bodyPrefab = n["bodyPrefab"].AsString(turret_.bodyPrefab);
		ReadFloat(n, "bodyScale", turret_.bodyScale);
		ReadFloat(n, "coreHeight", turret_.coreHeight);
		ReadFloat(n, "snapDistance", turret_.snapDistance);
	}
	if (const JsonValue& n = root["rusher"]; n.IsObject()) {
		rusherPrefab_ = n["prefab"].AsString(rusherPrefab_);
		rusher_.skullPrefab = n["skullPrefab"].AsString(rusher_.skullPrefab);
		rusher_.jawPrefab = n["jawPrefab"].AsString(rusher_.jawPrefab);
		ReadFloat(n, "skullScale", rusher_.skullScale);
		ReadFloat(n, "jawScale", rusher_.jawScale);
		ReadVec(n, "skullHinge", rusher_.skullHinge);
		ReadVec(n, "jawHinge", rusher_.jawHinge);
		ReadFloat(n, "skullClosedPitch", rusher_.skullClosedPitch);
		ReadFloat(n, "skullOpenPitch", rusher_.skullOpenPitch);
		ReadFloat(n, "jawClosedPitch", rusher_.jawClosedPitch);
		ReadFloat(n, "jawOpenPitch", rusher_.jawOpenPitch);
		ReadFloat(n, "openSmoothTime", rusher_.openSmoothTime);
		ReadFloat(n, "armoredBelow", rusher_.armoredBelow);
		ReadVec(n, "shellCenter", rusher_.shellCenter);
		ReadFloat(n, "shellRadius", rusher_.shellRadius);
	}
	if (const JsonValue& n = root["createBall"]; n.IsObject()) {
		createBallPrefab_ = n["prefab"].AsString(createBallPrefab_);
		createBall_.ballPrefab = n["ballPrefab"].AsString(createBall_.ballPrefab);
		ReadVec(n, "ballOffset", createBall_.ballOffset);
		ReadFloat(n, "ballScale", createBall_.ballScale);
		ReadFloat(n, "regrowTime", createBall_.regrowTime);
		ReadFloat(n, "spinSpeed", createBall_.spinSpeed);
	}
	return true;
}

void EnemyRigPart::SaveTuning() const {
	JsonValue root = JsonValue::MakeObject();
	root["_comment"] = JsonValue(std::string("敵に付く部品（27_EnemyModels.md）。位置はコアの中心からの右・上・前 [m]、角度は前が上へ向く方が負 [rad]"));
	{
		JsonValue n = JsonValue::MakeObject();
		n["prefab"] = JsonValue(turretPrefab_);
		n["bodyPrefab"] = JsonValue(turret_.bodyPrefab);
		n["bodyScale"] = JsonValue(static_cast<double>(turret_.bodyScale));
		n["coreHeight"] = JsonValue(static_cast<double>(turret_.coreHeight));
		n["snapDistance"] = JsonValue(static_cast<double>(turret_.snapDistance));
		root["turret"] = std::move(n);
	}
	{
		JsonValue n = JsonValue::MakeObject();
		n["prefab"] = JsonValue(rusherPrefab_);
		n["skullPrefab"] = JsonValue(rusher_.skullPrefab);
		n["jawPrefab"] = JsonValue(rusher_.jawPrefab);
		n["skullScale"] = JsonValue(static_cast<double>(rusher_.skullScale));
		n["jawScale"] = JsonValue(static_cast<double>(rusher_.jawScale));
		n["skullHinge"] = MakeVector3(rusher_.skullHinge);
		n["jawHinge"] = MakeVector3(rusher_.jawHinge);
		n["skullClosedPitch"] = JsonValue(static_cast<double>(rusher_.skullClosedPitch));
		n["skullOpenPitch"] = JsonValue(static_cast<double>(rusher_.skullOpenPitch));
		n["jawClosedPitch"] = JsonValue(static_cast<double>(rusher_.jawClosedPitch));
		n["jawOpenPitch"] = JsonValue(static_cast<double>(rusher_.jawOpenPitch));
		n["openSmoothTime"] = JsonValue(static_cast<double>(rusher_.openSmoothTime));
		n["armoredBelow"] = JsonValue(static_cast<double>(rusher_.armoredBelow));
		n["shellCenter"] = MakeVector3(rusher_.shellCenter);
		n["shellRadius"] = JsonValue(static_cast<double>(rusher_.shellRadius));
		root["rusher"] = std::move(n);
	}
	{
		JsonValue n = JsonValue::MakeObject();
		n["prefab"] = JsonValue(createBallPrefab_);
		n["ballPrefab"] = JsonValue(createBall_.ballPrefab);
		n["ballOffset"] = MakeVector3(createBall_.ballOffset);
		n["ballScale"] = JsonValue(static_cast<double>(createBall_.ballScale));
		n["regrowTime"] = JsonValue(static_cast<double>(createBall_.regrowTime));
		n["spinSpeed"] = JsonValue(static_cast<double>(createBall_.spinSpeed));
		root["createBall"] = std::move(n);
	}
	std::filesystem::path path(kTuningPath);
	if (path.has_parent_path()) {
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
	}
	JsonWriter::WriteFile(kTuningPath, root, { true, kJsonIndentWidth });
}

void EnemyRigPart::OnImGui() {
#ifdef _DEBUG
	ImGui::Text("Rigs: %d  Pieces: %d", static_cast<int>(rigs_.size()), static_cast<int>(pieces_.size()));
	if (ImGui::TreeNode("Turret##EnemyRig")) {
		InputString("Prefab", turretPrefab_);
		InputString("Body Prefab", turret_.bodyPrefab);
		ImGui::DragFloat("Body Scale", &turret_.bodyScale, 0.02f, 0.1f, 20.0f, "%.2f");
		ImGui::DragFloat("Core Height", &turret_.coreHeight, 0.02f, 0.0f, 20.0f, "%.2f m");
		ImGui::DragFloat("Snap Distance", &turret_.snapDistance, 0.5f, 0.0f, 200.0f, "%.1f m");
		ImGui::TextDisabled("吸着は出た時の 1 回だけ（変えたら敵を出し直す）");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Rusher##EnemyRig")) {
		InputString("Prefab", rusherPrefab_);
		ImGui::DragFloat("Skull Scale", &rusher_.skullScale, 0.02f, 0.1f, 20.0f, "%.2f");
		ImGui::DragFloat("Jaw Scale", &rusher_.jawScale, 0.02f, 0.1f, 20.0f, "%.2f");
		ImGui::DragFloat3("Skull Hinge", &rusher_.skullHinge.x, 0.01f, -10.0f, 10.0f, "%.2f");
		ImGui::DragFloat3("Jaw Hinge", &rusher_.jawHinge.x, 0.01f, -10.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Skull Closed", &rusher_.skullClosedPitch, 0.01f, -3.0f, 3.0f, "%.2f rad");
		ImGui::DragFloat("Skull Open", &rusher_.skullOpenPitch, 0.01f, -3.0f, 3.0f, "%.2f rad");
		ImGui::DragFloat("Jaw Closed", &rusher_.jawClosedPitch, 0.01f, -3.0f, 3.0f, "%.2f rad");
		ImGui::DragFloat("Jaw Open", &rusher_.jawOpenPitch, 0.01f, -3.0f, 3.0f, "%.2f rad");
		ImGui::DragFloat("Open Smooth", &rusher_.openSmoothTime, 0.005f, 0.0f, 2.0f, "%.3f s");
		ImGui::SliderFloat("Armored Below", &rusher_.armoredBelow, 0.0f, 1.0f, "%.2f");
		ImGui::DragFloat3("Shell Center", &rusher_.shellCenter.x, 0.01f, -10.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Shell Radius", &rusher_.shellRadius, 0.02f, 0.1f, 10.0f, "%.2f m");
		// 口の開き方を止まった敵で見るためのボタン
		if (ImGui::Button("Open All")) {
			for (Rig& r : rigs_) {
				if (r.kind == Kind::Rusher) {
					// ポーズ中でもすぐ見えるよう、開き具合もそのまま合わせる
					EnemyRigState& st = Gameplay::Of(r.owner).GetRigState();
					st.openTarget = 1.0f;
					st.open = 1.0f;
				}
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Close All")) {
			for (Rig& r : rigs_) {
				if (r.kind == Kind::Rusher) {
					EnemyRigState& st = Gameplay::Of(r.owner).GetRigState();
					st.openTarget = 0.0f;
					st.open = 0.0f;
				}
			}
		}
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("CreateBall##EnemyRig")) {
		InputString("Prefab", createBallPrefab_);
		ImGui::DragFloat3("Ball Offset", &createBall_.ballOffset.x, 0.01f, -10.0f, 10.0f, "%.2f");
		ImGui::DragFloat("Ball Scale", &createBall_.ballScale, 0.02f, 0.1f, 10.0f, "%.2f");
		ImGui::DragFloat("Regrow Time", &createBall_.regrowTime, 0.05f, 0.0f, 10.0f, "%.2f s");
		ImGui::DragFloat("Spin Speed", &createBall_.spinSpeed, 0.05f, 0.0f, 20.0f, "%.2f rad/s");
		ImGui::TreePop();
	}
	if (ImGui::TreeNode("Look##EnemyRig")) {
		LookImGui();
		ImGui::TreePop();
	}
	if (ImGui::Button("Save##EnemyRig")) {
		SaveTuning();
	}
	ImGui::SameLine();
	if (ImGui::Button("Load##EnemyRig")) {
		LoadTuning();
	}
#endif
}

void EnemyRigPart::LookImGui() {
#ifdef _DEBUG
	// 敵のモデルのプレハブ（Resources/Models/Enemy の下のモデル）だけを並べる
	static constexpr const char* kEnemyModelDir = "Models/Enemy";
	PrefabManager* pm = PrefabManager::GetInstance();
	if (ImGui::BeginCombo("Prefab##Look", lookPrefab_.c_str())) {
		for (const PrefabDef& d : pm->GetAll()) {
			if (d.modelDir.find(kEnemyModelDir) == std::string::npos) {
				continue;
			}
			const bool selected = (d.name == lookPrefab_);
			if (ImGui::Selectable((d.name + (d.hasLook ? "" : "  (look なし)")).c_str(), selected)) {
				lookPrefab_ = d.name;
			}
		}
		ImGui::EndCombo();
	}
	PrefabDef* def = pm->FindMutable(lookPrefab_);
	if (!def) {
		ImGui::TextDisabled("プレハブが見つからない");
		return;
	}
	PrefabLook& look = def->look;
	bool changed = false;
	changed |= ImGui::SliderFloat("Environment##Look", &look.environmentCoefficient, 0.0f, 2.0f, "%.2f");
	changed |= ImGui::Checkbox("Override Material##Look", &look.overrideMaterial);
	if (look.overrideMaterial) {
		changed |= ImGui::SliderFloat("Metallic##Look", &look.metallic, 0.0f, 1.0f, "%.3f");
		changed |= ImGui::SliderFloat("Roughness##Look", &look.roughness, 0.0f, 1.0f, "%.3f");
	}
	changed |= ImGui::DragFloat3("Color Scale##Look", &look.colorScale.x, 0.01f, 0.0f, 8.0f, "%.2f");
	ImGui::TextDisabled("Override を切っても金属度・粗さは戻らない（敵を出し直すと .mat の値）");
	if (changed) {
		def->hasLook = true;
		if (host_) {
			host_->ForEachRigEntityOfPrefab(def->name, [&look](IImGuiEditable* e) { PrefabManager::ApplyLook(e, look); });
		}
	}
	if (ImGui::Button("Save Look##Look")) {
		def->hasLook = true;
		PrefabManager::SaveLook(def->name, look);
	}
	ImGui::SameLine();
	// 調整した全部の敵を書く（look を持つ敵のプレハブだけ）
	if (ImGui::Button("Save All Looks##Look")) {
		for (const PrefabDef& d : pm->GetAll()) {
			if (d.hasLook && d.modelDir.find(kEnemyModelDir) != std::string::npos) {
				PrefabManager::SaveLook(d.name, d.look);
			}
		}
	}
#endif
}
