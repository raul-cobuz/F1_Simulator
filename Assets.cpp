#include "Game.hpp"
#include <algorithm>
#include <tuple>

#include "json.hpp"
using json = nlohmann::json;

int selectedCircuit = 0;

const std::vector<Circuit>& circuitCatalog() {
    static const auto circuits = [] {
        std::ifstream input("tracks/circuits.json");
        json entries;
        input >> entries;
        std::vector<Circuit> result;
        for (const auto& entry : entries)
            result.push_back({entry.at("name"), entry.at("event"), entry.at("scene"), entry.at("laps"),
                              entry.value("sharedScenery", std::vector<std::string>{}), entry.value("pineForest", false),
                              entry.value("localScenery", std::vector<std::string>{})});
        if (result.empty()) throw std::runtime_error("Empty circuit catalog");
        return result;
    }();
    return circuits;
}

static std::unique_ptr<SceneAsset> loadFrom(const std::string& directory, const std::string& name) {
    auto asset = std::make_unique<SceneAsset>();
    asset->name = name;
    if (name == "track") asset->surface = Surface::Asphalt;
    else if (name == "ground" || name == "gravel" || name == "trees") asset->surface = Surface::Matte;
    asset->relief = name == "track" || name == "curbs" || name == "barriers" || name == "pit_building";
    try {
        asset->model.LoadModel(directory + "/" + name + ".obj");
    } catch (const std::exception& e) {
        std::cerr << "Failed to load model " << name << ": " << e.what() << std::endl;
        throw;
    }
    return asset;
}

std::unique_ptr<SceneAsset> loadModel(const std::string& name) {
    return loadFrom("models/f1_circuit", name);
}

void addAsset(const std::string& name) {
    sceneAssets.push_back(loadModel(name));
}

// Instance transforms for pine_tree.obj, filtered against the scene colliders.
std::vector<glm::mat4> loadPineInstances() {
    std::vector<glm::mat4> transforms;
    std::ifstream file("models/f1_circuit/pine_instances.json");
    if (!file) {
        std::cout << "pine_instances.json not found, no trees instanced" << std::endl;
        return transforms;
    }

    try {
        json j;
        file >> j;
        for (const auto& point : j.at("instances")) {
            glm::vec3 position(point.at(0).get<float>(), 0.0f, point.at(1).get<float>());
            bool blocked = false;
            for (const Aabb& box : colliders) {
                if (position.x > box.min.x - 3.0f && position.x < box.max.x + 3.0f &&
                    position.z > box.min.z - 3.0f && position.z < box.max.z + 3.0f) {
                    blocked = true;
                    break;
                }
            }
            if (!blocked) {
                for (const glm::vec3& sp : splinePoints) {
                    float dx = position.x - sp.x;
                    float dz = position.z - sp.z;
                    if (dx * dx + dz * dz < 13.0f * 13.0f) {
                        blocked = true;
                        break;
                    }
                }
            }
            if (!blocked) transforms.push_back(glm::translate(glm::mat4(1.0f), position));
        }
    } catch (const json::exception& e) {
        std::cerr << "Pine instance parse error: " << e.what() << std::endl;
    }
    return transforms;
}

