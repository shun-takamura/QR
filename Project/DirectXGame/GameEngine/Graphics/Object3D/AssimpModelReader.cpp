#include "AssimpModelReader.h"
#include "ModelInstance.h"
#include "MathUtility.h"
#include <cassert>
#include <filesystem>

namespace ArcanaEngine {

namespace AssimpModelReader {

	unsigned int GetImportFlags() {
		return aiProcess_FlipWindingOrder | aiProcess_FlipUVs | aiProcess_Triangulate | aiProcess_CalcTangentSpace;
	}

	Node ReadNode(const aiNode* node) {
		Node result;

		// assimpの行列をSRTに分解する（Decomposeはassimpの関数）
		aiVector3D scale, translate;
		aiQuaternion rotate;
		node->mTransformation.Decompose(scale, rotate, translate);

		// 右手系→左手系の変換
		result.transform.scale = { scale.x, scale.y, scale.z };               // Scaleはそのまま
		result.transform.rotate = { rotate.x, -rotate.y, -rotate.z, rotate.w }; // x軸を反転、回転方向が逆なので軸も反転
		result.transform.translate = { -translate.x, translate.y, translate.z };  // x軸を反転

		// localMatrixを再構築（Quaternion版MakeAffineMatrix）
		result.localMatrix = MakeAffineMatrix(
			result.transform.scale, result.transform.rotate, result.transform.translate);

		result.name = node->mName.C_Str();
		result.children.resize(node->mNumChildren);
		for (uint32_t childIndex = 0; childIndex < node->mNumChildren; ++childIndex) {
			result.children[childIndex] = ReadNode(node->mChildren[childIndex]);
		}
		return result;
	}

	uint32_t AppendMeshGeometry(const aiMesh* mesh, ModelData& out) {
		assert(mesh->HasNormals());
		assert(mesh->HasTextureCoords(0));

		// 複数メッシュ対応：このmeshの頂点が始まる位置を記録
		const uint32_t vertexOffset = static_cast<uint32_t>(out.vertices.size());

		// 頂点解析
		for (uint32_t vertexIndex = 0; vertexIndex < mesh->mNumVertices; ++vertexIndex) {
			const aiVector3D& position = mesh->mVertices[vertexIndex];
			const aiVector3D& normal = mesh->mNormals[vertexIndex];
			const aiVector3D& texcoord = mesh->mTextureCoords[0][vertexIndex];

			VertexData vertex;
			vertex.position = { -position.x, position.y, position.z, 1.0f };
			vertex.normal = { -normal.x, normal.y, normal.z };
			vertex.texcoord = { texcoord.x, texcoord.y };
			// tangent（X 反転と整合。handedness は簡易に +1）
			vertex.tangent = { 1.0f, 0.0f, 0.0f, 1.0f };
			if (mesh->HasTangentsAndBitangents()) {
				const aiVector3D& tangent = mesh->mTangents[vertexIndex];
				vertex.tangent = { -tangent.x, tangent.y, tangent.z, 1.0f };
			}
			out.vertices.push_back(vertex);
		}

		// Index解析
		for (uint32_t faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex) {
			const aiFace& face = mesh->mFaces[faceIndex];
			assert(face.mNumIndices == kTriangleVertexCount);
			for (uint32_t element = 0; element < face.mNumIndices; ++element) {
				out.indices.push_back(vertexOffset + face.mIndices[element]);
			}
		}
		return vertexOffset;
	}

	void ReadDiffuseTexture(const aiScene* scene, const std::string& modelFilePath, MaterialData& out) {
		for (uint32_t materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex) {
			const aiMaterial* material = scene->mMaterials[materialIndex];
			if (material->GetTextureCount(aiTextureType_DIFFUSE) != 0) {
				aiString textureFilePath;
				material->GetTexture(aiTextureType_DIFFUSE, 0, &textureFilePath);
				// モデルファイルのあるディレクトリを基準にテクスチャパスを解決
				const std::string modelDirectory = std::filesystem::path(modelFilePath).parent_path().string();
				const std::filesystem::path fullPath = std::filesystem::path(modelDirectory) / textureFilePath.C_Str();
				out.textureFilePath = fullPath.lexically_normal().string();
			}
		}
	}
}

} // namespace ArcanaEngine
