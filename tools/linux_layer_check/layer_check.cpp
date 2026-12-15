// Draws the HUD the way CS2 gets it on Linux, without CS2: a Vulkan program on a headless surface, the real Vulkan
// loader, the layer installed as the launcher installs it, and the plugin's overlay, panel and input code. The engine
// is stubbed. build.sh in this folder builds and runs it; see docs/linux.md.
//
//   layer_check <game folder> <output folder>

#include <dlfcn.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "buttons_overlay.h"
#include "hud_events.h"
#include "hud_panel_model.h"
#include "hud_playback.h"
#include "hud_review.h"
#include "hud_settings.h"
#include "hud_state.h"
#include "overlay.h"
#include "playback_overlay.h"
#include "playback_overlay_state.h"
#include "plugin.h"
#include "sdl.h"
#include "voice_indicator.h"

constexpr int kWidth = 1920;
constexpr int kHeight = 1080;

// ---- What the engine side of the plugin answers.

std::atomic<bool> isPlaybackPaused{false};
std::atomic<bool> isXrayEnabled{true};
std::atomic<float> playbackSpeed{1.f};
std::atomic<int> playbackTick{0};
std::atomic<int> playbackTotalTicks{100000};
static std::vector<std::string> commands;
static std::vector<int> seeks;
static HudFrameReading reading;
typedef void (*SetPlaybackStateFn)(const OverlayPlaybackState* state);
static SetPlaybackStateFn setPlaybackState = nullptr;

void Log(const char* message, ...) {
    va_list args;
    va_start(args, message);
    printf("  log: ");
    vprintf(message, args);
    va_end(args);
    printf("\n");
}
void ApplyPlaybackAction(const PlaybackAction&) {}
const HudFrameReading& GetHudFrameReading() { return reading; }
void HudRequestKillerPov() {}
void HudRequestShotReplay(int) {}
void HudRequestStep(HudStepMode, int) {}
void HudRequestTickStep(int) {}
void HudRestoreSpectatingConVarsAtQuit() {}
bool HudResumeAtMostRealTime(float) { return false; }
bool IsPlaybackPanelVisible() { return false; }
bool IsVoiceIndicatorDrawn() { return false; }
static void PushPlaying(bool isPlaying) {
    isPlaybackActive = isPlaying;
    OverlayPlaybackState state = {};
    state.isPlaying = isPlaying;
    setPlaybackState(&state);
}
bool PlaybackOverlayConnectLayer(void* lib) {
    setPlaybackState = (SetPlaybackStateFn)dlsym(lib, "CsdmOverlaySetPlaybackState");
    return setPlaybackState != nullptr;
}
void PlaybackOverlayDisconnectLayer() {}
void QueueEngineCommand(const std::string& command) { commands.push_back(command); }
bool SeekPlaybackToTick(int tick) {
    seeks.push_back(tick);
    return true;
}
void SetPlaybackPanelVisible(bool) {}
void SetVoiceIndicatorVisible(bool) {}
bool VoiceIndicatorConnectLayer(void*) { return true; }
void VoiceIndicatorDisconnectLayer() {}

// ---- The check.

static int failures = 0;

static void Check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += ok ? 0 : 1;
}

