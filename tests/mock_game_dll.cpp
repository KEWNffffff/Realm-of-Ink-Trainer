#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>

extern "C" {

struct MockCombatEntity {
    uint8_t pad0[0x70];
    uint32_t combatType;       // +0x70: 0x1=Player, 0x2=Enemy, 0x4=Pet, 0x5=Player|Pet
    uint8_t pad1[0x240 - 0x74];
    float lockedHpPercent;     // +0x240: 0.0f normally, 1.0f when locked
    float hp;                  // +0x244
    float hpMax;               // +0x248
    float naturalLockPercent;  // +0x24C
};

static_assert(offsetof(MockCombatEntity, combatType) == 0x70,
              "MockCombatEntity::combatType must match GameAssembly.dll offset +0x70");
static_assert(offsetof(MockCombatEntity, lockedHpPercent) == 0x240,
              "MockCombatEntity::lockedHpPercent must match GameAssembly.dll offset +0x240");

void MockRefreshLockHp(MockCombatEntity* entity);
uint32_t MockDuplicateRoutineA();
uint32_t MockDuplicateRoutineB();
uint32_t MockChunkBoundaryRoutine();

}  // extern "C"

// Place mock IL2CPP-like routines inside a dedicated executable+readable PE section "il2cpp"
// (IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ, non-writable).
__asm__(
    ".section il2cpp,\"xr\"\n"
    ".p2align 4\n"
    ".globl MockRefreshLockHp\n"
    "MockRefreshLockHp:\n"
    // Prologue & clear lockedHpPercent (+0x240) to naturalLockPercent (+0x24C)
    "    .byte 0x57\n"                                      // push rdi
    "    .byte 0x48, 0x89, 0xCF\n"                          // mov rdi, rcx
    "    .byte 0x8B, 0x87, 0x4C, 0x02, 0x00, 0x00\n"        // mov eax, [rdi+0x24C]
    "    .byte 0x89, 0x87, 0x40, 0x02, 0x00, 0x00\n"        // mov [rdi+0x240], eax
    "    .byte 0xB8, 0x37, 0x13, 0xA5, 0x5A\n"              // mov eax, 0x5AA51337
    // 17-byte patch slot at offset +21 (0x15):
    //   origBytes: harmless 17-byte sequence leaving lockedHpPercent unchanged
    //   patchBytes (exact SPEC.md CombatEntity::RefreshLockHp payload):
    //     F6 47 70 01                 test byte ptr [rdi+0x70], 1
    //     74 0B                       je +11 (skip to post-patch anchor)
    //     C7 87 40 02 00 00 00 00 80 3F  mov dword ptr [rdi+0x240], 1.0f
    //     90                          nop
    "    .byte 0x48, 0x89, 0xF8\n"                          // mov rax, rdi
    "    .byte 0x48, 0x83, 0xC0, 0x00\n"                    // add rax, 0
    "    .byte 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00\n"  // 8-byte nop
    "    .byte 0x66, 0x90\n"                                // 2-byte nop
    // Post-patch anchor & epilogue
    "    .byte 0xB8, 0x42, 0x24, 0xB6, 0x6B\n"              // mov eax, 0x6BB62442
    "    .byte 0x5F\n"                                      // pop rdi
    "    .byte 0xC3\n"                                      // ret

    ".p2align 4\n"
    ".globl MockDuplicateRoutineA\n"
    "MockDuplicateRoutineA:\n"
    "    .byte 0xB8, 0x17, 0x9E, 0x3C, 0x5A\n"              // mov eax, 0x5A3C9E17
    "    .byte 0x35, 0x5A, 0x3C, 0x9E, 0x17\n"              // xor eax, 0x179E3C5A
    "    .byte 0x90, 0x90, 0x90\n"                          // nop x3
    "    .byte 0xB9, 0x28, 0x8F, 0x4D, 0x6B\n"              // mov ecx, 0x6B4D8F28
    "    .byte 0x81, 0xF1, 0x6B, 0x4D, 0x8F, 0x28\n"        // xor ecx, 0x288F4D6B
    "    .byte 0xB8, 0x11, 0x11, 0x11, 0x11\n"              // mov eax, 0x11111111
    "    .byte 0xC3\n"                                      // ret

    ".p2align 4\n"
    ".globl MockDuplicateRoutineB\n"
    "MockDuplicateRoutineB:\n"
    "    .byte 0xB8, 0x17, 0x9E, 0x3C, 0x5A\n"              // mov eax, 0x5A3C9E17
    "    .byte 0x35, 0x5A, 0x3C, 0x9E, 0x17\n"              // xor eax, 0x179E3C5A
    "    .byte 0x90, 0x90, 0x90\n"                          // nop x3
    "    .byte 0xB9, 0x28, 0x8F, 0x4D, 0x6B\n"              // mov ecx, 0x6B4D8F28
    "    .byte 0x81, 0xF1, 0x6B, 0x4D, 0x8F, 0x28\n"        // xor ecx, 0x288F4D6B
    "    .byte 0xB8, 0x22, 0x22, 0x22, 0x22\n"              // mov eax, 0x22222222
    "    .byte 0xC3\n"                                      // ret

    // Pad past 1 MiB (0x100000) so MockChunkBoundaryRoutine straddles the 1 MiB chunk boundary
    // (as well as 256 KiB / 512 KiB boundaries) inside the il2cpp PE section.
    ".org 0xFFFF0\n"
    ".globl MockChunkBoundaryRoutine\n"
    "MockChunkBoundaryRoutine:\n"
    "    .byte 0xB8, 0xCA, 0xFE, 0xBA, 0xBE\n"              // mov eax, 0xBEBAFECA
    "    .byte 0xB9, 0xDE, 0xAD, 0xBE, 0xEF\n"              // mov ecx, 0xEFBEADDE
    "    .byte 0x0F, 0x1F, 0x44, 0x00, 0x00\n"              // 5-byte nop (bytes 10..14)
    "    .byte 0x90, 0x90, 0x90, 0x90\n"                    // crosses 0x100000
    "    .byte 0xBA, 0x12, 0x34, 0x56, 0x78\n"              // mov edx, 0x78563412
    "    .byte 0x31, 0xC0\n"                                // xor eax, eax
    "    .byte 0xC3\n"                                      // ret
    ".text\n"
);

