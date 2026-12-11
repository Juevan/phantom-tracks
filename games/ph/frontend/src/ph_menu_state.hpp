#pragma once

#include <cstdint>

namespace ph {

// DTCM addresses for Game::mModeId, subMode, and UnkClass_027e1054.
// Identical between USA (AZEE) and Europe (AZEP).
constexpr uint32_t kAddrGameModeId = 0x027E0618u;
constexpr uint32_t kAddrSubMode    = 0x027E077Cu;
constexpr uint32_t kAddrHudMenuPtr = 0x027E1054u;

constexpr uint32_t kGameModeAdventure = 2u;

inline bool in_main_ram(uint32_t addr) {
    return addr >= 0x02000000u && addr < 0x02400000u;
}

// The bottom Menu bar (< Save | Items | Map) forms a wide HUD cluster (>= 160 px across) near y >= 152,
// distinct from the closed Menu button (~56 px) and wider pickup text (y0 < 152).
inline bool has_menu_bar_hud_cluster(int x0, int y0, int x1, int y1) {
    return y0 >= 152 && (y1 - y0) <= 44 && (x1 - x0) >= 160;
}

template <class Move>
inline bool has_menu_bar_hud(const Move* moves, int count) {
    if (!moves || count <= 0) return false;
    for (int i = 0; i < count; i++) {
        if (has_menu_bar_hud_cluster(moves[i].x0, moves[i].y0, moves[i].x1, moves[i].y1))
            return true;
    }
    return false;
}

// True when Phantom Hourglass has its in-game bottom Menu bar (< Save | Items | Map) or a menu/inventory/map/save
// subscreen open during Adventure mode, so the floating minimap hides out of the way.
inline bool is_in_game_menu_open(uint32_t mode, uint32_t sub, uint8_t hm_flag, bool hud_menu_bar) {
    if (mode != kGameModeAdventure) return false;
    if (hud_menu_bar) return true;                           // Bottom Menu bar (< Save | Items | Map)
    if (hm_flag != 0) return true;                           // Map / Sea Chart / Pause / Save state
    if (sub >= 19u && sub <= 23u) return true;               // Inventory / Items / Collection and fades
    if (sub >= 40u && sub <= 57u) return true;               // Pause / Equip / Map / Save subscreens
    return false;
}

template <class Peek32, class Move>
inline bool read_in_game_menu_open(Peek32&& peek32, const Move* moves, int move_count) {
    const uint32_t mode = peek32(kAddrGameModeId);
    if (mode != kGameModeAdventure) return false;
    const uint32_t sub = peek32(kAddrSubMode);
    if (is_in_game_menu_open(mode, sub, 0u, has_menu_bar_hud(moves, move_count))) return true;
    const uint32_t hm = peek32(kAddrHudMenuPtr);
    const uint8_t hm_flag = in_main_ram(hm) ? static_cast<uint8_t>((peek32(hm) >> 16) & 0xFFu) : 0u;
    return hm_flag != 0;
}

}  // namespace ph
