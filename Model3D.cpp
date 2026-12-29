#include "Model3D.hpp"
#include "Graphics.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>

namespace gps {

    static bool stbiFlipSet = [](){ stbi_set_flip_vertically_on_load(true); return true; }();

    static std::string toLowerCopy(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }

    static bool isColorTexture(const std::string& type, const std::string& path) {
        std::string t = toLowerCopy(type);
        std::string p = toLowerCopy(path);
        if (t.find("specular") != std::string::npos ||
            t.find("roughness") != std::string::npos ||
            t.find("normal") != std::string::npos ||
            t.find("ao") != std::string::npos ||
            t.find("bump") != std::string::npos ||
            t.find("metallic") != std::string::npos) {
            return false;
        }
        if (p.find("specular") != std::string::npos ||
            p.find("roughness") != std::string::npos ||
            p.find("normal") != std::string::npos ||
            p.find("_ao") != std::string::npos) {
            return false;
        }
        return t == "diffusetexture" || t == "ambienttexture";
    }

	void Model3D::LoadModel(std::string fileName, std::string basePath) {
        if (basePath.empty()) {
            std::filesystem::path parent = std::filesystem::path(fileName).parent_path();
            if (!parent.empty()) {
                basePath = (parent / "").string();
            }
        } else {
            basePath = (std::filesystem::path(basePath) / "").string();
        }
		ReadOBJ(fileName, basePath);
	}

	// Draw each mesh from the model
	void Model3D::Draw(const gps::Shader& shaderProgram, const Frustum* frustum, CullingStats& stats,
                       const Model3D* materialSource) {

        // The shared distant chassis keeps the selected driver's original textures.
        const auto& materials = materialSource ? materialSource->meshes : meshes;
        for (size_t i = 0; i < meshes.size(); ++i)
            meshes[i].Draw(shaderProgram, frustum, stats, materials.at(i).textures);
	}

	void Model3D::DrawCached(const gps::Shader& shaderProgram, CullingStats& stats,
                             const Model3D* materialSource) {
        const auto& materials = materialSource ? materialSource->meshes : meshes;
        for (size_t i = 0; i < meshes.size(); ++i)
            meshes[i].DrawCached(shaderProgram, stats, materials.at(i).textures);
	}

	// Draw each mesh once per instance using the instance buffers
	void Model3D::DrawInstanced(const gps::Shader& shaderProgram, GLsizei count) {

		for (int i = 0; i < meshes.size(); i++)
			meshes[i].DrawInstanced(shaderProgram, count);
	}

	void Model3D::SetInstanceBuffer(GLuint vbo) {

		for (int i = 0; i < meshes.size(); i++)
			meshes[i].SetInstanceBuffer(vbo);
	}

	GLuint Model3D::GetInstanceBuffer() {

		return meshes.empty() ? 0 : meshes[0].getBuffers().instanceVBO;
	}

	void Model3D::SetupInstances(const std::vector<glm::mat4>& transforms) {

		for (int i = 0; i < meshes.size(); i++)
			meshes[i].SetupInstances(transforms);
	}

