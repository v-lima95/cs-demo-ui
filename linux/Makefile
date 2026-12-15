# The launcher and the unit tests on Linux; linux/build.sh runs it. The plugin: plugin/cs2-server-plugin/hud.mk.

ROOT = ..
OUT = $(ROOT)/out/linux
OBJ = $(ROOT)/out/obj/linux
PLUGIN = $(ROOT)/plugin/cs2-server-plugin
CXX ?= g++

hud = $(foreach name,$(1),$(PLUGIN)/hud_$(name).cpp)
core = $(foreach name,$(1),$(ROOT)/launcher/core/$(name).cpp)

# -Wno-unknown-pragmas: summary.cpp has MSVC's.
FLAGS = -std=c++17 -Wall -Wextra -Wno-unknown-pragmas -DHUD_MINIMAL=1 -I$(ROOT)/launcher/core \
	-I$(ROOT)/launcher/linux -I$(ROOT)/shared -I$(PLUGIN) -MMD -MP

COMMON = $(call core,command_line config demo_kind events history_cache player status summary vdf) \
	$(call hud,history_file shot_index kills shots recovery game_shot fire_bullets weapon velocity hits playback \
	settings player_clock history_store live_shot tally follow panel_model speed_history) \
	$(wildcard $(ROOT)/shared/*.cpp)
LAUNCHER = $(filter-out %/win_files.cpp,$(COMMON)) $(ROOT)/launcher/linux/game.cpp $(ROOT)/launcher/linux/main.cpp

# Left out: the tests of the Windows launcher, its window and the CS:GO plugin.
TESTS = $(filter-out %/test_csgo_session.cpp %/test_session.cpp %/test_kills.cpp %/test_launcher_status.cpp, \
	$(wildcard $(ROOT)/tests/*.cpp)) $(filter-out %/main.cpp,$(LAUNCHER)) \
	$(call core,recent window_model journal) $(call hud,fields panel_layout csv_rows keys) \
	$(wildcard $(ROOT)/tests/linux/*.cpp) $(PLUGIN)/hud_memory_probe_linux.cpp

object = $(OBJ)/$(1)/$(subst ../,,$(basename $(2))).o
.PHONY: launcher test
launcher: $(OUT)/cs-demo-ui
test: $(OBJ)/hud_tests
	cd $(ROOT)/tests && ../out/obj/linux/hud_tests

define compile
$(call object,$(1),$(2)): $(2) Makefile
	@mkdir -p $$(@D)
	$(CXX) $(FLAGS) $(3) -c $$< -o $$@
endef
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=undefined
$(foreach source,$(LAUNCHER),$(eval $(call compile,launcher,$(source),-O2)))
$(foreach source,$(TESTS),$(eval $(call compile,tests,$(source),-O1 -g -Wno-unused \
	-Wno-missing-field-initializers -D_wcsicmp=wcscasecmp -I$(ROOT)/tests \
	-I$(ROOT)/tests/deps/doctest -I$(PLUGIN)/deps/json/include $(SANITIZE))))

$(OUT)/cs-demo-ui: $(foreach source,$(LAUNCHER),$(call object,launcher,$(source)))
	@mkdir -p $(@D)
	$(CXX) -s -o $@ $^
$(OBJ)/hud_tests: $(foreach source,$(TESTS),$(call object,tests,$(source)))
	$(CXX) $(SANITIZE) -o $@ $^

-include $(shell find $(OBJ)/launcher $(OBJ)/tests -name '*.d' 2>/dev/null)