#define VK(call)                                                        \
    do {                                                                \
        VkResult result = (call);                                       \
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {      \
            printf("FAIL %s: VkResult %d\n", #call, (int)result);       \
            exit(1);                                                    \
        }                                                               \
    } while (0)

typedef std::vector<uint8_t> Pixels;

struct Game {
    VkInstance instance;
    VkPhysicalDevice physicalDevice;
    VkDevice device;
    VkQueue queue;
    VkSurfaceKHR surface;
    VkSwapchainKHR swapchain;
    std::vector<VkImage> images;
    VkCommandPool pool;
    VkBuffer buffer;
    VkDeviceMemory memory;
    uint8_t* mapped;

    void Create();
    Pixels Frame();
    void Submit(VkCommandBuffer commands, VkSemaphore signal);
};

void Game::Create() {
    const char* instanceExtensions[] = {"VK_KHR_surface", "VK_EXT_headless_surface"};
    VkApplicationInfo application = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo instanceInfo = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &application;
    instanceInfo.enabledExtensionCount = 2;
    instanceInfo.ppEnabledExtensionNames = instanceExtensions;
    VK(vkCreateInstance(&instanceInfo, nullptr, &instance));

    uint32_t count = 1;
    vkEnumeratePhysicalDevices(instance, &count, &physicalDevice);
    float priority = 1.f;
    VkDeviceQueueCreateInfo queueInfo = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;
    const char* deviceExtensions[] = {"VK_KHR_swapchain"};
    VkDeviceCreateInfo deviceInfo = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = 1;
    deviceInfo.ppEnabledExtensionNames = deviceExtensions;
    VK(vkCreateDevice(physicalDevice, &deviceInfo, nullptr, &device));
    vkGetDeviceQueue(device, 0, 0, &queue);

    auto createSurface =
        (PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT");
    VkHeadlessSurfaceCreateInfoEXT surfaceInfo = {VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    VK(createSurface(instance, &surfaceInfo, nullptr, &surface));
    VkBool32 isSupported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, 0, surface, &isSupported);

    VkSwapchainCreateInfoKHR swapchainInfo = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    swapchainInfo.surface = surface;
    swapchainInfo.minImageCount = 3;
    swapchainInfo.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
    swapchainInfo.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    swapchainInfo.imageExtent = {kWidth, kHeight};
    swapchainInfo.imageArrayLayers = 1;
    swapchainInfo.imageUsage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    swapchainInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    swapchainInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swapchainInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    VK(vkCreateSwapchainKHR(device, &swapchainInfo, nullptr, &swapchain));
    vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr);
    images.resize(count);
    vkGetSwapchainImagesKHR(device, swapchain, &count, images.data());

    VkCommandPoolCreateInfo poolInfo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VK(vkCreateCommandPool(device, &poolInfo, nullptr, &pool));

    VkBufferCreateInfo bufferInfo = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = kWidth * kHeight * 4;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VK(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer));
    VkMemoryRequirements needs;
    vkGetBufferMemoryRequirements(device, buffer, &needs);
    VkPhysicalDeviceMemoryProperties types;
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &types);
    VkMemoryAllocateInfo memoryInfo = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    memoryInfo.allocationSize = needs.size;
    VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0; i < types.memoryTypeCount; i++) {
        if ((needs.memoryTypeBits >> i & 1) != 0 && (types.memoryTypes[i].propertyFlags & wanted) == wanted) {
            memoryInfo.memoryTypeIndex = i;
            break;
        }
    }
    VK(vkAllocateMemory(device, &memoryInfo, nullptr, &memory));
    VK(vkBindBufferMemory(device, buffer, memory, 0));
    VK(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void**)&mapped));
}

void Game::Submit(VkCommandBuffer commandBuffer, VkSemaphore signal) {
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commandBuffer;
    submit.signalSemaphoreCount = signal != VK_NULL_HANDLE ? 1 : 0;
    submit.pSignalSemaphores = &signal;
    VK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
}

static void Barrier(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &barrier);
}