	// Does the parsing of the .obj file and fills in the data structure
	void Model3D::ReadOBJ(std::string fileName, std::string basePath) {

        std::cout << "Loading : " << fileName << std::endl;
		tinyobj::attrib_t attrib;
		std::vector<tinyobj::shape_t> shapes;
		std::vector<tinyobj::material_t> materials;
		int materialId;

		std::string err;
		bool ret = tinyobj::LoadObj(&attrib, &shapes, &materials, &err, fileName.c_str(), basePath.c_str(), GL_TRUE);

		if (!err.empty()) {

			// `err` may contain warning message.
			std::cerr << err << std::endl;
		}

		if (!ret) {
			throw std::runtime_error(std::string("Failed to load OBJ: ") + fileName + (err.empty() ? "" : " - " + err));
		}

		std::cout << "# of shapes    : " << shapes.size() << std::endl;
		std::cout << "# of materials : " << materials.size() << std::endl;

		// Loop over shapes
		for (size_t s = 0; s < shapes.size(); s++) {

			std::vector<gps::Vertex> vertices;
			std::vector<GLuint> indices;
			std::vector<gps::Texture> textures;

            // Reuse triangulated OBJ corners without welding UV or normal seams.
            struct Corner { int normal, uv; GLuint index; };
            std::vector<Corner> recent(attrib.vertices.size() / 3, {-2, -2, 0});
            indices.reserve(shapes[s].mesh.indices.size());
			// Loop over faces(polygon)
			size_t index_offset = 0;
			for (size_t f = 0; f < shapes[s].mesh.num_face_vertices.size(); f++) {

				int fv = shapes[s].mesh.num_face_vertices[f];

				//gps::Texture currentTexture = LoadTexture("index1.png", "ambientTexture");
				//textures.push_back(currentTexture);

				// Loop over vertices in the face.
				for (size_t v = 0; v < fv; v++) {

					// access to vertex
					tinyobj::index_t idx = shapes[s].mesh.indices[index_offset + v];

                    auto& corner = recent[idx.vertex_index];
                    if (corner.normal == idx.normal_index && corner.uv == idx.texcoord_index) {
                        indices.push_back(corner.index);
                        continue;
                    }
                    corner = {idx.normal_index, idx.texcoord_index, GLuint(vertices.size())};
					float vx = attrib.vertices[3 * idx.vertex_index + 0];
					float vy = attrib.vertices[3 * idx.vertex_index + 1];
					float vz = attrib.vertices[3 * idx.vertex_index + 2];
					float nx = attrib.normals[3 * idx.normal_index + 0];
					float ny = attrib.normals[3 * idx.normal_index + 1];
					float nz = attrib.normals[3 * idx.normal_index + 2];
					float tx = 0.0f;
					float ty = 0.0f;

					if (idx.texcoord_index != -1) {

						tx = attrib.texcoords[2 * idx.texcoord_index + 0];
						ty = attrib.texcoords[2 * idx.texcoord_index + 1];
					}

					glm::vec3 vertexPosition(vx, vy, vz);
					glm::vec3 vertexNormal(nx, ny, nz);
					glm::vec2 vertexTexCoords(tx, ty);

					gps::Vertex currentVertex;
					currentVertex.Position = vertexPosition;
					currentVertex.Normal = vertexNormal;
					currentVertex.TexCoords = vertexTexCoords;

					vertices.push_back(currentVertex);

					indices.push_back(corner.index);
				}

				index_offset += fv;
			}

			// get material id
			// Only try to read materials if the .mtl file is present
			size_t a = shapes[s].mesh.material_ids.size();

			if (a > 0 && materials.size()>0) {

				materialId = shapes[s].mesh.material_ids[0];
				if (materialId != -1) {

					gps::Material currentMaterial;
					currentMaterial.ambient = glm::vec3(materials[materialId].ambient[0], materials[materialId].ambient[1], materials[materialId].ambient[2]);
					currentMaterial.diffuse = glm::vec3(materials[materialId].diffuse[0], materials[materialId].diffuse[1], materials[materialId].diffuse[2]);
					currentMaterial.specular = glm::vec3(materials[materialId].specular[0], materials[materialId].specular[1], materials[materialId].specular[2]);

					//ambient texture
					std::string ambientTexturePath = materials[materialId].ambient_texname;

					if (!ambientTexturePath.empty()) {

						gps::Texture currentTexture;
						currentTexture = LoadTexture(basePath + ambientTexturePath, "ambientTexture");
						textures.push_back(currentTexture);
					}

					//diffuse texture
					std::string diffuseTexturePath = materials[materialId].diffuse_texname;

					if (!diffuseTexturePath.empty()) {

						gps::Texture currentTexture;
						currentTexture = LoadTexture(basePath + diffuseTexturePath, "diffuseTexture");
						textures.push_back(currentTexture);
					}

					//specular texture
					std::string specularTexturePath = materials[materialId].specular_texname;

					if (!specularTexturePath.empty()) {

						gps::Texture currentTexture;
						currentTexture = LoadTexture(basePath + specularTexturePath, "specularTexture");
						textures.push_back(currentTexture);
					}
				}
			}

			for (const auto& vertex : vertices) bounds.include(vertex.Position);
			meshes.emplace_back(std::move(vertices), std::move(indices), std::move(textures));
		}
	}

	// Retrieves a texture associated with the object - by its name and type
	gps::Texture Model3D::LoadTexture(std::string path, std::string type) {

			bool srgb = isColorTexture(type, path);
			for (int i = 0; i < loadedTextures.size(); i++) {

				if (loadedTextures[i].path == path &&
				    isColorTexture(loadedTextures[i].type, loadedTextures[i].path) == srgb) {

					//already loaded texture
					return loadedTextures[i];
				}
			}

			gps::Texture currentTexture;
			currentTexture.id = ReadTextureFromFile(path.c_str(), srgb);
			currentTexture.type = std::string(type);
			currentTexture.path = path;

			loadedTextures.push_back(currentTexture);

			return currentTexture;
		}

	// Reads the pixel data from an image file and loads it into the video memory
	GLuint Model3D::ReadTextureFromFile(const char* file_name, bool srgb) {

		int x, y, n;
		int force_channels = 4;
		unsigned char* image_data = stbi_load(file_name, &x, &y, &n, force_channels);

		if (!image_data) {
			fprintf(stderr, "ERROR: could not load %s\n", file_name);
			return 0;
		}
		// NPOT check
		if ((x & (x - 1)) != 0 || (y & (y - 1)) != 0) {
			fprintf(
				stderr, "WARNING: texture %s is not power-of-2 dimensions\n", file_name
			);
		}

		GLuint textureID;
		glGenTextures(1, &textureID);
		glBindTexture(GL_TEXTURE_2D, textureID);
		glTexImage2D(
			GL_TEXTURE_2D,
			0,
			srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8,
			x,
			y,
			0,
			GL_RGBA,
			GL_UNSIGNED_BYTE,
			image_data
		);
		glGenerateMipmap(GL_TEXTURE_2D);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		Graphics::applyAnisotropy(textureID);
		glBindTexture(GL_TEXTURE_2D, 0);

		stbi_image_free(image_data);
		return textureID;
	}

	void Model3D::ApplyAnisotropy(float level) {
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
		for (const auto& tex : loadedTextures) {
			if (!tex.id) continue;
			glBindTexture(GL_TEXTURE_2D, tex.id);
			glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, level);
		}
	}

	Model3D::~Model3D() {

        for (size_t i = 0; i < loadedTextures.size(); i++) {

            glDeleteTextures(1, &loadedTextures.at(i).id);
        }

        for (size_t i = 0; i < meshes.size(); i++) {

            GLuint VBO = meshes.at(i).getBuffers().VBO;
            GLuint EBO = meshes.at(i).getBuffers().EBO;
            GLuint VAO = meshes.at(i).getBuffers().VAO;
            GLuint instanceVBO = meshes.at(i).getBuffers().instanceVBO;
            glDeleteBuffers(1, &VBO);
            glDeleteBuffers(1, &EBO);
            glDeleteVertexArrays(1, &VAO);
            if (instanceVBO != 0) glDeleteBuffers(1, &instanceVBO);
        }
	}
}
