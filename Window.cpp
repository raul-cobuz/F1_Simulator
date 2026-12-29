#include "Window.h"

namespace {
    void glfwErrorCallback(int error, const char* description) {
        std::cerr << "GLFW Error (" << error << "): " << (description ? description : "unknown") << std::endl;
    }
}

namespace gps {

    void Window::Create(int width, int height, const char *title, bool borderless) {
        glfwSetErrorCallback(glfwErrorCallback);
#ifdef __APPLE__
        glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);
#endif
        if (!glfwInit()) {
            throw std::runtime_error("Could not start GLFW3!");
        }

        //window hints
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

        //window scaling for HiDPI displays
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
        if (borderless) glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);

        //for sRBG framebuffer
        glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);

        //for antialising
        glfwWindowHint(GLFW_SAMPLES, 4);

        GLFWmonitor* monitor = nullptr;
        if (borderless) {
            GLFWmonitor* primary = glfwGetPrimaryMonitor();
            if (primary) {
                const GLFWvidmode* mode = glfwGetVideoMode(primary);
                if (mode && width >= mode->width && height >= mode->height) {
                    monitor = primary;
                }
            }
        }
        this->window = glfwCreateWindow(width, height, title, monitor, NULL);
        if (!this->window) {
            throw std::runtime_error("Could not create GLFW3 window!");
        }

        glfwMakeContextCurrent(window);

        glfwSwapInterval(1);

#if not defined (__APPLE__)
        // start GLEW extension handler
        glewExperimental = GL_TRUE;
        if (glewInit() != GLEW_OK) {
            Delete();
            throw std::runtime_error("Could not initialize the OpenGL loader");
        }
#endif

        // get version info
        const GLubyte* renderer = glGetString(GL_RENDERER); // get renderer string
        const GLubyte* version = glGetString(GL_VERSION); // version as a string
        std::cout << "Renderer: " << renderer << std::endl;
        std::cout << "OpenGL version: " << version << std::endl;

        //for RETINA display
        glfwGetFramebufferSize(window, &this->dimensions.width, &this->dimensions.height);
    }

    void Window::Delete() {
        if (window) {
            glfwDestroyWindow(window);
            window = nullptr;
        }
        //close GL context and any other GLFW resources
        glfwTerminate();
    }

    GLFWwindow* Window::getWindow() {
        return this->window;
    }

    WindowDimensions Window::getWindowDimensions() {
        return this->dimensions;
    }

    void Window::setWindowDimensions(WindowDimensions dimensions) {
        this->dimensions = dimensions;
    }
}
