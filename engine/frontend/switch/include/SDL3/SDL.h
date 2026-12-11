#pragma once

#include <cstddef>
#include <cstdint>

#ifndef SDLCALL
#define SDLCALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

// ---- Init ----
using SDL_InitFlags = uint32_t;
constexpr SDL_InitFlags SDL_INIT_AUDIO   = 0x00000010u;
constexpr SDL_InitFlags SDL_INIT_VIDEO   = 0x00000020u;
constexpr SDL_InitFlags SDL_INIT_GAMEPAD = 0x00002000u;

#define SDL_HINT_TOUCH_MOUSE_EVENTS "SDL_TOUCH_MOUSE_EVENTS"

bool SDL_Init(SDL_InitFlags flags);
void SDL_Quit(void);
bool SDL_SetHint(const char* name, const char* value);
const char* SDL_GetError(void);
const char* SDL_GetPlatform(void);
int SDL_GetNumLogicalCPUCores(void);
int SDL_GetSystemRAM(void);
void SDL_free(void* mem);

// ---- Logging ----
enum SDL_LogPriority {
    SDL_LOG_PRIORITY_INVALID = 0,
    SDL_LOG_PRIORITY_TRACE,
    SDL_LOG_PRIORITY_VERBOSE,
    SDL_LOG_PRIORITY_DEBUG,
    SDL_LOG_PRIORITY_INFO,
    SDL_LOG_PRIORITY_WARN,
    SDL_LOG_PRIORITY_ERROR,
    SDL_LOG_PRIORITY_CRITICAL
};
using SDL_LogOutputFunction = void(SDLCALL*)(void* userdata, int category, SDL_LogPriority priority, const char* message);
void SDL_SetLogOutputFunction(SDL_LogOutputFunction callback, void* userdata);
void SDL_Log(const char* fmt, ...);

// ---- Paths & Locales ----
const char* SDL_GetBasePath(void);
char* SDL_GetPrefPath(const char* org, const char* app);
bool SDL_OpenURL(const char* url);

struct SDL_Locale {
    const char* language;
    const char* country;
};
SDL_Locale** SDL_GetPreferredLocales(int* count);

// ---- Timers ----
uint64_t SDL_GetTicks(void);
uint64_t SDL_GetTicksNS(void);
void SDL_Delay(uint32_t ms);
void SDL_DelayPrecise(uint64_t ns);

// ---- Video / Window / OpenGL ----
struct SDL_Window;
using SDL_GLContext = void*;
using SDL_DisplayID = uint32_t;
using SDL_WindowFlags = uint64_t;

constexpr SDL_WindowFlags SDL_WINDOW_OPENGL             = 0x0000000000000002ull;
constexpr SDL_WindowFlags SDL_WINDOW_RESIZABLE          = 0x0000000000000020ull;
constexpr SDL_WindowFlags SDL_WINDOW_FULLSCREEN         = 0x0000000000000001ull;
constexpr SDL_WindowFlags SDL_WINDOW_HIGH_PIXEL_DENSITY = 0x0000000000002000ull;

struct SDL_Rect {
    int x, y, w, h;
};
struct SDL_FRect {
    float x, y, w, h;
};
struct SDL_DisplayMode {
    SDL_DisplayID displayID;
    uint32_t format;
    int w;
    int h;
    float pixel_density;
    float refresh_rate;
};

enum SDL_GLAttr {
    SDL_GL_RED_SIZE = 0,
    SDL_GL_GREEN_SIZE,
    SDL_GL_BLUE_SIZE,
    SDL_GL_DEPTH_SIZE,
    SDL_GL_DOUBLEBUFFER,
    SDL_GL_CONTEXT_MAJOR_VERSION,
    SDL_GL_CONTEXT_MINOR_VERSION,
    SDL_GL_CONTEXT_FLAGS,
    SDL_GL_CONTEXT_PROFILE_MASK
};

constexpr int SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG = 0x0002;
constexpr int SDL_GL_CONTEXT_PROFILE_CORE            = 0x0001;
constexpr int SDL_GL_CONTEXT_PROFILE_ES              = 0x0004;

const char* SDL_GetCurrentVideoDriver(void);
SDL_DisplayID SDL_GetPrimaryDisplay(void);
bool SDL_GetDisplayUsableBounds(SDL_DisplayID displayID, SDL_Rect* rect);
const SDL_DisplayMode* SDL_GetCurrentDisplayMode(SDL_DisplayID displayID);

