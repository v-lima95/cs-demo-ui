# The launcher, its window and the unit tests on Linux; linux/build.sh runs it. The plugin:
# plugin/cs2-server-plugin/hud.mk.

ROOT = ..
OUT = $(ROOT)/out/linux
OBJ = $(ROOT)/out/obj/linux
PLUGIN = $(ROOT)/plugin/cs2-server-plugin
CXX ?= g++
VERSION ?= dev

hud = $(foreach name,$(1),$(PLUGIN)/hud_$(name).cpp)
core = $(foreach name,$(1),$(ROOT)/launcher/core/$(name).cpp)

# -Wno-unknown-pragmas: summary.cpp has MSVC's.
FLAGS = -std=c++17 -Wall -Wextra -Wno-unknown-pragmas -DHUD_MINIMAL=1 -I$(ROOT)/launcher/core \
	-I$(ROOT)/launcher/linux -I$(ROOT)/shared -I$(PLUGIN) -MMD -MP

COMMON = $(call core,command_line config demo_kind events history_cache match_stats player status summary vdf) \
	$(call hud,history_file shot_index kills shots recovery game_shot fire_bullets weapon velocity hits playback \
	settings player_clock history_store live_shot tally follow panel_model speed_history) \
	$(wildcard $(ROOT)/shared/*.cpp)
LAUNCHER = $(filter-out %/win_files.cpp,$(COMMON)) $(ROOT)/launcher/linux/game.cpp $(ROOT)/launcher/linux/main.cpp

# The window: launcher/window's drawing on SDL3, with the launcher's code minus its main.
IMGUI = $(PLUGIN)/deps/imgui
WINDOW_OWN = $(ROOT)/launcher/linux/window.cpp $(ROOT)/launcher/linux/window_fonts_linux.cpp \
	$(ROOT)/launcher/window/window_ui.cpp
WINDOW_IMGUI = $(foreach name,imgui imgui_draw imgui_tables imgui_widgets,$(IMGUI)/$(name).cpp) \
	$(IMGUI)/backends/imgui_impl_sdl3.cpp $(IMGUI)/backends/imgui_impl_sdlrenderer3.cpp
WINDOW = $(filter-out %/main.cpp,$(LAUNCHER)) $(call core,recent window_model) $(WINDOW_OWN) $(WINDOW_IMGUI)
SDL_CFLAGS = $(shell pkg-config --cflags sdl3 2>/dev/null)
# linux/package.sh links SDL3 and the C++ runtime statically: LDFLAGS, SDL_LIBS.
SDL_LIBS = $(shell pkg-config --libs sdl3 2>/dev/null)
WINDOW_FLAGS = -O2 -I$(IMGUI) -I$(IMGUI)/backends -I$(ROOT)/launcher/window $(SDL_CFLAGS) \
	-DHUD_VERSION=\"$(VERSION)\" -Wa,-I$(ROOT)/fonts/saira-semi-condensed

# Left out: the tests of the Windows launcher, its window and the CS:GO plugin.
TESTS = $(filter-out %/test_csgo_session.cpp %/test_session.cpp %/test_kills.cpp %/test_launcher_status.cpp, \
	$(wildcard $(ROOT)/tests/*.cpp)) $(filter-out %/main.cpp,$(LAUNCHER)) \
	$(call core,recent window_model journal) $(call hud,fields panel_layout csv_rows keys) \
	$(wildcard $(ROOT)/tests/linux/*.cpp) $(PLUGIN)/hud_memory_probe_linux.cpp

object = $(OBJ)/$(1)/$(subst ../,,$(basename $(2))).o
.PHONY: launcher window test
launcher: $(OUT)/cs-demo-ui
window: $(OUT)/cs-demo-ui-window
test: $(OBJ)/hud_tests
	cd $(ROOT)/tests && ../out/obj/linux/hud_tests

define compile
$(call object,$(1),$(2)): $(2) Makefile
	@mkdir -p $$(@D)
	$(CXX) $(FLAGS) $(3) -c $$< -o $$@
endef
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=undefined
$(foreach source,$(LAUNCHER) $(call core,window_model),$(eval $(call compile,launcher,$(source),-O2)))
# Linux paths are case-sensitive: two demos whose names differ only in case are two demos.
$(eval $(call compile,launcher,$(call core,recent),-O2 -D_wcsicmp=wcscmp))
$(foreach source,$(WINDOW_OWN),$(eval $(call compile,window,$(source),$(WINDOW_FLAGS))))
# ImGui is upstream's code: built as it is, without our warnings.
$(foreach source,$(WINDOW_IMGUI),$(eval $(call compile,window,$(source),$(WINDOW_FLAGS) -w)))
$(call object,window,$(ROOT)/launcher/linux/window_fonts_linux.cpp): $(wildcard $(ROOT)/fonts/saira-semi-condensed/*.ttf)
$(foreach source,$(TESTS),$(eval $(call compile,tests,$(source),-O1 -g -Wno-unused \
	-Wno-missing-field-initializers -D_wcsicmp=wcscasecmp -I$(ROOT)/tests \
	-I$(ROOT)/tests/deps/doctest -I$(PLUGIN)/deps/json/include $(SANITIZE))))

$(OUT)/cs-demo-ui: $(foreach source,$(LAUNCHER),$(call object,launcher,$(source)))
	@mkdir -p $(@D)
	$(CXX) $(LDFLAGS) -s -o $@ $^
$(OUT)/cs-demo-ui-window: $(foreach source,$(filter-out $(WINDOW_OWN) $(WINDOW_IMGUI),$(WINDOW)),\
	$(call object,launcher,$(source))) $(foreach source,$(WINDOW_OWN) $(WINDOW_IMGUI),$(call object,window,$(source)))
	@mkdir -p $(@D)
	$(CXX) $(LDFLAGS) -s -o $@ $^ $(SDL_LIBS) -lpthread
$(OBJ)/hud_tests: $(foreach source,$(TESTS),$(call object,tests,$(source)))
	$(CXX) $(SANITIZE) -o $@ $^

-include $(shell find $(OBJ)/launcher $(OBJ)/window $(OBJ)/tests -name '*.d' 2>/dev/null)
