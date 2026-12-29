//
//  Shader.hpp
//  Lab3
//
//  Created by CGIS on 05/10/2016.
//  Copyright © 2016 CGIS. All rights reserved.
//

#ifndef Shader_hpp
#define Shader_hpp

#if defined (__APPLE__)
    #define GL_SILENCE_DEPRECATION
    #include <OpenGL/gl3.h>
#else
    #define GLEW_STATIC
    #include <GL/glew.h>
#endif

#include <fstream>
#include <sstream>
#include <iostream>
#include <string>
#include <unordered_map>


namespace gps {
    
    class Shader {

    public:
        GLuint shaderProgram = 0;
        GLint diffuseTextureLoc = -1;
        GLint specularTextureLoc = -1;
        GLint ambientTextureLoc = -1;

        void loadShader(std::string vertexShaderFileName, std::string fragmentShaderFileName,
                        const std::string& defines = {});
        void useShaderProgram() const;
        GLint getUniformLocation(const std::string& name) const;
        bool hasTextureUniforms() const {
            return diffuseTextureLoc >= 0 || specularTextureLoc >= 0 || ambientTextureLoc >= 0;
        }
    
    private:
        mutable std::unordered_map<std::string, GLint> uniformLocations;
        std::string readShaderFile(std::string fileName);
        void shaderCompileLog(GLuint shaderId);
        void shaderLinkLog(GLuint shaderProgramId);
    };
    
}

#endif /* Shader_hpp */
