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
        std::vector<Vertex> vertices;
        std::vector<GLuint> indices;
        std::vector<Texture> textures;

	    Mesh(std::vector<Vertex> vertices, std::vector<GLuint> indices, std::vector<Texture> textures);

	    Buffers getBuffers();

	    void Draw(gps::Shader shader);
	    void DrawInstanced(gps::Shader shader);
	    void DrawInstancedIndirect(gps::Shader shader);
	    void SetupInstances(const std::vector<glm::mat4>& transforms);
	    void SetInstanceBuffer(GLuint vbo);
	    GLsizei GetIndexCount() const { return (GLsizei)indices.size(); }

    private:
        /*  Render data  */
        Buffers buffers;
        GLsizei instanceCount = 0;

	    // Initializes all the buffer objects/arrays
	    void setupMesh();
	    void drawInternal(gps::Shader shader, bool instanced, bool indirect = false);

    };

}
#endif /* Mesh_hpp */
