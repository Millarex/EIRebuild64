# Unit tests on a Mac or Linux, started by tools/test-unit.sh. Windows uses UnitTests.vcxproj.
ROOT := ../..
OUT := $(ROOT)/out/unit-tests
CXX := clang++
SOURCES := $(wildcard *.cpp $(ROOT)/Navigation/*.cpp $(ROOT)/external/recastnavigation/Recast/Source/*.cpp $(ROOT)/external/recastnavigation/Detour/Source/*.cpp)
OBJECTS := $(patsubst %.cpp,$(OUT)/%.o,$(notdir $(SOURCES)))
# The first two match EI_Rebuild.vcxproj. The third lets Query.cpp link when the compiler inlines passFilter.
FLAGS := -DDT_POLYREF64 -DRC_MAX_LAYERS_DEF=255 -DDT_VIRTUAL_QUERYFILTER \
	-std=c++17 -O1 -g -pthread -MMD -MP -I$(ROOT) -I. -Iportable \
	-I$(ROOT)/external/recastnavigation/Recast/Include -I$(ROOT)/external/recastnavigation/Detour/Include
VPATH := $(sort $(dir $(SOURCES)))

$(OUT)/unit-tests: $(OBJECTS)
	$(CXX) -pthread $^ -o $@

$(OUT)/%.o: %.cpp | $(OUT)
	$(CXX) $(FLAGS) -c $< -o $@

$(OUT):
	mkdir -p $@

-include $(OBJECTS:.o=.d)
