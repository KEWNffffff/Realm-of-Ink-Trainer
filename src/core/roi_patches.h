#pragma once

#include "process_patcher.h"

#include <vector>

namespace roi {

inline std::vector<PatchSpec> CreateRoiLockHpPatchSpecs() {
    return {
        PatchSpec{
            "player_lock_hp_refresh",
            L"GameAssembly.dll",
            "il2cpp",
            "F3 0F 10 87 40 02 00 00 F3 0F 10 88 34 01 00 00 0F 2F C1 77 03 0F 28 C1 F3 0F 11 87 40 02 00 00 EB 94 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B 15 ?? ?? ?? ?? 48 8B 4C 24 28 E8 ?? ?? ?? ?? 48 8B 4C 24 20 48 85 C9 75 11",
            34,
            {0x48, 0x8B, 0x15, 0x3D, 0xFE, 0x41, 0x04, 0x48, 0x8B, 0xCB, 0xE8, 0xE5, 0x87, 0x9E, 0xFF, 0xEB, 0x1B},
            {0xF6, 0x47, 0x70, 0x01, 0x74, 0x0B, 0xC7, 0x87, 0x40, 0x02, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x90},
        },
    };
}

}  // namespace roi
