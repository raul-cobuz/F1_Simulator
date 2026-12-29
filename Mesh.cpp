#include "Performance.hpp"
#include "Mesh.hpp"
#include "MeshPacking.hpp"
#include <algorithm>
namespace gps {

	namespace {
		GLuint getWhiteTexture() {
			static GLuint texture = 0;
			if (texture == 0) {
				unsigned char white[4] = {255, 255, 255, 255};
				glGenTextures(1, &texture);
				glBindTexture(GL_TEXTURE_2D, texture);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
			}
			return texture;
		}
	}

	/* Mesh Constructor */
	Mesh::Mesh(std::vector<Vertex> vertices, std::vector<GLuint> indices, std::vector<Texture> textures) {

        this->textures = std::move(textures);
        indexCount = static_cast<GLsizei>(indices.size());
        if (vertices.size() <= 65536) indexType = GL_UNSIGNED_SHORT;

		for (const auto& v : vertices) bounds.include(v.Position);
		// Adjacent triangles in the generated circuits usually share a location.
		// Keep the original primitive order and reuse the existing index buffer.
		constexpr GLsizei chunkSize = 3 * 128;
		const GLsizei size = static_cast<GLsizei>(indices.size());
		if (size > chunkSize && glm::any(glm::greaterThan(bounds.high - bounds.low, glm::vec3(32.f)))) {
			for (GLsizei first = 0; first < size; first += chunkSize) {
				Chunk chunk{{}, first, std::min(chunkSize, size - first)};
				for (GLsizei i = first; i < first + chunk.count; ++i)
					chunk.bounds.include(vertices[indices[i]].Position);
				chunks.push_back(chunk);
			}
			counts.reserve(chunks.size());
			offsets.reserve(chunks.size());
		}
		setupMesh(vertices, indices);
	}

	Buffers Mesh::getBuffers() {
	    return this->buffers;
	}

	/* Mesh drawing function - also applies associated textures */
	void Mesh::Draw(const gps::Shader& shader, const Frustum* frustum, CullingStats& stats,
                  const std::vector<Texture>& material) {
        stats.totalTriangles += indexCount / 3;
        if (frustum && !frustum->intersects(bounds)) return;
        counts.clear();
        offsets.clear();
        if (frustum && !chunks.empty()) {
            GLsizei end = -1;
            for (const auto& chunk : chunks) {
                if (!frustum->intersects(chunk.bounds)) continue;
                stats.submittedTriangles += chunk.count / 3;
                if (chunk.first == end) {
                    counts.back() += chunk.count;
                } else {
                    counts.push_back(chunk.count);
                    offsets.push_back(reinterpret_cast<const void*>((indexType == GL_UNSIGNED_SHORT ? sizeof(GLushort) : sizeof(GLuint)) * chunk.first));
                }
                end = chunk.first + chunk.count;
            }
            if (counts.empty()) return;
        } else {
            stats.submittedTriangles += indexCount / 3;
        }
		drawInternal(shader, -1, material);
	}

	void Mesh::DrawInstanced(const gps::Shader& shader, GLsizei count) {
		drawInternal(shader, count < 0 ? instanceCount : count, textures);
	}

