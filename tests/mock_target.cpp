#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <string>

namespace {

namespace fs = std::filesystem;

struct MockCombatEntity {
    uint8_t pad0[0x70];
    uint32_t combatType;
    uint8_t pad1[0x240 - 0x74];
    float lockedHpPercent;
    float hp;
    float hpMax;
    float naturalLockPercent;
};

struct MockTargetSharedState {
    uint64_t magic;
    volatile uint64_t heartbeat;
    volatile uint32_t dllLoaded;
    volatile uint32_t reserved;
    volatile float playerHp;
    volatile float transformedPlayerHp;
    volatile float enemyHp;
    volatile float petHp;
};

constexpr uint64_t kMockMagic = 0x524F494D4F434B31ULL;  // "ROIMOCK1"

using MockTickCombatFn = void (*)(MockCombatEntity* player,
                                  MockCombatEntity* transformedPlayer,
                                  MockCombatEntity* enemy,
                                  MockCombatEntity* pet,
                                  float damagePerTick);
using MockTouchFn = uint32_t (*)();

fs::path GetExeDir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(std::wstring(buf, len)).parent_path();
}

void InitEntity(MockCombatEntity& entity, uint32_t combatType, float maxHp) {
    std::memset(&entity, 0, sizeof(entity));
    entity.combatType = combatType;
    entity.lockedHpPercent = 0.0f;
    entity.hp = maxHp;
    entity.hpMax = maxHp;
    entity.naturalLockPercent = 0.0f;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    bool verbose = false;
    DWORD delayDllMs = 0;
    fs::path dllPath = GetExeDir() / L"mock_game_dll.dll";

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"--verbose") == 0) {
            verbose = true;
        } else if (std::wcscmp(argv[i], L"--delay-dll-ms") == 0 && i + 1 < argc) {
            delayDllMs = static_cast<DWORD>(std::wcstoul(argv[++i], nullptr, 10));
        } else if (std::wcscmp(argv[i], L"--dll-path") == 0 && i + 1 < argc) {
            dllPath = argv[++i];
        }
    }

    const DWORD pid = GetCurrentProcessId();
    wchar_t shmName[128] = {};
    wchar_t exitEventName[128] = {};
    std::swprintf(shmName, 128, L"Local\\ROI_MockTarget_Shm_%lu", pid);
    std::swprintf(exitEventName, 128, L"Local\\ROI_MockTarget_Exit_%lu", pid);

    HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE,
                                     nullptr,
                                     PAGE_READWRITE,
                                     0,
                                     sizeof(MockTargetSharedState),
                                     shmName);
    if (!hMap) {
        std::fprintf(stderr, "CreateFileMappingW failed: %lu\n", GetLastError());
        return 1;
    }

    auto* shm = static_cast<MockTargetSharedState*>(
        MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(MockTargetSharedState)));
    if (!shm) {
        CloseHandle(hMap);
        std::fprintf(stderr, "MapViewOfFile failed: %lu\n", GetLastError());
        return 1;
    }

    HANDLE hExitEvent = CreateEventW(nullptr, TRUE, FALSE, exitEventName);
    if (!hExitEvent) {
        UnmapViewOfFile(shm);
        CloseHandle(hMap);
        std::fprintf(stderr, "CreateEventW failed: %lu\n", GetLastError());
        return 1;
    }

    MockCombatEntity player{};
    MockCombatEntity transformedPlayer{};
    MockCombatEntity enemy{};
    MockCombatEntity pet{};

    constexpr float kInitialHp = 100000.0f;
    InitEntity(player, 0x01, kInitialHp);             // CombatType.Player
    InitEntity(transformedPlayer, 0x05, kInitialHp);  // CombatType.Player | CombatType.Pet
    InitEntity(enemy, 0x02, kInitialHp);              // CombatType.Enemy
    InitEntity(pet, 0x04, kInitialHp);                // CombatType.Pet

    shm->magic = kMockMagic;
    shm->heartbeat = 0;
    shm->dllLoaded = 0;
    shm->reserved = 0;
    shm->playerHp = player.hp;
    shm->transformedPlayerHp = transformedPlayer.hp;
    shm->enemyHp = enemy.hp;
    shm->petHp = pet.hp;

    HMODULE hDll = nullptr;
    MockTickCombatFn tickCombat = nullptr;

    auto loadGameDll = [&]() -> bool {
        hDll = LoadLibraryW(dllPath.c_str());
        if (!hDll) {
            std::fwprintf(stderr,
                          L"LoadLibraryW(%ls) failed: %lu\n",
                          dllPath.c_str(),
                          GetLastError());
            return false;
        }
        tickCombat = reinterpret_cast<MockTickCombatFn>(
            reinterpret_cast<void*>(GetProcAddress(hDll, "MockTickCombat")));
        auto touchFn = reinterpret_cast<MockTouchFn>(
            reinterpret_cast<void*>(GetProcAddress(hDll, "MockTouchIl2cppRoutines")));
        if (!tickCombat || !touchFn) {
            std::fprintf(stderr, "GetProcAddress failed\n");
            return false;
        }
        volatile uint32_t keep = touchFn();
        (void)keep;
        tickCombat(&player, &transformedPlayer, &enemy, &pet, 1.0f);
        shm->playerHp = player.hp;
        shm->transformedPlayerHp = transformedPlayer.hp;
        shm->enemyHp = enemy.hp;
        shm->petHp = pet.hp;
        shm->heartbeat = shm->heartbeat + 1;
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&shm->dllLoaded), 1);
        return true;
    };

    if (delayDllMs == 0) {
        if (!loadGameDll()) {
            CloseHandle(hExitEvent);
            UnmapViewOfFile(shm);
            CloseHandle(hMap);
            return 2;
        }
    }

    std::printf("READY pid=%lu dll_loaded=%u player_hp=%.2f pet_player_hp=%.2f enemy_hp=%.2f pet_hp=%.2f\n",
                pid,
                static_cast<unsigned>(shm->dllLoaded),
                player.hp,
                transformedPlayer.hp,
                enemy.hp,
                pet.hp);
    std::fflush(stdout);

    if (delayDllMs > 0) {
        const DWORD startWait = GetTickCount();
        while (GetTickCount() - startWait < delayDllMs) {
            if (WaitForSingleObject(hExitEvent, 10) == WAIT_OBJECT_0) {
                CloseHandle(hExitEvent);
                UnmapViewOfFile(shm);
                CloseHandle(hMap);
                return 0;
            }
            shm->heartbeat = shm->heartbeat + 1;
        }
        if (!loadGameDll()) {
            CloseHandle(hExitEvent);
            UnmapViewOfFile(shm);
            CloseHandle(hMap);
            return 2;
        }
        std::printf("DLL_LOADED pid=%lu\n", pid);
        std::fflush(stdout);
    }

    while (WaitForSingleObject(hExitEvent, 10) == WAIT_TIMEOUT) {
        if (tickCombat) {
            tickCombat(&player, &transformedPlayer, &enemy, &pet, 1.0f);
            // Keep simulation running indefinitely if a long manual run ever gets near 100 HP.
            if (player.hp <= 100.0f) player.hp = kInitialHp;
            if (transformedPlayer.hp <= 100.0f) transformedPlayer.hp = kInitialHp;
            if (enemy.hp <= 100.0f) enemy.hp = kInitialHp;
            if (pet.hp <= 100.0f) pet.hp = kInitialHp;

            shm->playerHp = player.hp;
            shm->transformedPlayerHp = transformedPlayer.hp;
            shm->enemyHp = enemy.hp;
            shm->petHp = pet.hp;
        }
        shm->heartbeat = shm->heartbeat + 1;

        if (verbose && (shm->heartbeat % 25) == 0) {
            std::printf("TICK hb=%llu player_hp=%.2f pet_player_hp=%.2f enemy_hp=%.2f pet_hp=%.2f\n",
                        static_cast<unsigned long long>(shm->heartbeat),
                        player.hp,
                        transformedPlayer.hp,
                        enemy.hp,
                        pet.hp);
            std::fflush(stdout);
        }
    }

    if (hDll) {
        FreeLibrary(hDll);
    }
    CloseHandle(hExitEvent);
    UnmapViewOfFile(shm);
    CloseHandle(hMap);
    return 0;
}