SDL_Window* SDL_CreateWindow(const char* title, int w, int h, SDL_WindowFlags flags);
void SDL_DestroyWindow(SDL_Window* window);
bool SDL_SetWindowTitle(SDL_Window* window, const char* title);
bool SDL_SetWindowMinimumSize(SDL_Window* window, int min_w, int min_h);
bool SDL_SetWindowFullscreen(SDL_Window* window, bool fullscreen);
bool SDL_GetWindowSizeInPixels(SDL_Window* window, int* w, int* h);
float SDL_GetWindowPixelDensity(SDL_Window* window);
float SDL_GetWindowDisplayScale(SDL_Window* window);

bool SDL_GL_SetAttribute(SDL_GLAttr attr, int value);
SDL_GLContext SDL_GL_CreateContext(SDL_Window* window);
bool SDL_GL_MakeCurrent(SDL_Window* window, SDL_GLContext ctx);
SDL_GLContext SDL_GL_GetCurrentContext(void);
bool SDL_GL_SetSwapInterval(int interval);
bool SDL_GL_SwapWindow(SDL_Window* window);
bool SDL_GL_DestroyContext(SDL_GLContext ctx);
void (*SDL_GL_GetProcAddress(const char* proc))(void);

// ---- MessageBox ----
using SDL_MessageBoxFlags = uint32_t;
constexpr SDL_MessageBoxFlags SDL_MESSAGEBOX_ERROR       = 0x00000010u;
constexpr SDL_MessageBoxFlags SDL_MESSAGEBOX_INFORMATION = 0x00000040u;

using SDL_MessageBoxButtonFlags = uint32_t;
constexpr SDL_MessageBoxButtonFlags SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT = 0x00000001u;
constexpr SDL_MessageBoxButtonFlags SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT = 0x00000002u;

struct SDL_MessageBoxButtonData {
    SDL_MessageBoxButtonFlags flags;
    int buttonID;
    const char* text;
};
struct SDL_MessageBoxData {
    SDL_MessageBoxFlags flags;
    SDL_Window* window;
    const char* title;
    const char* message;
    int numbuttons;
    const SDL_MessageBoxButtonData* buttons;
    const void* colorScheme;
};

bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags flags, const char* title, const char* message, SDL_Window* window);
bool SDL_ShowMessageBox(const SDL_MessageBoxData* messageboxdata, int* buttonid);

// ---- Audio ----
struct SDL_AudioStream;
using SDL_AudioDeviceID = uint32_t;
constexpr SDL_AudioDeviceID SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK = 0xFFFFFFFFu;

enum SDL_AudioFormat {
    SDL_AUDIO_S16 = 0x8010u
};
struct SDL_AudioSpec {
    SDL_AudioFormat format;
    int channels;
    int freq;
};
using SDL_AudioStreamCallback = void(SDLCALL*)(void* userdata, SDL_AudioStream* stream, int additional_amount, int total_amount);

SDL_AudioStream* SDL_OpenAudioDeviceStream(SDL_AudioDeviceID devid, const SDL_AudioSpec* spec,
                                           SDL_AudioStreamCallback callback, void* userdata);
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream* stream);
bool SDL_PauseAudioStreamDevice(SDL_AudioStream* stream);
int SDL_GetAudioStreamQueued(SDL_AudioStream* stream);
bool SDL_PutAudioStreamData(SDL_AudioStream* stream, const void* buf, int len);
void SDL_DestroyAudioStream(SDL_AudioStream* stream);

