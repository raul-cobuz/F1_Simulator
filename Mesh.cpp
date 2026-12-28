#include "Mesh.hpp"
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

		this->vertices = vertices;
		this->indices = indices;
		this->textures = textures;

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
		this->setupMesh();
	}

	Buffers Mesh::getBuffers() {
	    return this->buffers;
	}

	/* Mesh drawing function - also applies associated textures */
	void Mesh::Draw(const gps::Shader& shader, const Frustum* frustum, CullingStats& stats) {
        stats.totalTriangles += indices.size() / 3;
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
                    offsets.push_back(reinterpret_cast<const void*>(sizeof(GLuint) * chunk.first));
                }
                end = chunk.first + chunk.count;
            }
            if (counts.empty()) return;
        } else {
            stats.submittedTriangles += indices.size() / 3;
        }
		drawInternal(shader, -1);
	}

	void Mesh::DrawInstanced(const gps::Shader& shader, GLsizei count) {
		drawInternal(shader, count < 0 ? instanceCount : count);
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

	void Mesh::drawInternal(const gps::Shader& shader, GLsizei count) {

		shader.useShaderProgram();

		const bool bindTextures = shader.hasTextureUniforms();
		bool hasDiffuse = false;
		bool hasSpecular = false;
		GLuint boundMask = 0;

		if (bindTextures) {
			// Set textures using cached uniform locations on the shader.
			for (GLuint i = 0; i < textures.size(); i++) {
				GLint loc = -1;
				const std::string& type = this->textures[i].type;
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
					glBindTexture(GL_TEXTURE_2D, this->textures[i].id);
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
		if (count >= 0) {
			glDrawElementsInstanced(GL_TRIANGLES, (GLsizei)this->indices.size(), GL_UNSIGNED_INT, 0, count);
		} else if (!counts.empty()) {
            glMultiDrawElements(GL_TRIANGLES, counts.data(), GL_UNSIGNED_INT, offsets.data(),
                                static_cast<GLsizei>(counts.size()));
		} else {
			glDrawElements(GL_TRIANGLES, (GLsizei)this->indices.size(), GL_UNSIGNED_INT, 0);
		}
		glBindVertexArray(0);

		if (bindTextures) {
			for (GLuint i = 0; i < this->textures.size(); i++) {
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

	// Initializes all the buffer objects/arrays
	void Mesh::setupMesh() {

		// Create buffers/arrays
		glGenVertexArrays(1, &this->buffers.VAO);
		glGenBuffers(1, &this->buffers.VBO);
		glGenBuffers(1, &this->buffers.EBO);
		this->buffers.instanceVBO = 0;

		glBindVertexArray(this->buffers.VAO);
		// Load data into vertex buffers
		glBindBuffer(GL_ARRAY_BUFFER, this->buffers.VBO);
		glBufferData(GL_ARRAY_BUFFER, this->vertices.size() * sizeof(Vertex), &this->vertices[0], GL_STATIC_DRAW);

		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, this->buffers.EBO);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, this->indices.size() * sizeof(GLuint), &this->indices[0], GL_STATIC_DRAW);

		// Set the vertex attribute pointers
		// Vertex Positions
		glEnableVertexAttribArray(0);
		glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (GLvoid*)0);
		// Vertex Normals
		glEnableVertexAttribArray(1);
		glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (GLvoid*)offsetof(Vertex, Normal));
		// Vertex Texture Coords
		glEnableVertexAttribArray(2);
		glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (GLvoid*)offsetof(Vertex, TexCoords));

		glBindVertexArray(0);
	}
}
