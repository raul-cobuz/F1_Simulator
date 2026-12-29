#ifndef WINDOW_H
#define WINDOW_H

#if defined (__APPLE__)
    #define GLFW_INCLUDE_NONE
    #define GL_SILENCE_DEPRECATION
    #include <OpenGL/gl3.h>
#else
    #define GLEW_STATIC
    #include <GL/glew.h>
#endif

#include <GLFW/glfw3.h>

#include <stdexcept>
#include <iostream>

struct WindowDimensions {
    int width;
    int height;
};

namespace gps {

    class Window {

    public:
        void Create(int width=800, int height=600, const char *title="OpenGL Project", bool borderless=false);
        void Delete();

        GLFWwindow* getWindow();
        WindowDimensions getWindowDimensions();
        void setWindowDimensions(WindowDimensions dimensions);

    private:
        WindowDimensions dimensions{};
        GLFWwindow *window = nullptr;
    };
}

#endif //WINDOW_H