// Clears an image as the game's frame, presents it, and reads back what the layer left in it.
Pixels Game::Frame() {
    uint32_t index = 0;
    VkFence fence;
    VkFenceCreateInfo fenceInfo = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK(vkCreateFence(device, &fenceInfo, nullptr, &fence));
    VK(vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, VK_NULL_HANDLE, fence, &index));
    VK(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));
    vkDestroyFence(device, fence, nullptr);

    VkCommandBuffer commandBuffers[2];
    VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = pool;
    allocate.commandBufferCount = 2;
    VK(vkAllocateCommandBuffers(device, &allocate, commandBuffers));
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(commandBuffers[0], &begin));
    VkClearColorValue sand = {{0.45f, 0.40f, 0.33f, 1.f}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    Barrier(commandBuffers[0], images[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdClearColorImage(commandBuffers[0], images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &sand, 1, &range);
    Barrier(commandBuffers[0], images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    VK(vkEndCommandBuffer(commandBuffers[0]));
    VkSemaphore rendered;
    VkSemaphoreCreateInfo semaphoreInfo = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &rendered));
    Submit(commandBuffers[0], rendered);

    VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &rendered;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain;
    present.pImageIndices = &index;
    VK(vkQueuePresentKHR(queue, &present));
    vkQueueWaitIdle(queue);

    // Not the game's to read once presented, but a headless surface leaves it as it was.
    VK(vkBeginCommandBuffer(commandBuffers[1], &begin));
    Barrier(commandBuffers[1], images[index], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy copy = {};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {kWidth, kHeight, 1};
    vkCmdCopyImageToBuffer(commandBuffers[1], images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    Barrier(commandBuffers[1], images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    VK(vkEndCommandBuffer(commandBuffers[1]));
    Submit(commandBuffers[1], VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);
    vkDestroySemaphore(device, rendered, nullptr);
    vkFreeCommandBuffers(device, pool, 2, commandBuffers);
    return Pixels(mapped, mapped + kWidth * kHeight * 4);
}

static int ChangedPixels(const Pixels& a, const Pixels& b) {
    int changed = 0;
    for (size_t i = 0; i < a.size(); i += 4) {
        changed += memcmp(&a[i], &b[i], 3) != 0 ? 1 : 0;
    }
    return changed;
}

static void SavePpm(const Pixels& bgra, const std::string& path) {
    FILE* file = fopen(path.c_str(), "wb");
    if (file == nullptr) {
        printf("FAIL can't write %s\n", path.c_str());
        exit(1);
    }
    fprintf(file, "P6 %d %d 255\n", kWidth, kHeight);
    for (size_t i = 0; i < bgra.size(); i += 4) {
        uint8_t rgb[3] = {bgra[i + 2], bgra[i + 1], bgra[i]};
        fwrite(rgb, 1, 3, file);
    }
    fclose(file);
}

// A counter-strafe with an AK: running right, letting go and tapping left, a shot too early and one after stopping.
static void PlayStrafe() {
    constexpr uint64_t kMoveLeft = 1u << 9;
    constexpr uint64_t kMoveRight = 1u << 10;
    static HudPanelFrame frame;
    static HudShotTracker tracker;
    int panelTick = -1;
    float speed = 0.f;
    for (int i = 0; i < 128; i++) {
        bool isStopping = i >= 90 && i < 97;
        bool isRunning = i >= 20 && i < 90;
        speed = isRunning ? std::min(215.f, speed + 9.f) : isStopping ? std::max(0.f, speed - 33.f) : 0.f;
        int shots = i == 92 || i == 112 ? 1 : 0;
        HudPanelReading r;
        r.tick = 5000 + i;
        r.speed = speed;
        r.showsThreshold = true;
        r.maxSpeed = 215.f;
        r.threshold = 73.1f;
        r.isScoped = false;
        r.weaponClassName = "weapon_ak47";
        r.buttons = isRunning ? kMoveRight : isStopping ? kMoveLeft : 0;
        r.hasButtons = true;
        r.isOnGround = 1;
        r.isHit = false;
        frame.hasPlayer = true;
        frame.isAlive = true;
        HudShowReading(r, &panelTick, &frame);
        tracker.Update(r.tick, speed, r.threshold, true, 1, shots, {true, r.threshold}, false, {}, nullptr);
        frame.shots = tracker;
        frame.tickInterval = kHudDefaultTickInterval;
        playbackTick = r.tick;
    }
    HudPublishPanelFrame(frame);
}

typedef bool (*FakePushFn)(SdlEvent* event);
typedef void (*FakeSetupFn)(bool isRelative, int width, int height);
static FakePushFn push;

static bool Motion(float x, float y, bool isHeld) {
    SdlEvent event = {};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x;
    event.motion.y = y;
    event.motion.state = isHeld ? SDL_BUTTON_LMASK : 0;
    return push(&event);
}
static bool Button(uint32_t type, float x, float y) {
    SdlEvent event = {};
    event.type = type;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    return push(&event);
}
static bool Wheel(float x, float y, float notches) {
    SdlEvent event = {};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = notches;
    event.wheel.mouseX = x;
    event.wheel.mouseY = y;
    return push(&event);
}

int main(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "layer_check <game folder> <output folder>\n");
        return 2;
    }
    gameDirectory = argv[1];
    std::string out = argv[2];
    void* sdl = dlopen("libSDL3.so.0", RTLD_NOW);
    if (sdl == nullptr) {
        printf("FAIL %s\n", dlerror());
        return 1;
    }
    push = (FakePushFn)dlsym(sdl, "FakePush");
    auto setup = (FakeSetupFn)dlsym(sdl, "FakeSetup");
    setup(false, kWidth, kHeight);

    Game game;
    game.Create();
    Pixels empty = game.Frame();

    PlayStrafe();
    SetButtonsOverlayVisible(true);
    InstallOverlay();
    Check(setPlaybackState != nullptr, "the plugin found the layer the Vulkan loader loaded");
    if (setPlaybackState == nullptr) {
        return 1;
    }
    Check(ChangedPixels(empty, game.Frame()) == 0, "nothing is drawn outside a demo");

    PushPlaying(true);
    game.Frame();
    Pixels panel = game.Frame();
    SavePpm(panel, out + "/panel.ppm");
    Check(ChangedPixels(empty, panel) > 5000, "the panel is drawn during a demo");

    // The main panel sits at the right middle of the screen.
    float fractionX, fractionY;
    GetButtonsOverlayPosition(&fractionX, &fractionY);
    float x = fractionX * kWidth - 60.f;
    float y = fractionY * kHeight;
    Check(Motion(x, y, false), "the game still gets mouse moves over the panel");
    for (int i = 0; i < 3; i++) {
        game.Frame();
    }
    Pixels controls = game.Frame();
    SavePpm(controls, out + "/controls.ppm");
    Check(ChangedPixels(panel, controls) > 1000, "the cursor brings the controls out");

    Check(!Wheel(x, y, 1.f), "the wheel over the graph is taken");
    Check(ChangedPixels(controls, game.Frame()) > 500, "and zooms it");
    Wheel(x, y, -5.f);
    Check(Wheel(200.f, 200.f, 1.f), "the wheel elsewhere goes to the game");

    Check(Button(SDL_EVENT_MOUSE_BUTTON_DOWN, 200.f, 200.f), "a click elsewhere goes to the game");
    Button(SDL_EVENT_MOUSE_BUTTON_UP, 200.f, 200.f);

    // The panel's empty top left corner, found by what drags it.
    float grabX = 0.f;
    float grabY = 0.f;
    for (float gy = y - 200.f; gy < y + 200.f && grabX == 0.f; gy += 6.f) {
        for (float gx = fractionX * kWidth - 360.f; gx < fractionX * kWidth && grabX == 0.f; gx += 12.f) {
            if (Button(SDL_EVENT_MOUSE_BUTTON_DOWN, gx, gy)) {
                Button(SDL_EVENT_MOUSE_BUTTON_UP, gx, gy);
                continue;
            }
            float before = fractionX;
            Motion(gx - 300.f, gy + 100.f, true);
            Button(SDL_EVENT_MOUSE_BUTTON_UP, gx - 300.f, gy + 100.f);
            GetButtonsOverlayPosition(&fractionX, &fractionY);
            if (fractionX != before) {
                grabX = gx;
                grabY = gy;
            }
        }
    }
    Check(grabX != 0.f, "the panel can be dragged");
    game.Frame();
    SavePpm(game.Frame(), out + "/dragged.ppm");

    // Every button once: a press and a release in place, over the whole row of controls.
    size_t presses = 0;
    for (float by = fractionY * kHeight - 220.f; by < fractionY * kHeight + 220.f; by += 8.f) {
        for (float bx = fractionX * kWidth - 420.f; bx < fractionX * kWidth + 20.f; bx += 8.f) {
            Motion(bx, by, false);
            Button(SDL_EVENT_MOUSE_BUTTON_DOWN, bx, by);
            Button(SDL_EVENT_MOUSE_BUTTON_UP, bx, by);
            presses++;
            if (!seeks.empty() && !commands.empty()) {
                break;
            }
        }
        game.Frame();
    }
    Check(!seeks.empty(), "a replay button seeks the demo");
    Check(!commands.empty(), "a toggle queues its console command");

    // A game window twice the size the game renders at.
    setup(false, kWidth * 2, kHeight * 2);
    float cx, cy;
    Motion(1000.f, 600.f, false);
    Check(OverlayGetCursorPositionInWindow(&cx, &cy) && cx == 500.f && cy == 300.f,
          "the cursor is scaled from the window to the frame");
    setup(true, kWidth, kHeight);
    Motion(1000.f, 600.f, false);
    Check(!OverlayGetCursorPositionInWindow(&cx, &cy), "no cursor while the mouse turns the camera");
    setup(false, kWidth, kHeight);

    PushPlaying(false);
    game.Frame();
    Check(ChangedPixels(empty, game.Frame()) == 0, "the panel goes when the demo ends");
    Check(Button(SDL_EVENT_MOUSE_BUTTON_DOWN, fractionX * kWidth - 60.f, fractionY * kHeight),
          "and no longer takes clicks");

    PushPlaying(true);
    game.Frame();
    RemoveOverlay();
    Check(ChangedPixels(empty, game.Frame()) == 0, "nothing is drawn once the plugin has shut down");

    printf(failures == 0 ? "All checks passed.\n" : "%d checks failed.\n", failures);
    fflush(stdout);
    _exit(failures == 0 ? 0 : 1);
}
