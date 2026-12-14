# Quick local build (no CMake needed). Windows users: use CMakeLists.txt.
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -MMD -MP -pthread -Iinclude -Ithird_party/box2d/include -Ithird_party/box2d/src
B2SRC := $(wildcard third_party/box2d/src/collision/*.cpp third_party/box2d/src/common/*.cpp third_party/box2d/src/dynamics/*.cpp third_party/box2d/src/rope/*.cpp)
LIBSRC := $(addprefix src/vampphysics/,core grid material simulation pixelbody character renderer event loom vampcoder_api rigidbody game/abilities game/enemy game/item game/world_gen)
LIBOBJ := $(addprefix build/,$(addsuffix .o,$(LIBSRC)))
B2OBJ := $(addprefix build/,$(B2SRC:.cpp=.o))
build/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@
build/libvamp.a: $(LIBOBJ) $(B2OBJ)
	ar rcs $@ $^

PLAYSRC := $(addprefix src/play/,look font wands world game render)
PLAYOBJ := $(addprefix build/,$(addsuffix .o,$(PLAYSRC)))
build/notia_headless: $(PLAYOBJ) build/src/play/main_headless.o build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@
-include $(shell find build -name "*.d" 2>/dev/null)

build/test_play: build/src/tests/test_play.o $(PLAYOBJ) build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@

# material showcase (writes a PPM of a room with the new materials): make build/showcase && build/showcase out.ppm 30
build/showcase: $(PLAYOBJ) build/src/tools/showcase.o build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@

build/showcase_fx: $(PLAYOBJ) build/src/tools/showcase_fx.o build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@

build/showcase_build: $(PLAYOBJ) build/src/tools/showcase_build.o build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@

# part-four material gallery: make build/showcase_part4 && build/showcase_part4 out.ppm 40
build/showcase_part4: $(PLAYOBJ) build/src/tools/showcase_part4.o build/libvamp.a
	$(CXX) $(CXXFLAGS) $^ -o $@
