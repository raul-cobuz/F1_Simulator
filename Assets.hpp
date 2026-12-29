#pragma once

#include "GameTypes.hpp"
#include "Model3D.hpp"

#include <memory>
#include <string>
#include <vector>

struct Circuit {
    std::string name, event, directory;
    int fullLaps;
    std::vector<std::string> sharedScenery;
    bool pineForest;
    std::vector<std::string> localScenery;
};
const std::vector<Circuit>& circuitCatalog();
extern int selectedCircuit;
void selectCircuit(int index);

enum class Surface { Matte = -1, Plain = 0, Asphalt = 1, Paint = 2 };
struct SceneAsset {
    Surface surface = Surface::Plain;
    bool relief = false;
    std::string name;
    gps::Model3D model;
    glm::mat4 transform{1.0f};
};

std::unique_ptr<SceneAsset> loadModel(const std::string& name);
void addAsset(const std::string& name);
std::vector<glm::mat4> loadPineInstances();
void initCars();
void initModels();