namespace {

void ApplyDamageTick(MockCombatEntity* entity, float damagePerTick) {
    if (!entity) {
        return;
    }

    MockRefreshLockHp(entity);

    if (entity->lockedHpPercent > 0.0f) {
        const float lockHp = std::max(1.0f, entity->hpMax * entity->lockedHpPercent);
        float actualDamage = damagePerTick;
        if (entity->hp - actualDamage < lockHp) {
            actualDamage = std::max(0.0f, entity->hp - lockHp);
        }
        entity->hp -= actualDamage;
    } else {
        entity->hp = std::max(0.0f, entity->hp - damagePerTick);
    }
}

}  // namespace

extern "C" {

__declspec(dllexport) void MockTickCombat(MockCombatEntity* player,
                                          MockCombatEntity* transformedPlayer,
                                          MockCombatEntity* enemy,
                                          MockCombatEntity* pet,
                                          float damagePerTick) {
    ApplyDamageTick(player, damagePerTick);
    ApplyDamageTick(transformedPlayer, damagePerTick);
    ApplyDamageTick(enemy, damagePerTick);
    ApplyDamageTick(pet, damagePerTick);
}

__declspec(dllexport) uint32_t MockTouchIl2cppRoutines() {
    return MockDuplicateRoutineA() ^ MockDuplicateRoutineB() ^ MockChunkBoundaryRoutine();
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        volatile uint32_t keep = MockTouchIl2cppRoutines();
        (void)keep;
    }
    return TRUE;
}
