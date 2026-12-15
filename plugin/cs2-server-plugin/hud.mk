# Builds the HUD on Linux, the counterpart of hud.props: make -f hud.mk -j$(nproc). Lists and flags come from
# upstream's Makefile, so a subtree pull keeps them in step.

.DEFAULT_GOAL := hud

include Makefile

ROOT = ../..
OUT = $(ROOT)/out/linux
OBJ = $(ROOT)/out/obj/linux
FONTS = $(ROOT)/fonts/saira-semi-condensed
VULKAN_HEADERS ?=

# IMGUI_USE_WCHAR32 and the ImGui sources must be the layer's: it lends its ImGui context to the plugin.
HUD_FLAGS = -DHUD_MINIMAL=1 -DIMGUI_USE_WCHAR32 -DNDEBUG -O2 -fno-strict-aliasing -I./deps/imgui -I$(ROOT)/shared
HUD_PLUGIN_FLAGS = $(filter-out -shared,$(CXXFLAGS)) $(HUD_FLAGS) $(INCLUDE_DIRS)
HUD_LAYER_FLAGS = $(filter-out -shared,$(VULKAN_LAYER_CXXFLAGS)) -DHUD_MINIMAL=1 $(VULKAN_LAYER_INCLUDE_DIRS) \
	$(if $(VULKAN_HEADERS),-I$(VULKAN_HEADERS)) -Wa,-I$(FONTS)

HUD_PLUGIN_SRC = $(filter-out websocket.cpp buttons_overlay.cpp %/easywsclient.cpp,$(SRC_FILES)) \
	$(filter-out hud_fonts.cpp hud_memory_probe.cpp,$(wildcard hud_*.cpp)) \
	$(ROOT)/shared/gameinfo_session.cpp $(ROOT)/shared/text.cpp $(ROOT)/shared/posix_files.cpp \
	./deps/imgui/imgui.cpp ./deps/imgui/imgui_draw.cpp ./deps/imgui/imgui_tables.cpp ./deps/imgui/imgui_widgets.cpp
HUD_LAYER_SRC = $(VULKAN_LAYER_SRC_FILES) ./vulkan-layer/hud_layer.cpp

object = $(OBJ)/$(1)/$(subst ../,,$(patsubst ./%,%,$(basename $(2)))).o
HUD_PLUGIN_OBJ = $(foreach source,$(HUD_PLUGIN_SRC),$(call object,plugin,$(source)))
HUD_LAYER_OBJ = $(foreach source,$(HUD_LAYER_SRC),$(call object,layer,$(source)))

.PHONY: hud hud-clean
hud: $(OUT)/libserver.so $(OUT)/libcs_demo_ui_vulkan_layer.so

hud-clean:
	rm -rf $(OBJ)/plugin $(OBJ)/layer $(OUT)/libserver.so $(OUT)/libcs_demo_ui_vulkan_layer.so

define compile
$(call object,$(1),$(2)): $(2) hud.mk Makefile
	@mkdir -p $$(@D)
	$$(CXX) $$($(3)) -MMD -MP -c $$< -o $$@
endef
$(foreach source,$(HUD_PLUGIN_SRC),$(eval $(call compile,plugin,$(source),HUD_PLUGIN_FLAGS)))
$(foreach source,$(HUD_LAYER_SRC),$(eval $(call compile,layer,$(source),HUD_LAYER_FLAGS)))

$(call object,layer,./vulkan-layer/hud_layer.cpp): $(wildcard $(FONTS)/*.ttf)

# --no-undefined: a shared build doesn't report a missing symbol, the game fails to load the library instead. The
# version script hides everything but CreateInterface, so no ImGui in the process (MangoHud, Steam) mixes with ours.
$(OUT)/libserver.so: $(HUD_PLUGIN_OBJ) hud_exports.map
	@mkdir -p $(@D)
	$(CXX) -shared -fPIC -s -o $@ $(HUD_PLUGIN_OBJ) $(LIB_DIRS) -Wl,--start-group $(LIBS) -Wl,--end-group \
		-Wl,--no-undefined -Wl,--version-script=hud_exports.map

$(OUT)/libcs_demo_ui_vulkan_layer.so: $(HUD_LAYER_OBJ)
	@mkdir -p $(@D)
	$(CXX) -shared -fPIC -s -o $@ $(HUD_LAYER_OBJ) $(VULKAN_LAYER_LIBS) -Wl,--no-undefined

-include $(HUD_PLUGIN_OBJ:.o=.d) $(HUD_LAYER_OBJ:.o=.d)