// ---- Keyboard & Mouse ----
enum SDL_Scancode {
    SDL_SCANCODE_UNKNOWN = 0,
    SDL_SCANCODE_C = 6,
    SDL_SCANCODE_L = 15,
    SDL_SCANCODE_M = 16,
    SDL_SCANCODE_N = 17,
    SDL_SCANCODE_R = 21,
    SDL_SCANCODE_S = 22,
    SDL_SCANCODE_X = 27,
    SDL_SCANCODE_Z = 29,
    SDL_SCANCODE_1 = 30,
    SDL_SCANCODE_2 = 31,
    SDL_SCANCODE_3 = 32,
    SDL_SCANCODE_4 = 33,
    SDL_SCANCODE_5 = 34,
    SDL_SCANCODE_6 = 35,
    SDL_SCANCODE_RETURN = 40,
    SDL_SCANCODE_ESCAPE = 41,
    SDL_SCANCODE_BACKSPACE = 42,
    SDL_SCANCODE_TAB = 43,
    SDL_SCANCODE_SPACE = 44,
    SDL_SCANCODE_MINUS = 45,
    SDL_SCANCODE_EQUALS = 46,
    SDL_SCANCODE_GRAVE = 53,
    SDL_SCANCODE_F1 = 58,
    SDL_SCANCODE_F2 = 59,
    SDL_SCANCODE_F3 = 60,
    SDL_SCANCODE_F4 = 61,
    SDL_SCANCODE_F5 = 62,
    SDL_SCANCODE_F6 = 63,
    SDL_SCANCODE_F7 = 64,
    SDL_SCANCODE_F8 = 65,
    SDL_SCANCODE_F9 = 66,
    SDL_SCANCODE_F10 = 67,
    SDL_SCANCODE_F11 = 68,
    SDL_SCANCODE_F12 = 69,
    SDL_SCANCODE_PAGEUP = 75,
    SDL_SCANCODE_PAGEDOWN = 78,
    SDL_SCANCODE_RIGHT = 79,
    SDL_SCANCODE_LEFT = 80,
    SDL_SCANCODE_DOWN = 81,
    SDL_SCANCODE_UP = 82,
    SDL_SCANCODE_KP_MINUS = 86,
    SDL_SCANCODE_KP_PLUS = 87,
    SDL_SCANCODE_KP_ENTER = 88,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_COUNT = 512
};

using SDL_MouseButtonFlags = uint32_t;
constexpr uint16_t SDL_KMOD_ALT = 0x0300u;
constexpr uint8_t SDL_BUTTON_LEFT = 1;
constexpr uint8_t SDL_BUTTON_RIGHT = 3;
constexpr SDL_MouseButtonFlags SDL_BUTTON_LMASK = (1u << (SDL_BUTTON_LEFT - 1));
constexpr SDL_MouseButtonFlags SDL_BUTTON_RMASK = (1u << (SDL_BUTTON_RIGHT - 1));

enum SDL_MouseWheelDirection {
    SDL_MOUSEWHEEL_NORMAL = 0,
    SDL_MOUSEWHEEL_FLIPPED = 1
};

const bool* SDL_GetKeyboardState(int* numkeys);
const char* SDL_GetScancodeName(SDL_Scancode scancode);
SDL_MouseButtonFlags SDL_GetMouseState(float* x, float* y);
SDL_MouseButtonFlags SDL_GetRelativeMouseState(float* x, float* y);
SDL_Window* SDL_GetMouseFocus(void);

// ---- Gamepad & Touch ----
struct SDL_Gamepad;
using SDL_JoystickID = uint32_t;
using SDL_FingerID = uint64_t;

enum SDL_GamepadButton {
    SDL_GAMEPAD_BUTTON_INVALID = -1,
    SDL_GAMEPAD_BUTTON_SOUTH = 0,
    SDL_GAMEPAD_BUTTON_EAST = 1,
    SDL_GAMEPAD_BUTTON_WEST = 2,
    SDL_GAMEPAD_BUTTON_NORTH = 3,
    SDL_GAMEPAD_BUTTON_BACK = 4,
    SDL_GAMEPAD_BUTTON_GUIDE = 5,
    SDL_GAMEPAD_BUTTON_START = 6,
    SDL_GAMEPAD_BUTTON_LEFT_STICK = 7,
    SDL_GAMEPAD_BUTTON_RIGHT_STICK = 8,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER = 9,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER = 10,
    SDL_GAMEPAD_BUTTON_DPAD_UP = 11,
    SDL_GAMEPAD_BUTTON_DPAD_DOWN = 12,
    SDL_GAMEPAD_BUTTON_DPAD_LEFT = 13,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT = 14,
    SDL_GAMEPAD_BUTTON_COUNT = 21
};

enum SDL_GamepadAxis {
    SDL_GAMEPAD_AXIS_LEFTX = 0,
    SDL_GAMEPAD_AXIS_LEFTY = 1,
    SDL_GAMEPAD_AXIS_RIGHTX = 2,
    SDL_GAMEPAD_AXIS_RIGHTY = 3,
    SDL_GAMEPAD_AXIS_LEFT_TRIGGER = 4,
    SDL_GAMEPAD_AXIS_RIGHT_TRIGGER = 5
};

