#pragma once
#include <cstdint>
#include <string>

struct aiNode;
struct aiMesh;
struct aiScene;

namespace ArcanaEngine {

struct Node;
struct ModelData;
struct MaterialData;

/// <summary>
/// assimp（.obj / .gltf など cook 前の形式）からの読み込みの共通部品。静的モデルとスキニングモデルの両方で使う。
/// 右手系→左手系に合わせて X を反転する（読み込みの ReadFile は aiProcess_FlipWindingOrder | aiProcess_FlipUVs を前提）
/// </summary>
namespace AssimpModelReader {

	/// <summary>ReadFile に渡す読み込みの指定（巻き順・V の反転、三角形化、接線の計算）</summary>
	/// <returns>aiPostProcessSteps のフラグ</returns>
	unsigned int GetImportFlags();
	/// <summary>assimp のノードを再帰的に Node へ変換する</summary>
	/// <param name="node">assimp のノード</param>
	/// <returns>変換した Node</returns>
	Node ReadNode(const aiNode* node);
	/// <summary>メッシュ 1 つの頂点とインデックスを足す（インデックスは今までの頂点数ぶんずらす）</summary>
	/// <param name="mesh">assimp のメッシュ（法線と UV が必須）</param>
	/// <param name="out">足す先</param>
	/// <returns>このメッシュの頂点が始まる番号（スキニングの重みをずらすのに使う）</returns>
	uint32_t AppendMeshGeometry(const aiMesh* mesh, ModelData& out);
	/// <summary>拡散色のテクスチャのパスを、モデルのファイルのある所を基準に解決して入れる（無ければ触らない）</summary>
	/// <param name="scene">assimp のシーン</param>
	/// <param name="modelFilePath">モデルのファイルのパス</param>
	/// <param name="out">パスを入れる先</param>
	void ReadDiffuseTexture(const aiScene* scene, const std::string& modelFilePath, MaterialData& out);
}

} // namespace ArcanaEngine
