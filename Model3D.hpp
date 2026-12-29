#ifndef Model3D_hpp
#define Model3D_hpp

#include "Mesh.hpp"

#include "tiny_obj_loader.h"
#include "stb_image.h"

#include <iostream>
#include <string>
#include <vector>

namespace gps {

    class Model3D {

    public:
        ~Model3D();

		void LoadModel(std::string fileName, std::string basePath = "");

		void Draw(const gps::Shader& shaderProgram, const Frustum* frustum, CullingStats& stats,
                  const Model3D* materialSource = nullptr);
		void DrawCached(const gps::Shader& shaderProgram, CullingStats& stats,
                        const Model3D* materialSource = nullptr);

		void DrawInstanced(const gps::Shader& shaderProgram, GLsizei count = -1);

		void SetupInstances(const std::vector<glm::mat4>& transforms);
		void SetInstanceBuffer(GLuint vbo);
		GLuint GetInstanceBuffer();
		void ApplyAnisotropy(float level);

        unsigned triangles() const {
            unsigned total = 0;
            for (const auto& mesh : meshes) total += mesh.triangles();
            return total;
        }
        const Bounds& localBounds() const { return bounds; }

    private:
        Bounds bounds;
		// Component meshes - group of objects
        std::vector<gps::Mesh> meshes;
		// Associated textures
        std::vector<gps::Texture> loadedTextures;

		// Does the parsing of the .obj file and fills in the data structure
		void ReadOBJ(std::string fileName, std::string basePath);

		// Retrieves a texture associated with the object - by its name and type
		gps::Texture LoadTexture(std::string path, std::string type);

		// Reads the pixel data from an image file and loads it into the video memory
		GLuint ReadTextureFromFile(const char* file_name, bool srgb = true);
    };
}

#endif /* Model3D_hpp */
