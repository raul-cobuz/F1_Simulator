//
//  Shader.cpp
//  Lab3
//
//  Created by CGIS on 05/10/2016.
//  Copyright © 2016 CGIS. All rights reserved.
//

#include "Shader.hpp"
#include <stdexcept>

namespace gps {
    std::string Shader::readShaderFile(std::string fileName) {

        std::ifstream shaderFile;
        std::string shaderString;
        
        //open shader file
        shaderFile.open(fileName);
        if (!shaderFile) throw std::runtime_error("Missing shader " + fileName);
        
        std::stringstream shaderStringStream;
        
        //read shader content into stream
        shaderStringStream << shaderFile.rdbuf();
        
        //close shader file
        shaderFile.close();
        
        //convert stream into GLchar array
        shaderString = shaderStringStream.str();
        return shaderString;
    }
    
    void Shader::shaderCompileLog(GLuint shaderId) {

        GLint success;
        GLchar infoLog[512];
        
        //check compilation info
        glGetShaderiv(shaderId, GL_COMPILE_STATUS, &success);

        if(!success) {

            glGetShaderInfoLog(shaderId, 512, NULL, infoLog);
            throw std::runtime_error(std::string("Shader compilation error: ") + infoLog);
        }
    }
    
    void Shader::shaderLinkLog(GLuint shaderProgramId) {

        GLint success;
        GLchar infoLog[512];
        
        //check linking info
        glGetProgramiv(shaderProgramId, GL_LINK_STATUS, &success);
        if(!success) {
            glGetProgramInfoLog(shaderProgramId, 512, NULL, infoLog);
            throw std::runtime_error(std::string("Shader linking error: ") + infoLog);
        }
    }
    
    void Shader::loadShader(std::string vertexShaderFileName, std::string fragmentShaderFileName,
                        const std::string& defines) {

        //read, parse and compile the vertex shader
        std::string v = readShaderFile(vertexShaderFileName);
        if (!defines.empty()) v.insert(v.find('\n') + 1, defines + "\n");
        const GLchar* vertexShaderString = v.c_str();
        GLuint vertexShader;
        vertexShader = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(vertexShader, 1, &vertexShaderString, NULL);
        glCompileShader(vertexShader);
        //check compilation status
        shaderCompileLog(vertexShader);
        
        //read, parse and compile the vertex shader
        std::string f = readShaderFile(fragmentShaderFileName);
        if (!defines.empty()) f.insert(f.find('\n') + 1, defines + "\n");
        const GLchar* fragmentShaderString = f.c_str();
        GLuint fragmentShader;
        fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(fragmentShader, 1, &fragmentShaderString, NULL);
        glCompileShader(fragmentShader);
        //check compilation status
        shaderCompileLog(fragmentShader);
        
        //attach and link the shader programs
        this->shaderProgram = glCreateProgram();
        glAttachShader(this->shaderProgram, vertexShader);
        glAttachShader(this->shaderProgram, fragmentShader);
        glLinkProgram(this->shaderProgram);
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        //check linking info
        shaderLinkLog(this->shaderProgram);
        this->uniformLocations.clear();
        this->diffuseTextureLoc = glGetUniformLocation(this->shaderProgram, "diffuseTexture");
        this->specularTextureLoc = glGetUniformLocation(this->shaderProgram, "specularTexture");
        this->ambientTextureLoc = glGetUniformLocation(this->shaderProgram, "ambientTexture");
    }
    
    void Shader::useShaderProgram() const {

        glUseProgram(this->shaderProgram);
    }

    GLint Shader::getUniformLocation(const std::string& name) const {
        auto it = this->uniformLocations.find(name);
        if (it != this->uniformLocations.end()) return it->second;
        GLint loc = glGetUniformLocation(this->shaderProgram, name.c_str());
        this->uniformLocations.emplace(name, loc);
        return loc;
    }

}