	void Mesh::SetInstanceBuffer(GLuint vbo) {
		glBindVertexArray(this->buffers.VAO);
		glBindBuffer(GL_ARRAY_BUFFER, vbo);
		const GLsizei stride = sizeof(glm::mat4);
		for (int i = 0; i < 4; ++i) {
			glEnableVertexAttribArray(3 + i);
			glVertexAttribPointer(3 + i, 4, GL_FLOAT, GL_FALSE, stride, (GLvoid*)(sizeof(glm::vec4) * i));
			glVertexAttribDivisor(3 + i, 1);
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindVertexArray(0);
	}

	void Mesh::SetupInstances(const std::vector<glm::mat4>& transforms) {
		instanceCount = (GLsizei)transforms.size();
		glBindVertexArray(this->buffers.VAO);
		if (this->buffers.instanceVBO == 0) {
			glGenBuffers(1, &this->buffers.instanceVBO);
		}
		glBindBuffer(GL_ARRAY_BUFFER, this->buffers.instanceVBO);
		glBufferData(GL_ARRAY_BUFFER, instanceCount * sizeof(glm::mat4), transforms.data(), GL_STATIC_DRAW);

		const GLsizei stride = sizeof(glm::mat4);
		for (int i = 0; i < 4; ++i) {
			glEnableVertexAttribArray(3 + i);
			glVertexAttribPointer(3 + i, 4, GL_FLOAT, GL_FALSE, stride, (GLvoid*)(sizeof(glm::vec4) * i));
			glVertexAttribDivisor(3 + i, 1);
		}
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		glBindVertexArray(0);
	}

	void Mesh::drawInternal(const gps::Shader& shader, GLsizei count, const std::vector<Texture>& material) {

		shader.useShaderProgram();
        glUniform3fv(shader.getUniformLocation("decodeOrigin"), 1, &decodeOrigin.x);
        glUniform3fv(shader.getUniformLocation("decodeExtent"), 1, &decodeExtent.x);

		const bool bindTextures = shader.hasTextureUniforms();
		bool hasDiffuse = false;
		bool hasSpecular = false;
		GLuint boundMask = 0;

		if (bindTextures) {
			// Set textures using cached uniform locations on the shader.
			for (GLuint i = 0; i < material.size(); i++) {
				GLint loc = -1;
				const std::string& type = material[i].type;
				if (type == "diffuseTexture") {
					loc = shader.diffuseTextureLoc;
					hasDiffuse = true;
				} else if (type == "specularTexture") {
					loc = shader.specularTextureLoc;
					hasSpecular = true;
				} else if (type == "ambientTexture") {
					loc = shader.ambientTextureLoc;
				} else {
					loc = shader.getUniformLocation(type);
				}

				if (loc >= 0) {
					glActiveTexture(GL_TEXTURE0 + i);
					glUniform1i(loc, i);
					glBindTexture(GL_TEXTURE_2D, material[i].id);
					if (i < 32) boundMask |= (1u << i);
				}
			}

			GLuint white = 0;
			if (!hasDiffuse && shader.diffuseTextureLoc >= 0) {
				white = getWhiteTexture();
				glActiveTexture(GL_TEXTURE0 + 6);
				glBindTexture(GL_TEXTURE_2D, white);
				glUniform1i(shader.diffuseTextureLoc, 6);
			}
			if (!hasSpecular && shader.specularTextureLoc >= 0) {
				if (white == 0) white = getWhiteTexture();
				glActiveTexture(GL_TEXTURE0 + 7);
				glBindTexture(GL_TEXTURE_2D, white);
				glUniform1i(shader.specularTextureLoc, 7);
			}
		}

		glBindVertexArray(this->buffers.VAO);
        Performance::draw();
		if (count >= 0) {
			glDrawElementsInstanced(GL_TRIANGLES, indexCount, indexType, 0, count);
		} else if (!counts.empty()) {
            glMultiDrawElements(GL_TRIANGLES, counts.data(), indexType, offsets.data(),
                                static_cast<GLsizei>(counts.size()));
		} else {
			glDrawElements(GL_TRIANGLES, indexCount, indexType, 0);
		}
		glBindVertexArray(0);

		if (bindTextures) {
			for (GLuint i = 0; i < material.size(); i++) {
				if (i >= 32 || (boundMask & (1u << i))) {
					glActiveTexture(GL_TEXTURE0 + i);
					glBindTexture(GL_TEXTURE_2D, 0);
				}
			}

			if (!hasDiffuse && shader.diffuseTextureLoc >= 0) {
				glActiveTexture(GL_TEXTURE0 + 6);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
			if (!hasSpecular && shader.specularTextureLoc >= 0) {
				glActiveTexture(GL_TEXTURE0 + 7);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
			glActiveTexture(GL_TEXTURE0);
		}

    }

    void Mesh::setupMesh(const std::vector<Vertex>& vertices, const std::vector<GLuint>& indices) {
        glGenVertexArrays(1, &buffers.VAO);
        glGenBuffers(1, &buffers.VBO);
        glGenBuffers(1, &buffers.EBO);
        buffers.instanceVBO = 0;
        glBindVertexArray(buffers.VAO);
        glBindBuffer(GL_ARRAY_BUFFER, buffers.VBO);

        auto upload = [&](auto format) {
            using Packed = decltype(format);
            constexpr bool wide = std::is_same_v<Packed, packing::Wide>;
            constexpr bool unitUV = std::is_same_v<Packed, packing::Compact>;
            std::vector<Packed> data(vertices.size());
            for (size_t i = 0; i < vertices.size(); ++i) {
                const auto& v = vertices[i];
                packing::encode(data[i], v.Position, v.Normal, v.TexCoords, decodeOrigin, decodeExtent);
            }
            glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(Packed), data.data(), GL_STATIC_DRAW);
            glVertexAttribPointer(0, 3, wide ? GL_FLOAT : GL_UNSIGNED_SHORT, !wide, sizeof(Packed), nullptr);
            glVertexAttribPointer(1, wide ? 4 : 3, wide ? GL_INT_2_10_10_10_REV : GL_SHORT,
                                  GL_TRUE, sizeof(Packed), reinterpret_cast<void*>(offsetof(Packed, normal)));
            glVertexAttribPointer(2, 2, unitUV ? GL_UNSIGNED_SHORT : GL_FLOAT, unitUV,
                                  sizeof(Packed), reinterpret_cast<void*>(offsetof(Packed, uv)));
        };
        if (packing::compactPosition(bounds.high - bounds.low)) {
            decodeOrigin = bounds.low;
            decodeExtent = bounds.high - bounds.low;
            const bool tiled = std::any_of(vertices.begin(), vertices.end(), [](const Vertex& v) {
                return glm::any(glm::lessThan(v.TexCoords, glm::vec2(0))) ||
                       glm::any(glm::greaterThan(v.TexCoords, glm::vec2(1)));
            });
            if (tiled) upload(packing::Tiled{});
            else upload(packing::Compact{});
        } else {
            upload(packing::Wide{});
        }
        for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);

        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers.EBO);
        if (indexType == GL_UNSIGNED_SHORT) {
            const std::vector<GLushort> small(indices.begin(), indices.end());
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, small.size() * sizeof(GLushort), small.data(), GL_STATIC_DRAW);
        } else {
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(GLuint), indices.data(), GL_STATIC_DRAW);
        }
        glBindVertexArray(0);
    }
}