SDL_JoystickID* SDL_GetGamepads(int* count);
SDL_Gamepad* SDL_OpenGamepad(SDL_JoystickID instance_id);
void SDL_CloseGamepad(SDL_Gamepad* gamepad);
SDL_Gamepad* SDL_GetGamepadFromID(SDL_JoystickID instance_id);
SDL_JoystickID SDL_GetGamepadID(SDL_Gamepad* gamepad);
bool SDL_GetGamepadButton(SDL_Gamepad* gamepad, SDL_GamepadButton button);
int16_t SDL_GetGamepadAxis(SDL_Gamepad* gamepad, SDL_GamepadAxis axis);

// ---- Events ----
enum SDL_EventType {
    SDL_EVENT_FIRST = 0,
    SDL_EVENT_QUIT = 0x100,
    SDL_EVENT_TERMINATING = 0x101,
    SDL_EVENT_WILL_ENTER_BACKGROUND = 0x103,
    SDL_EVENT_DID_ENTER_BACKGROUND = 0x104,
    SDL_EVENT_DID_ENTER_FOREGROUND = 0x106,
    SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED = 0x207,
    SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED = 0x20D,
    SDL_EVENT_WINDOW_CLOSE_REQUESTED = 0x20E,
    SDL_EVENT_KEY_DOWN = 0x300,
    SDL_EVENT_MOUSE_MOTION = 0x400,
    SDL_EVENT_MOUSE_BUTTON_DOWN = 0x401,
    SDL_EVENT_MOUSE_WHEEL = 0x403,
    SDL_EVENT_GAMEPAD_BUTTON_DOWN = 0x651,
    SDL_EVENT_GAMEPAD_ADDED = 0x653,
    SDL_EVENT_GAMEPAD_REMOVED = 0x654,
    SDL_EVENT_FINGER_DOWN = 0x700,
    SDL_EVENT_FINGER_UP = 0x701,
    SDL_EVENT_FINGER_MOTION = 0x702,
    SDL_EVENT_FINGER_CANCELED = 0x703
};

struct SDL_KeyboardEvent {
    uint32_t type;
    SDL_Scancode scancode;
    uint16_t mod;
    bool down;
    bool repeat;
};
struct SDL_MouseButtonEvent {
    uint32_t type;
    uint8_t button;
    bool down;
    float x;
    float y;
};
struct SDL_MouseWheelEvent {
    uint32_t type;
    float x;
    float y;
    SDL_MouseWheelDirection direction;
    float mouse_x;
    float mouse_y;
};
struct SDL_GamepadDeviceEvent {
    uint32_t type;
    SDL_JoystickID which;
};
struct SDL_GamepadButtonEvent {
    uint32_t type;
    SDL_JoystickID which;
    uint8_t button;
    bool down;
};
struct SDL_TouchFingerEvent {
    uint32_t type;
    uint64_t timestamp;
    SDL_FingerID fingerID;
    float x;
    float y;
    float dx;
    float dy;
};

union SDL_Event {
    uint32_t type;
    SDL_KeyboardEvent key;
    SDL_MouseButtonEvent button;
    SDL_MouseWheelEvent wheel;
    SDL_GamepadDeviceEvent gdevice;
    SDL_GamepadButtonEvent gbutton;
    SDL_TouchFingerEvent tfinger;
    uint8_t padding[64];
};

bool SDL_PollEvent(SDL_Event* event);

// ---- Threads & Properties ----
struct SDL_Thread;
using SDL_ThreadFunction = int(SDLCALL*)(void* data);
using SDL_PropertiesID = uint32_t;

#define SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER "SDL.thread.create.entry_function"
#define SDL_PROP_THREAD_CREATE_NAME_STRING            "SDL.thread.create.name"
#define SDL_PROP_THREAD_CREATE_USERDATA_POINTER       "SDL.thread.create.userdata"
#define SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER       "SDL.thread.create.stacksize"

SDL_PropertiesID SDL_CreateProperties(void);
void SDL_DestroyProperties(SDL_PropertiesID props);
bool SDL_SetPointerProperty(SDL_PropertiesID props, const char* name, void* value);
bool SDL_SetStringProperty(SDL_PropertiesID props, const char* name, const char* value);
bool SDL_SetNumberProperty(SDL_PropertiesID props, const char* name, int64_t value);

SDL_Thread* SDL_CreateThreadWithProperties(SDL_PropertiesID props);
void SDL_WaitThread(SDL_Thread* thread, int* status);

// Internal hook called from SDL_main.h to capture argv[0] (.nro path).
void SDL_SwitchSetArgs(int argc, char** argv);

#ifdef __cplusplus
}
#endif
