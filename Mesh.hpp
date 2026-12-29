#ifndef Mesh_hpp
#define Mesh_hpp

#if defined (__APPLE__)
    #define GL_SILENCE_DEPRECATION
    #include <OpenGL/gl3.h>
#else
    #define GLEW_STATIC
    #include <GL/glew.h>
#endif

#include <glm/glm.hpp>

#include "Shader.hpp"
#include "Frustum.hpp"

#include <string>
#include <vector>


namespace gps {

    struct Vertex {

        glm::vec3 Position;
        glm::vec3 Normal;
        glm::vec2 TexCoords;
    };

    struct Texture {

        GLuint id;
        //ambientTexture, diffuseTexture, specularTexture
        std::string type;
        std::string path;
    };

    struct Material {

        glm::vec3 ambient;
        glm::vec3 diffuse;
        glm::vec3 specular;
    };

    struct Buffers {
        GLuint VAO;
        GLuint VBO;
        GLuint EBO;
        GLuint instanceVBO;
    };

    class Mesh {

    public:
        std::vector<Texture> textures;

	    Mesh(std::vector<Vertex> vertices, std::vector<GLuint> indices, std::vector<Texture> textures);

	    Buffers getBuffers();

	    void Draw(const gps::Shader& shader, const Frustum* frustum, CullingStats& stats,
                  const std::vector<Texture>& material);
	    void DrawCached(const gps::Shader& shader, CullingStats& stats,
                        const std::vector<Texture>& material);
	    void DrawInstanced(const gps::Shader& shader, GLsizei count = -1);
	    void SetupInstances(const std::vector<glm::mat4>& transforms);
	    void SetInstanceBuffer(GLuint vbo);

        static void resetMaterialBindings();
        unsigned triangles() const { return indexCount / 3; }

    private:
        /*  Render data  */
        Bounds bounds;
        GLsizei indexCount = 0;
        GLenum indexType = GL_UNSIGNED_INT;
        glm::vec3 decodeOrigin{0.f}, decodeExtent{1.f};
        struct Chunk {
            Bounds bounds;
            GLsizei first, count;
        };
        std::vector<Chunk> chunks;
        std::vector<GLsizei> counts;
        std::vector<const void*> offsets;
        bool culledVisible = false;
        unsigned culledTriangles = 0;
        Buffers buffers;
        GLsizei instanceCount = 0;

	    // Initializes all the buffer objects/arrays
	    void setupMesh(const std::vector<Vertex>& vertices, const std::vector<GLuint>& indices);
	    void drawInternal(const gps::Shader& shader, GLsizei count, const std::vector<Texture>& material);

    };

}
#endif /* Mesh_hpp */
