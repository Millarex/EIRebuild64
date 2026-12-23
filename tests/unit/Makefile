# Unit tests on a Mac or Linux, started by tools/test-unit.sh. Windows uses UnitTests.vcxproj.
ROOT := ../..
OUT := $(ROOT)/out/unit-tests
CXX := clang++
EXTERNAL := $(wildcard $(ROOT)/external/recastnavigation/Recast/Source/*.cpp $(ROOT)/external/recastnavigation/Detour/Source/*.cpp)
SOURCES := $(wildcard *.cpp $(ROOT)/Navigation/*.cpp) $(EXTERNAL)
objects = $(patsubst %.cpp,$(OUT)/%.o,$(notdir $(1)))
OBJECTS := $(call objects,$(SOURCES))
# The first two match EI_Rebuild.vcxproj. The third lets Query.cpp link when the compiler inlines passFilter.
FLAGS := -DDT_POLYREF64 -DRC_MAX_LAYERS_DEF=255 -DDT_VIRTUAL_QUERYFILTER \
	-std=c++17 -O1 -g -pthread -MMD -MP -I$(ROOT) -I. -Iportable \
	-I$(ROOT)/external/recastnavigation/Recast/Include -I$(ROOT)/external/recastnavigation/Detour/Include
VPATH := $(sort $(dir $(SOURCES)))

# Warnings of the unmodified library are not ours to fix.
$(call objects,$(EXTERNAL)): FLAGS += -w

$(OUT)/unit-tests: $(OBJECTS)
	$(CXX) -pthread $^ -o $@

$(OUT)/%.o: %.cpp | $(OUT)
	$(CXX) $(FLAGS) -c $< -o $@

$(OUT):
	mkdir -p $@

-include $(OBJECTS:.o=.d)
