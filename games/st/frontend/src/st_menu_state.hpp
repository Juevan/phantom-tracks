#pragma once

#include <cstdint>

namespace st {

// DTCM pointer to GameModeManager (identical in USA BKIE and Europe BKIP rev 0/1).
constexpr uint32_t kAddrGameModeManager = 0x027E0994u;
constexpr uint32_t kOverlayAdventure  = 22u;
constexpr uint32_t kOverlayMenuDrawer = 8u;
constexpr uint32_t kOverlayCollection = 2u;

inline bool in_main_ram(uint32_t addr) {
    return addr >= 0x02000000u && addr < 0x02400000u;
}

// True when Spirit Tracks has its in-game Menu bar (Items + Save | Collection | Map), Collection subscreen,
// Pause/Save&Quit menu, or any Map overlay open during Adventure mode.
inline bool is_in_game_menu_open(const uint32_t* loaded, int count, uint32_t pause_state) {
    if (!loaded || count <= 4) return false;
    if (loaded[4] != kOverlayAdventure) return false;
    if (pause_state != 0) return true;  // Pause / Save & Quit ("Continue / Save & Quit")
    if (loaded[1] == kOverlayMenuDrawer || loaded[1] == kOverlayCollection) return true;
    for (int i = 0; i < count; i++) {
        const uint32_t o = loaded[i];
        if (o == 5u || o == 6u || o == 10u || o == 12u) return true;  // Map / Rail / Train / Tetsuo maps
    }
    return false;
}

template <class Peek32>
inline bool read_in_game_menu_open(const uint32_t* loaded, int count, Peek32&& peek32) {
    if (!loaded || count <= 4 || loaded[4] != kOverlayAdventure) return false;
    if (is_in_game_menu_open(loaded, count, 0u)) return true;
    const uint32_t mgr = peek32(kAddrGameModeManager);
    if (!in_main_ram(mgr)) return false;
    const uint32_t m15c = peek32(mgr + 0x15Cu);
    return in_main_ram(m15c) && peek32(m15c) != 0u;
}

}  // namespace st
