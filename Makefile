CXX      := g++
CXXFLAGS := -std=c++17 -O2 -Ithird_party/imgui
LDFLAGS  := -lGLEW -lglfw -lGL -lpthread -lm -ldl

APP_SRCS   := $(wildcard *.cpp)
IMGUI_SRCS := $(wildcard third_party/imgui/*.cpp)
SRCS       := $(APP_SRCS) $(IMGUI_SRCS)
OBJ_DIR    := build
OBJS       := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SRCS))
TARGET     := opengl_app

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(OBJS) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	rm -rf $(OBJ_DIR) $(TARGET) *.o third_party/imgui/*.o

$(OBJ_DIR)/main.o: WeatherDirector.hpp TeamRadio.hpp RaceAudio.hpp
$(OBJ_DIR)/TeamRadio.o: TeamRadio.hpp
$(OBJ_DIR)/RaceAudio.o: RaceAudio.hpp third_party/miniaudio.h

$(addprefix $(OBJ_DIR)/,RaceControl.o Session.o Race.o PitStop.o CarPhysics.o UI.o Rendering.o): RaceControl.hpp

# Car and radio state are shared across the application translation units.
$(patsubst %.cpp,$(OBJ_DIR)/%.o,$(APP_SRCS)): GameTypes.hpp TeamRadio.hpp Replay.hpp Mesh.hpp Model3D.hpp Frustum.hpp LevelOfDetail.hpp GameState.hpp

$(OBJ_DIR)/Mesh.o: MeshPacking.hpp

$(addprefix $(OBJ_DIR)/,main.o App.o Rendering.o PitStop.o Mesh.o UI.o Performance.o): Performance.hpp
$(addprefix $(OBJ_DIR)/,Graphics.o main.o App.o Model3D.o Rendering.o UI.o Performance.o): Graphics.hpp
