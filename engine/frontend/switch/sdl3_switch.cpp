#include <SDL3/SDL.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <malloc.h>
#include <netinet/in.h>
#include <pthread.h>
#include <switch.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifndef PH_SWITCH_APP_DIR
#define PH_SWITCH_APP_DIR "sdmc:/switch/PhantomHourglass/"
#endif

extern "C" {
extern int __system_argc;
extern char** __system_argv;
}

namespace {

std::string g_error;
std::string g_base_path = PH_SWITCH_APP_DIR;
int g_nxlink_sock = -1;
bool g_socket_init = false;
bool g_set_init = false;
bool g_applet_locked = false;

SDL_LogOutputFunction g_log_cb = nullptr;
void* g_log_userdata = nullptr;
uint64_t g_start_ns = 0;

uint64_t now_ns() {
    return armTicksToNs(armGetSystemTick());
}

void set_error(const std::string& msg) {
    g_error = msg;
}

// ---- Window & EGL ----
struct SwitchWindow {
    int w = 1280;
    int h = 720;
    NWindow* nw = nullptr;
};

SwitchWindow g_window;
bool g_window_open = false;

int g_gl_major = 4;
int g_gl_minor = 3;
int g_gl_profile = SDL_GL_CONTEXT_PROFILE_CORE;
int g_gl_flags = 0;

EGLDisplay g_egl_display = EGL_NO_DISPLAY;
EGLSurface g_egl_surface = EGL_NO_SURFACE;
EGLConfig g_egl_config = nullptr;
thread_local EGLContext g_current_ctx = EGL_NO_CONTEXT;

void query_switch_resolution(int& w, int& h) {
    if (appletGetOperationMode() == AppletOperationMode_Console) {
        w = 1920;
        h = 1080;
    } else {
        w = 1280;
        h = 720;
    }
}

// ---- Events, Gamepad & Touch ----
std::deque<SDL_Event> g_events;
PadState g_pad{};
bool g_pad_init = false;
bool g_pad_opened = false;
bool g_pad_announce_pending = true;
uint64_t g_prev_buttons = 0;

bool g_touch_active = false;
uint32_t g_active_finger_id = 0;
float g_touch_nx = 0.0f;
float g_touch_ny = 0.0f;

bool g_key_state[SDL_SCANCODE_COUNT] = {};

struct ButtonMapping {
    uint64_t nx_mask;
    SDL_GamepadButton sdl_btn;
};

// Nintendo Switch layout -> positional SDL_GamepadButton (EAST = right button = DS A, SOUTH = bottom = DS B).
constexpr ButtonMapping kButtonMap[] = {
    {HidNpadButton_B,                   SDL_GAMEPAD_BUTTON_SOUTH},
    {HidNpadButton_A,                   SDL_GAMEPAD_BUTTON_EAST},
    {HidNpadButton_Y,                   SDL_GAMEPAD_BUTTON_WEST},
    {HidNpadButton_X,                   SDL_GAMEPAD_BUTTON_NORTH},
    {HidNpadButton_Minus,               SDL_GAMEPAD_BUTTON_BACK},
    {HidNpadButton_Plus,                SDL_GAMEPAD_BUTTON_START},
    {HidNpadButton_StickL,              SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {HidNpadButton_StickR,              SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {HidNpadButton_L | HidNpadButton_ZL, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {HidNpadButton_R | HidNpadButton_ZR, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {HidNpadButton_Left,                SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {HidNpadButton_Right,               SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
    {HidNpadButton_Up,                  SDL_GAMEPAD_BUTTON_DPAD_UP},
    {HidNpadButton_Down,                SDL_GAMEPAD_BUTTON_DPAD_DOWN},
};

void pump_switch_events() {
    if (!appletMainLoop()) {
        SDL_Event q{};
        q.type = SDL_EVENT_QUIT;
        g_events.push_back(q);
        return;
    }

    if (g_pad_announce_pending) {
        g_pad_announce_pending = false;
        SDL_Event add{};
        add.type = SDL_EVENT_GAMEPAD_ADDED;
        add.gdevice.which = 1;
        g_events.push_back(add);
    }

    if (g_pad_init) {
        padUpdate(&g_pad);
        const uint64_t cur = padGetButtons(&g_pad);
        for (const auto& m : kButtonMap) {
            if ((cur & m.nx_mask) && !(g_prev_buttons & m.nx_mask)) {
                SDL_Event ev{};
                ev.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                ev.gbutton.which = 1;
                ev.gbutton.button = static_cast<uint8_t>(m.sdl_btn);
                ev.gbutton.down = true;
                g_events.push_back(ev);
            }
        }
        g_prev_buttons = cur;
    }

    HidTouchScreenState touch{};
    if (hidGetTouchScreenStates(&touch, 1) > 0) {
        const uint64_t touch_ns = SDL_GetTicks() * 1000000ull;
        if (touch.count > 0) {
            const auto& t = touch.touches[0];
            const float nx = std::clamp(float(t.x) / 1280.0f, 0.0f, 1.0f);
            const float ny = std::clamp(float(t.y) / 720.0f, 0.0f, 1.0f);
            if (!g_touch_active) {
                g_touch_active = true;
                g_active_finger_id = t.finger_id + 1;
                g_touch_nx = nx;
                g_touch_ny = ny;

                SDL_Event fd{};
                fd.type = SDL_EVENT_FINGER_DOWN;
                fd.tfinger.timestamp = touch_ns;
                fd.tfinger.fingerID = g_active_finger_id;
                fd.tfinger.x = nx;
                fd.tfinger.y = ny;
                g_events.push_back(fd);

                // Emit a left mouse click in window pixels so tapping inside the open side Menu works by touch.
                SDL_Event md{};
                md.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                md.button.button = SDL_BUTTON_LEFT;
                md.button.down = true;
                md.button.x = nx * float(g_window.w);
                md.button.y = ny * float(g_window.h);
                g_events.push_back(md);
            } else if (t.finger_id + 1 == g_active_finger_id) {
                const float dx = nx - g_touch_nx;
                const float dy = ny - g_touch_ny;
                g_touch_nx = nx;
                g_touch_ny = ny;
                if (dx != 0.0f || dy != 0.0f) {
                    SDL_Event fm{};
                    fm.type = SDL_EVENT_FINGER_MOTION;
                    fm.tfinger.timestamp = touch_ns;
                    fm.tfinger.fingerID = g_active_finger_id;
                    fm.tfinger.x = nx;
                    fm.tfinger.y = ny;
                    fm.tfinger.dx = dx;
                    fm.tfinger.dy = dy;
                    g_events.push_back(fm);
                }
            }
        } else if (g_touch_active) {
            SDL_Event fu{};
            fu.type = SDL_EVENT_FINGER_UP;
            fu.tfinger.timestamp = touch_ns;
            fu.tfinger.fingerID = g_active_finger_id;
            fu.tfinger.x = g_touch_nx;
            fu.tfinger.y = g_touch_ny;
            g_events.push_back(fu);
            g_touch_active = false;
        }
    }
}

// ---- Properties & Threads ----
struct PropBag {
    std::unordered_map<std::string, void*> ptrs;
    std::unordered_map<std::string, std::string> strs;
    std::unordered_map<std::string, int64_t> nums;
};
std::mutex g_props_mutex;
SDL_PropertiesID g_next_prop_id = 1;
std::unordered_map<SDL_PropertiesID, PropBag> g_props;

void* switch_pthread_entry(void* p);

}  // namespace

struct SDL_Gamepad {
    SDL_JoystickID id = 1;
};
static SDL_Gamepad g_gamepad_instance{};

struct SDL_Thread {
    pthread_t handle{};
    SDL_ThreadFunction fn = nullptr;
    void* userdata = nullptr;
    int status = 0;
};

namespace {
void* switch_pthread_entry(void* p) {
    auto* t = static_cast<SDL_Thread*>(p);
    t->status = t->fn(t->userdata);
    return nullptr;
}
}  // namespace

// Fixed-capacity circular ring buffer for zero-allocation 48 kHz S16 stereo audio streaming.
struct SDL_AudioStream {
    static constexpr size_t kNumBufs = 4;
    static constexpr size_t kBufBytes = 4096;     // 1024 stereo S16 frames (~21.3 ms at 48 kHz)
    static constexpr size_t kAlignBytes = 0x2000;
    static constexpr size_t kRingCap = 65536;     // ~341 ms max queued

    std::mutex mutex;
    std::array<uint8_t, kRingCap> ring{};
    size_t head = 0;
    size_t tail = 0;
    size_t count = 0;
    std::atomic<bool> paused{true};
    std::atomic<bool> stop{false};
    bool audout_ok = false;
    AudioOutBuffer nx_bufs[kNumBufs]{};
    void* sample_mem[kNumBufs]{};
    std::thread worker;

    void push(const uint8_t* src, size_t len) {
        std::lock_guard<std::mutex> lock(mutex);
        const size_t space = kRingCap - count;
        if (len > space) {
            // Drop oldest bytes if ring overflows (caller already caps at ~100 ms, so this is just a safety guard).
            const size_t drop = len - space;
            head = (head + drop) % kRingCap;
            count -= drop;
        }
        const size_t first = std::min(len, kRingCap - tail);
        std::memcpy(ring.data() + tail, src, first);
        if (len > first) {
            std::memcpy(ring.data(), src + first, len - first);
        }
        tail = (tail + len) % kRingCap;
        count += len;
    }

    size_t pop(uint8_t* dst, size_t max_len) {
        std::lock_guard<std::mutex> lock(mutex);
        const size_t got = std::min(count, max_len);
        if (got == 0) return 0;
        const size_t first = std::min(got, kRingCap - head);
        std::memcpy(dst, ring.data() + head, first);
        if (got > first) {
            std::memcpy(dst + first, ring.data(), got - first);
        }
        head = (head + got) % kRingCap;
        count -= got;
        return got;
    }
};

extern "C" {

void SDL_SwitchSetArgs(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path candidate;
    if (argc > 0 && argv && argv[0] && argv[0][0] != '\0') {
        fs::path p(argv[0]);
        if (p.has_parent_path()) candidate = p.parent_path();
    }
    const fs::path def_dir(PH_SWITCH_APP_DIR);
    if (!candidate.empty() && fs::exists(candidate / "rom", ec)) {
        std::string s = candidate.generic_string();
        if (!s.empty() && s.back() != '/') s.push_back('/');
        g_base_path = s;
    } else if (fs::exists(def_dir, ec)) {
        g_base_path = PH_SWITCH_APP_DIR;
    } else if (!candidate.empty()) {
        std::string s = candidate.generic_string();
        if (!s.empty() && s.back() != '/') s.push_back('/');
        g_base_path = s;
    } else {
        g_base_path = PH_SWITCH_APP_DIR;
    }
    fs::create_directories(fs::path(g_base_path) / "rom", ec);
    fs::create_directories(fs::path(g_base_path) / "data", ec);
}

bool SDL_Init(SDL_InitFlags flags) {
    if (g_start_ns == 0) {
        g_start_ns = now_ns();
        SDL_SwitchSetArgs(__system_argc, __system_argv);
    }

    if (!g_applet_locked) {
        appletLockExit();
        g_applet_locked = true;
    }
    if (!g_socket_init && __nxlink_host.s_addr != 0) {
        if (R_SUCCEEDED(socketInitializeDefault())) {
            g_socket_init = true;
            g_nxlink_sock = nxlinkStdio();
        }
    }
    if (!g_set_init && R_SUCCEEDED(setInitialize())) {
        g_set_init = true;
    }
    if ((flags & SDL_INIT_GAMEPAD) && !g_pad_init) {
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&g_pad);
        hidInitializeTouchScreen();
        g_pad_init = true;
    }
    return true;
}

void SDL_Quit(void) {
    if (g_egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_egl_surface != EGL_NO_SURFACE) {
            eglDestroySurface(g_egl_display, g_egl_surface);
            g_egl_surface = EGL_NO_SURFACE;
        }
        eglTerminate(g_egl_display);
        g_egl_display = EGL_NO_DISPLAY;
    }
    if (g_set_init) {
        setExit();
        g_set_init = false;
    }
    if (g_nxlink_sock >= 0) {
        close(g_nxlink_sock);
        g_nxlink_sock = -1;
    }
    if (g_socket_init) {
        socketExit();
        g_socket_init = false;
    }
    if (g_applet_locked) {
        appletUnlockExit();
        g_applet_locked = false;
    }
}

bool SDL_SetHint(const char*, const char*) { return true; }
const char* SDL_GetError(void) { return g_error.c_str(); }
const char* SDL_GetPlatform(void) { return "Nintendo Switch"; }
int SDL_GetNumLogicalCPUCores(void) { return 4; }
int SDL_GetSystemRAM(void) { return 4096; }
void SDL_free(void* mem) { std::free(mem); }

void SDL_SetLogOutputFunction(SDL_LogOutputFunction callback, void* userdata) {
    g_log_cb = callback;
    g_log_userdata = userdata;
}

void SDL_Log(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (g_log_cb) g_log_cb(g_log_userdata, 0, SDL_LOG_PRIORITY_INFO, buf);
    else std::fprintf(stderr, "%s\n", buf);
}

const char* SDL_GetBasePath(void) {
    return g_base_path.c_str();
}

char* SDL_GetPrefPath(const char*, const char*) {
    const std::string p = g_base_path + "data/";
    char* out = static_cast<char*>(std::malloc(p.size() + 1));
    if (out) std::memcpy(out, p.c_str(), p.size() + 1);
    return out;
}

bool SDL_OpenURL(const char*) {
    set_error("Opening browser URLs is not supported on Nintendo Switch");
    return false;
}

SDL_Locale** SDL_GetPreferredLocales(int* count) {
    // Default to "en" so PT-BR translations (which replace the English slot in DS ROMs) load automatically.
    static SDL_Locale loc{"en", "US"};
    auto** arr = static_cast<SDL_Locale**>(std::malloc(sizeof(SDL_Locale*) * 2));
    if (!arr) {
        if (count) *count = 0;
        return nullptr;
    }
    arr[0] = &loc;
    arr[1] = nullptr;
    if (count) *count = 1;
    return arr;
}

uint64_t SDL_GetTicksNS(void) {
    const uint64_t t = now_ns();
    return g_start_ns ? (t - g_start_ns) : t;
}

uint64_t SDL_GetTicks(void) {
    return SDL_GetTicksNS() / 1000000ull;
}

void SDL_Delay(uint32_t ms) {
    svcSleepThread(uint64_t(ms) * 1000000ull);
}

void SDL_DelayPrecise(uint64_t ns) {
    if (ns > 0) svcSleepThread(ns);
}

// ---- Video / Window / OpenGL ----
const char* SDL_GetCurrentVideoDriver(void) { return "switch-egl-mesa"; }
SDL_DisplayID SDL_GetPrimaryDisplay(void) { return 1; }

bool SDL_GetDisplayUsableBounds(SDL_DisplayID, SDL_Rect* rect) {
    if (!rect) return false;
    int w = 1280, h = 720;
    query_switch_resolution(w, h);
    *rect = {0, 0, w, h};
    return true;
}

const SDL_DisplayMode* SDL_GetCurrentDisplayMode(SDL_DisplayID) {
    static SDL_DisplayMode mode{1, 0, 1280, 720, 1.0f, 60.0f};
    query_switch_resolution(mode.w, mode.h);
    return &mode;
}

SDL_Window* SDL_CreateWindow(const char*, int, int, SDL_WindowFlags) {
    query_switch_resolution(g_window.w, g_window.h);
    g_window.nw = nwindowGetDefault();
    if (g_window.nw) {
        nwindowSetDimensions(g_window.nw, g_window.w, g_window.h);
    }
    g_window_open = true;
    return reinterpret_cast<SDL_Window*>(&g_window);
}

void SDL_DestroyWindow(SDL_Window*) { g_window_open = false; }
bool SDL_SetWindowTitle(SDL_Window*, const char*) { return true; }
bool SDL_SetWindowMinimumSize(SDL_Window*, int, int) { return true; }
bool SDL_SetWindowFullscreen(SDL_Window*, bool) { return true; }

bool SDL_GetWindowSizeInPixels(SDL_Window*, int* w, int* h) {
    if (w) *w = g_window.w;
    if (h) *h = g_window.h;
    return true;
}

float SDL_GetWindowPixelDensity(SDL_Window*) { return 1.0f; }
float SDL_GetWindowDisplayScale(SDL_Window*) { return g_window.h >= 1080 ? 1.5f : 1.0f; }

bool SDL_GL_SetAttribute(SDL_GLAttr attr, int value) {
    switch (attr) {
        case SDL_GL_CONTEXT_MAJOR_VERSION: g_gl_major = value; break;
        case SDL_GL_CONTEXT_MINOR_VERSION: g_gl_minor = value; break;
        case SDL_GL_CONTEXT_PROFILE_MASK:  g_gl_profile = value; break;
        case SDL_GL_CONTEXT_FLAGS:         g_gl_flags = value; break;
        default: break;
    }
    return true;
}

SDL_GLContext SDL_GL_CreateContext(SDL_Window*) {
    if (g_egl_display == EGL_NO_DISPLAY) {
        g_egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (g_egl_display == EGL_NO_DISPLAY) {
            set_error("eglGetDisplay failed");
            return nullptr;
        }
        if (!eglInitialize(g_egl_display, nullptr, nullptr)) {
            set_error("eglInitialize failed");
            g_egl_display = EGL_NO_DISPLAY;
            return nullptr;
        }
    }

    const bool want_es = (g_gl_profile == SDL_GL_CONTEXT_PROFILE_ES);
    if (!eglBindAPI(want_es ? EGL_OPENGL_ES_API : EGL_OPENGL_API)) {
        set_error("eglBindAPI failed");
        return nullptr;
    }

    const EGLint cfg_attribs[] = {
        EGL_RENDERABLE_TYPE, want_es ? EGL_OPENGL_ES3_BIT_KHR : EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE
    };
    EGLint num_configs = 0;
    if (!eglChooseConfig(g_egl_display, cfg_attribs, &g_egl_config, 1, &num_configs) || num_configs == 0) {
        set_error("eglChooseConfig failed");
        return nullptr;
    }

    if (g_egl_surface == EGL_NO_SURFACE) {
        g_egl_surface = eglCreateWindowSurface(g_egl_display, g_egl_config, g_window.nw, nullptr);
        if (g_egl_surface == EGL_NO_SURFACE) {
            set_error("eglCreateWindowSurface failed");
            return nullptr;
        }
    }

    std::vector<EGLint> ctx_attribs = {
        EGL_CONTEXT_MAJOR_VERSION_KHR, g_gl_major,
        EGL_CONTEXT_MINOR_VERSION_KHR, g_gl_minor,
    };
    if (!want_es) {
        ctx_attribs.push_back(EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR);
        ctx_attribs.push_back(EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR);
    }
    ctx_attribs.push_back(EGL_NONE);

    EGLContext ctx = eglCreateContext(g_egl_display, g_egl_config, EGL_NO_CONTEXT, ctx_attribs.data());
    if (ctx == EGL_NO_CONTEXT) {
        set_error("eglCreateContext failed");
        return nullptr;
    }
    if (!eglMakeCurrent(g_egl_display, g_egl_surface, g_egl_surface, ctx)) {
        set_error("eglMakeCurrent failed");
        eglDestroyContext(g_egl_display, ctx);
        return nullptr;
    }
    g_current_ctx = ctx;
    return reinterpret_cast<SDL_GLContext>(ctx);
}

bool SDL_GL_MakeCurrent(SDL_Window*, SDL_GLContext ctx) {
    if (g_egl_display == EGL_NO_DISPLAY) return false;
    EGLContext ectx = reinterpret_cast<EGLContext>(ctx);
    EGLSurface surf = ectx ? g_egl_surface : EGL_NO_SURFACE;
    if (!eglMakeCurrent(g_egl_display, surf, surf, ectx)) return false;
    g_current_ctx = ectx;
    return true;
}

SDL_GLContext SDL_GL_GetCurrentContext(void) {
    return reinterpret_cast<SDL_GLContext>(g_current_ctx);
}

bool SDL_GL_SetSwapInterval(int interval) {
    if (g_egl_display == EGL_NO_DISPLAY) return false;
    return eglSwapInterval(g_egl_display, interval) == EGL_TRUE;
}

bool SDL_GL_SwapWindow(SDL_Window*) {
    if (g_egl_display == EGL_NO_DISPLAY || g_egl_surface == EGL_NO_SURFACE) return false;
    return eglSwapBuffers(g_egl_display, g_egl_surface) == EGL_TRUE;
}

bool SDL_GL_DestroyContext(SDL_GLContext ctx) {
    if (g_egl_display == EGL_NO_DISPLAY || !ctx) return false;
    if (g_current_ctx == reinterpret_cast<EGLContext>(ctx)) {
        eglMakeCurrent(g_egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        g_current_ctx = EGL_NO_CONTEXT;
    }
    return eglDestroyContext(g_egl_display, reinterpret_cast<EGLContext>(ctx)) == EGL_TRUE;
}

void (*SDL_GL_GetProcAddress(const char* proc))(void) {
    return eglGetProcAddress(proc);
}

// ---- MessageBox ----
bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags, const char* title, const char* message, SDL_Window*) {
    std::fprintf(stderr, "[%s] %s\n", title ? title : "Message", message ? message : "");
    if (g_egl_surface == EGL_NO_SURFACE) {
        consoleInit(nullptr);
        std::printf("\n  === %s ===\n\n  %s\n\n  Place your ROM in:\n    %srom/\n\n  Press [+] or [A] to exit.\n",
                    title ? title : "Error", message ? message : "", g_base_path.c_str());
        consoleUpdate(nullptr);
        if (!g_pad_init) {
            padConfigureInput(1, HidNpadStyleSet_NpadStandard);
            padInitializeDefault(&g_pad);
            g_pad_init = true;
        }
        while (appletMainLoop()) {
            padUpdate(&g_pad);
            if (padGetButtonsDown(&g_pad) & (HidNpadButton_Plus | HidNpadButton_A | HidNpadButton_B)) break;
            consoleUpdate(nullptr);
            svcSleepThread(16000000ull);
        }
        consoleExit(nullptr);
    }
    return true;
}

bool SDL_ShowMessageBox(const SDL_MessageBoxData* data, int* buttonid) {
    if (data) SDL_ShowSimpleMessageBox(data->flags, data->title, data->message, data->window);
    if (buttonid) *buttonid = 0;
    return true;
}

// ---- Audio (libnx audout: native 48 kHz 16-bit stereo PCM) ----
SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID, const SDL_AudioSpec*,
                                           SDL_AudioStreamCallback, void*) {
    auto* s = new SDL_AudioStream();
    if (R_FAILED(audoutInitialize()) || R_FAILED(audoutStartAudioOut())) {
        set_error("audoutInitialize/audoutStartAudioOut failed");
        delete s;
        return nullptr;
    }
    s->audout_ok = true;

    for (size_t i = 0; i < SDL_AudioStream::kNumBufs; i++) {
        s->sample_mem[i] = memalign(0x1000, SDL_AudioStream::kAlignBytes);
        std::memset(s->sample_mem[i], 0, SDL_AudioStream::kAlignBytes);
        armDCacheFlush(s->sample_mem[i], SDL_AudioStream::kAlignBytes);

        s->nx_bufs[i].next = nullptr;
        s->nx_bufs[i].buffer = s->sample_mem[i];
        s->nx_bufs[i].buffer_size = SDL_AudioStream::kAlignBytes;
        s->nx_bufs[i].data_size = SDL_AudioStream::kBufBytes;
        s->nx_bufs[i].data_offset = 0;
        audoutAppendAudioOutBuffer(&s->nx_bufs[i]);
    }

    s->worker = std::thread([s]() {
        while (!s->stop.load(std::memory_order_relaxed)) {
            AudioOutBuffer* released = nullptr;
            uint32_t released_count = 0;
            if (R_FAILED(audoutWaitPlayFinish(&released, &released_count, 100000000ull)) || !released) {
                continue;
            }
            auto* dst = static_cast<uint8_t*>(released->buffer);
            const size_t got = s->paused.load(std::memory_order_relaxed) ? 0 : s->pop(dst, SDL_AudioStream::kBufBytes);
            if (got < SDL_AudioStream::kBufBytes) {
                int16_t last_l = 0, last_r = 0;
                if (got >= 4) {
                    std::memcpy(&last_l, dst + got - 4, 2);
                    std::memcpy(&last_r, dst + got - 2, 2);
                }
                const size_t rem_bytes = SDL_AudioStream::kBufBytes - got;
                std::memset(dst + got, 0, rem_bytes);
                const size_t fade_frames = std::min<size_t>(rem_bytes / 4, 64);
                auto* out16 = reinterpret_cast<int16_t*>(dst + got);
                for (size_t i = 0; i < fade_frames; i++) {
                    const int32_t num = static_cast<int32_t>(fade_frames - 1 - i);
                    const int32_t den = static_cast<int32_t>(fade_frames);
                    out16[i * 2 + 0] = static_cast<int16_t>((last_l * num) / den);
                    out16[i * 2 + 1] = static_cast<int16_t>((last_r * num) / den);
                }
            }
            armDCacheFlush(dst, SDL_AudioStream::kBufBytes);
            released->next = nullptr;
            released->data_size = SDL_AudioStream::kBufBytes;
            released->data_offset = 0;
            audoutAppendAudioOutBuffer(released);
        }
    });
    return s;
}

bool SDL_ResumeAudioStreamDevice(SDL_AudioStream* stream) {
    if (!stream) return false;
    stream->paused.store(false, std::memory_order_relaxed);
    return true;
}

bool SDL_PauseAudioStreamDevice(SDL_AudioStream* stream) {
    if (!stream) return false;
    stream->paused.store(true, std::memory_order_relaxed);
    return true;
}

int SDL_GetAudioStreamQueued(SDL_AudioStream* stream) {
    if (!stream) return 0;
    std::lock_guard<std::mutex> lock(stream->mutex);
    return static_cast<int>(stream->count);
}

bool SDL_PutAudioStreamData(SDL_AudioStream* stream, const void* buf, int len) {
    if (!stream || !buf || len <= 0) return false;
    stream->push(static_cast<const uint8_t*>(buf), static_cast<size_t>(len));
    return true;
}

void SDL_DestroyAudioStream(SDL_AudioStream* stream) {
    if (!stream) return;
    stream->stop.store(true, std::memory_order_relaxed);
    if (stream->audout_ok) audoutStopAudioOut();
    if (stream->worker.joinable()) stream->worker.join();
    if (stream->audout_ok) audoutExit();
    for (size_t i = 0; i < SDL_AudioStream::kNumBufs; i++) {
        std::free(stream->sample_mem[i]);
    }
    delete stream;
}

// ---- Keyboard & Mouse ----
const bool* SDL_GetKeyboardState(int* numkeys) {
    if (numkeys) *numkeys = SDL_SCANCODE_COUNT;
    return g_key_state;
}

const char* SDL_GetScancodeName(SDL_Scancode scancode) {
    switch (scancode) {
        case SDL_SCANCODE_X: return "X";
        case SDL_SCANCODE_Z: return "Z";
        case SDL_SCANCODE_RETURN: return "Return";
        case SDL_SCANCODE_ESCAPE: return "Escape";
        case SDL_SCANCODE_BACKSPACE: return "Backspace";
        case SDL_SCANCODE_RSHIFT: return "Right Shift";
        default: return "";
    }
}

SDL_MouseButtonFlags SDL_GetMouseState(float* x, float* y) {
    if (x) *x = g_touch_nx * float(g_window.w);
    if (y) *y = g_touch_ny * float(g_window.h);
    return 0;
}

SDL_MouseButtonFlags SDL_GetRelativeMouseState(float* x, float* y) {
    if (x) *x = 0.0f;
    if (y) *y = 0.0f;
    return 0;
}

SDL_Window* SDL_GetMouseFocus(void) {
    return g_window_open ? reinterpret_cast<SDL_Window*>(&g_window) : nullptr;
}

// ---- Gamepad ----
SDL_JoystickID* SDL_GetGamepads(int* count) {
    auto* ids = static_cast<SDL_JoystickID*>(std::malloc(sizeof(SDL_JoystickID) * 2));
    if (!ids) {
        if (count) *count = 0;
        return nullptr;
    }
    ids[0] = 1;
    ids[1] = 0;
    if (count) *count = 1;
    return ids;
}

SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID instance_id) {
    if (instance_id != 1) return nullptr;
    g_pad_opened = true;
    return &g_gamepad_instance;
}

void SDL_CloseGamepad(SDL_Gamepad*) { g_pad_opened = false; }
SDL_Gamepad* SDL_GetGamepadFromID(SDL_JoystickID instance_id) {
    return (instance_id == 1 && g_pad_opened) ? &g_gamepad_instance : nullptr;
}
SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad* gamepad) { return gamepad ? gamepad->id : 0; }

bool SDL_GetGamepadButton(SDL_Gamepad* gamepad, SDL_GamepadButton button) {
    if (!gamepad || !g_pad_init) return false;
    const uint64_t cur = padGetButtons(&g_pad);
    for (const auto& m : kButtonMap) {
        if (m.sdl_btn == button) return (cur & m.nx_mask) != 0;
    }
    return false;
}

int16_t SDL_GetGamepadAxis(SDL_Gamepad* gamepad, SDL_GamepadAxis axis) {
    if (!gamepad || !g_pad_init) return 0;
    const uint64_t buttons = padGetButtons(&g_pad);
    const HidAnalogStickState ls = padGetStickPos(&g_pad, 0);
    const HidAnalogStickState rs = padGetStickPos(&g_pad, 1);
    auto clamp16 = [](int32_t v) -> int16_t { return static_cast<int16_t>(std::clamp(v, -32767, 32767)); };
    switch (axis) {
        case SDL_GAMEPAD_AXIS_LEFTX:         return clamp16(ls.x);
        case SDL_GAMEPAD_AXIS_LEFTY:         return clamp16(-ls.y);
        case SDL_GAMEPAD_AXIS_RIGHTX:        return clamp16(rs.x);
        case SDL_GAMEPAD_AXIS_RIGHTY:        return clamp16(-rs.y);
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:  return (buttons & HidNpadButton_ZL) ? 32767 : 0;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return (buttons & HidNpadButton_ZR) ? 32767 : 0;
    }
    return 0;
}

// ---- Events ----
bool SDL_PollEvent(SDL_Event* event) {
    if (g_events.empty()) pump_switch_events();
    if (g_events.empty()) return false;
    if (event) *event = g_events.front();
    g_events.pop_front();
    return true;
}

// ---- Properties & Threads ----
SDL_PropertiesID SDL_CreateProperties(void) {
    std::lock_guard<std::mutex> lock(g_props_mutex);
    const SDL_PropertiesID id = g_next_prop_id++;
    g_props[id] = PropBag{};
    return id;
}

void SDL_DestroyProperties(SDL_PropertiesID props) {
    std::lock_guard<std::mutex> lock(g_props_mutex);
    g_props.erase(props);
}

bool SDL_SetPointerProperty(SDL_PropertiesID props, const char* name, void* value) {
    if (!name) return false;
    std::lock_guard<std::mutex> lock(g_props_mutex);
    g_props[props].ptrs[name] = value;
    return true;
}

bool SDL_SetStringProperty(SDL_PropertiesID props, const char* name, const char* value) {
    if (!name) return false;
    std::lock_guard<std::mutex> lock(g_props_mutex);
    g_props[props].strs[name] = value ? value : "";
    return true;
}

bool SDL_SetNumberProperty(SDL_PropertiesID props, const char* name, int64_t value) {
    if (!name) return false;
    std::lock_guard<std::mutex> lock(g_props_mutex);
    g_props[props].nums[name] = value;
    return true;
}

SDL_Thread* SDL_CreateThreadWithProperties(SDL_PropertiesID props) {
    SDL_ThreadFunction fn = nullptr;
    void* userdata = nullptr;
    size_t stack_size = 8 * 1024 * 1024;
    {
        std::lock_guard<std::mutex> lock(g_props_mutex);
        auto it = g_props.find(props);
        if (it == g_props.end()) {
            set_error("invalid properties ID");
            return nullptr;
        }
        if (auto p = it->second.ptrs.find(SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER); p != it->second.ptrs.end())
            fn = reinterpret_cast<SDL_ThreadFunction>(p->second);
        if (auto p = it->second.ptrs.find(SDL_PROP_THREAD_CREATE_USERDATA_POINTER); p != it->second.ptrs.end())
            userdata = p->second;
        if (auto p = it->second.nums.find(SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER); p != it->second.nums.end() && p->second > 0)
            stack_size = static_cast<size_t>(p->second);
    }
    if (!fn) {
        set_error("missing thread entry function");
        return nullptr;
    }

    auto* t = new SDL_Thread();
    t->fn = fn;
    t->userdata = userdata;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stack_size);
    const int rc = pthread_create(&t->handle, &attr, switch_pthread_entry, t);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        set_error("pthread_create failed");
        delete t;
        return nullptr;
    }
    return t;
}

void SDL_WaitThread(SDL_Thread* thread, int* status) {
    if (!thread) return;
    pthread_join(thread->handle, nullptr);
    if (status) *status = thread->status;
    delete thread;
}

}  // extern "C"