void initCars() {
    resetTrackEffects();
    std::array<int, CAR_COUNT> slotOfCar{};
    for (int slot = 0; slot < CAR_COUNT; ++slot) {
        slotOfCar[raceGridOrder[slot]] = slot;
    }
    for (int i = 0; i < CAR_COUNT; ++i) {
        CarState& state = cars[i];
        int team = CAR_SETUPS[i].teamIndex;
        int slot = slotOfCar[i];
        float slotLane = (slot % 2 == 0) ? -2.8f : 2.8f;
        float slotDist = -11.0f - slot * 8.0f;
        state.brakeHeat = {};
        state.strategy = {};
        state.strategy.randomState = 2654435761u * unsigned(i + 1);
        state.strategy.nextMistakeCheck = 24 + (17*i)%43;
        state.teamIndex = team;
        state.pitStation = team;
        state.liveryIndex = i;
        state.speed = CAR_SETUPS[i].speed;
        state.cruiseSpeed = CAR_SETUPS[i].speed;
        state.cornerGrip = CAR_SETUPS[i].cornerGrip;
        state.gear = gearForSpeed(state.speed);
        state.rpm = wheelRpmForSpeed(state.speed, state.gear);
        state.shiftTimer = 0.0f;
        state.fuelKg = PRACTICE_FUEL_KG;
        state.initialFuelKg = PRACTICE_FUEL_KG;
        state.engineMode = EngineMode::Normal;
        state.lapFuelNormalKg = 0.0f;
        state.fuelPerLapEstimate = 0.0f;
        state.lowFuelWarned = false;
        state.criticalFuelWarned = false;
        state.fuelAdviceAt = -1e9;
        state.defendTarget = -1;
        state.laneOffset = slotLane;
        state.aiLane = slotLane;
        state.distance = slotDist;
        state.accentColor = glm::vec3(1.0f);
        state.accentMix = 0.0f;
        state.helmetAccentColor = glm::vec3(1.0f);
        state.helmetAccentMix = 0.0f;
        fitTires(state, CAR_SETUPS[i].tireCompound, true);
        state.nextTireCompound = state.tireCompound;
        rebaseCarTiming(state, state.distance);
        state.timing.completedLaps = state.distance < 0.0f ? -1 : 0;
        state.timing.trackSpeed = state.speed;
        if (state.distance == 0.0f) startTimedLap(state.timing, raceTime);
    }
}

void selectCircuit(int index) {
    Replay::clear();
    const auto& catalog = circuitCatalog();
    const bool fullDistance = raceLaps == catalog.at(selectedCircuit).fullLaps;
    selectedCircuit = index;
    const auto& circuit = catalog.at(index);
    if (fullDistance) raceLaps = circuit.fullLaps;
    loadSceneCoords();
    buildPath();
    initDrsZone();
    initTrackLights();
    sceneAssets.clear();
    if (circuit.localScenery.empty()) {
        for (const char* name : {"track", "curbs", "barriers", "gravel", "light_poles", "billboards"})
            sceneAssets.push_back(loadFrom(circuit.directory, name));
        for (const char* name : {"ground", "pit_building", "grandstand", "start_bridge"})
            addAsset(name);
    } else {
        for (const auto& name : circuit.localScenery)
            sceneAssets.push_back(loadFrom(circuit.directory, name));
    }
    for (const auto& name : circuit.sharedScenery) addAsset(name);
    // Keep the road first for depth rejection, then group opaque material settings.
    std::stable_sort(sceneAssets.begin(), sceneAssets.end(), [](const auto& a, const auto& b) {
        return std::tie(a->surface, a->relief) > std::tie(b->surface, b->relief);
    });
    cars = {};
    glfwSetWindowTitle(myWindow.getWindow(), circuit.name.c_str());
    initCars();
    updateCars(0.0f);
    for (CarState& state : cars) syncCarRenderState(state);
}

void initModels() {
    selectCircuit(selectedCircuit);
    paceCarAsset = loadModel("safety_car");
    crowdAsset = loadModel("crowd");
    pitBoxAsset = loadModel("pit_box");
    pitMechanicAsset = loadModel("pit_mechanic");
    pineTrees[0] = loadModel("pine_tree");
    pineInstances = loadPineInstances();
    pineTrees[1] = loadModel("pine_tree_medium");
    pineTrees[2] = loadModel("pine_tree_low");
    reducedCrowd = loadModel("crowd_lod");
    reducedBody = loadModel("car_body_low");
    mediumWheel = loadModel("wheel_medium");
    lowWheel = loadModel("wheel_low");

    for (size_t i = 0; i < carBodies.size(); ++i) {
        carBodies[i] = loadModel(CAR_SETUPS[i].modelName);
        carFrontWings[i] = loadModel(carBodies[i]->name + "_front_wing");
        carHelmets[i] = loadModel(carBodies[i]->name + "_helmet");
        carDrsFlaps[i] = loadModel(carBodies[i]->name + "_drs");
    }
    const char* wheelNames[4] = {"wheel_fl", "wheel_fr", "wheel_rl", "wheel_rr"};
    for (int i = 0; i < 4; ++i) {
        carWheels[i] = loadModel(wheelNames[i]);
    }

}
