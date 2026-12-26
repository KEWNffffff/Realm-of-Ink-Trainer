#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "../src/core/aob_scanner.h"
#include "../src/core/process_patcher.h"
#include "../src/core/roi_patches.h"
#include "../src/core/settings.h"

namespace {

namespace fs = std::filesystem;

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

constexpr uint64_t kMockMagic = 0x524F494D4F434B31ULL;

int g_failures = 0;

#define CHECK(cond, msg)                                                                  \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " (" << #cond << ") " \
                      << (msg) << "\n";                                                   \
            ++g_failures;                                                                 \
            return false;                                                                 \
        }                                                                                 \
    } while (0)

roi::PatchSpec MakeSpec(const std::string& id,
                        const std::wstring& moduleName,
                        const std::string& sectionName,
                        const std::string& pattern,
                        size_t patchOffset,
                        std::vector<uint8_t> origBytes,
                        std::vector<uint8_t> patchBytes) {
    roi::PatchSpec spec;
    spec.id = id;
    spec.moduleName = moduleName;
    spec.sectionName = sectionName;
    spec.aobPattern = pattern;
    spec.patchOffsetInAob = patchOffset;
    spec.origBytes = std::move(origBytes);
    spec.patchBytes = std::move(patchBytes);
    return spec;
}

std::vector<roi::PatchSpec> CreateMockLockHpSpecs() {
    // Matches MockRefreshLockHp inside mock_game_dll.dll's "il2cpp" section and applies the exact
    // 17-byte SPEC.md RefreshLockHp payload.
    return {
        MakeSpec(
            "mock_player_lock_hp_refresh",
            L"mock_game_dll.dll",
            "il2cpp",
            "57 48 89 CF 8B 87 4C 02 00 00 89 87 40 02 00 00 B8 37 13 A5 5A "
            "?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? "
            "B8 42 24 B6 6B 5F C3",
            21,
            {0x48, 0x89, 0xF8, 0x48, 0x83, 0xC0, 0x00, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x90},
            {0xF6, 0x47, 0x70, 0x01, 0x74, 0x0B, 0xC7, 0x87, 0x40, 0x02, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3F, 0x90}),
    };
}

roi::PatchSpec CreateMockChunkBoundarySpec() {
    return MakeSpec(
        "mock_chunk_boundary",
        L"mock_game_dll.dll",
        "il2cpp",
        "B8 CA FE BA BE B9 DE AD BE EF 0F 1F 44 00 00 90 90 90 90 BA 12 34 56 78 31 C0 C3",
        15,
        {0x90, 0x90, 0x90, 0x90},
        {0x90, 0x90, 0x90, 0x90});
}

roi::PatchSpec CreateMockDuplicateSpec() {
    return MakeSpec(
        "mock_duplicate",
        L"mock_game_dll.dll",
        "il2cpp",
        "B8 17 9E 3C 5A 35 5A 3C 9E 17 90 90 90 B9 28 8F 4D 6B 81 F1 6B 4D 8F 28",
        10,
        {0x90, 0x90, 0x90},
        {0xCC, 0xCC, 0xCC});
}

roi::PatchSpec CreateMockNonExistentSpec() {
    return MakeSpec(
        "mock_missing",
        L"mock_game_dll.dll",
        "il2cpp",
        "48 8B DE AD BE EF 48 89 CA FE BA BE ?? ?? ?? 41 BB 11 22 33 44",
        12,
        {0x90, 0x90, 0x90},
        {0xCC, 0xCC, 0xCC});
}

roi::PatchSpec CreateMockMissingSectionSpec() {
    return MakeSpec(
        "mock_missing_section",
        L"mock_game_dll.dll",
        ".missing",
        "57 48 89 CF 8B 87 4C 02 00 00",
        0,
        {0x57},
        {0x90});
}

fs::path GetExeDir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(std::wstring(buf, len)).parent_path();
}

fs::path FindGameAssemblyPath() {
    const fs::path exeDir = GetExeDir();
    std::vector<fs::path> candidates = {
        exeDir / L".." / L".." / L"GameAssembly.dll",
        exeDir / L".." / L"GameAssembly.dll",
        fs::current_path() / L"GameAssembly.dll",
        fs::current_path() / L".." / L"GameAssembly.dll",
        fs::path(L"E:\\SteamLibrary\\steamapps\\common\\Realm of Ink\\GameAssembly.dll"),
    };
    for (const auto& p : candidates) {
        std::error_code ec;
        fs::path norm = fs::weakly_canonical(p, ec);
        if (!ec && fs::is_regular_file(norm, ec)) {
            return norm;
        }
    }
    return {};
}

class MockChildProcess {
public:
    MockChildProcess() = default;
    ~MockChildProcess() { Stop(); }

    MockChildProcess(const MockChildProcess&) = delete;
    MockChildProcess& operator=(const MockChildProcess&) = delete;

    bool Start(const fs::path& sourceExePath,
               const fs::path& dllPath,
               int seqId,
               DWORD delayDllMs = 0) {
        std::error_code ec;
        fs::path tempDir = fs::temp_directory_path(ec);
        if (ec) {
            return false;
        }

        std::wostringstream nameStream;
        nameStream << L"roi_mock_" << GetCurrentProcessId() << L"_" << seqId << L".exe";
        exeName_ = nameStream.str();
        tempExePath_ = tempDir / exeName_;

        if (!fs::copy_file(sourceExePath, tempExePath_, fs::copy_options::overwrite_existing, ec)) {
            return false;
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE hReadPipe = nullptr;
        HANDLE hWritePipe = nullptr;
        if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
            return false;
        }
        SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = hWritePipe;
        si.hStdError = hWritePipe;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

        std::wostringstream cmdStream;
        cmdStream << L"\"" << tempExePath_.wstring() << L"\""
                  << L" --dll-path \"" << dllPath.wstring() << L"\"";
        if (delayDllMs > 0) {
            cmdStream << L" --delay-dll-ms " << delayDllMs;
        }
        std::wstring cmdLine = cmdStream.str();

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(tempExePath_.c_str(),
                                 cmdLine.data(),
                                 nullptr,
                                 nullptr,
                                 TRUE,
                                 CREATE_NO_WINDOW,
                                 nullptr,
                                 nullptr,
                                 &si,
                                 &pi);
        CloseHandle(hWritePipe);
        if (!ok) {
            CloseHandle(hReadPipe);
            return false;
        }

        hProcess_ = pi.hProcess;
        hThread_ = pi.hThread;
        pid_ = pi.dwProcessId;

        std::string lineBuf;
        const DWORD startTick = GetTickCount();
        bool ready = false;
        while (GetTickCount() - startTick < 5000) {
            DWORD avail = 0;
            if (PeekNamedPipe(hReadPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                char ch[256] = {};
                DWORD readBytes = 0;
                if (ReadFile(hReadPipe, ch, sizeof(ch) - 1, &readBytes, nullptr) && readBytes > 0) {
                    lineBuf.append(ch, readBytes);
                    if (lineBuf.find("READY ") != std::string::npos) {
                        ready = true;
                        break;
                    }
                }
            } else {
                if (WaitForSingleObject(hProcess_, 10) == WAIT_OBJECT_0) {
                    break;
                }
            }
        }
        CloseHandle(hReadPipe);
        if (!ready) {
            Stop();
            return false;
        }

        wchar_t shmName[128] = {};
        wchar_t exitEventName[128] = {};
        std::swprintf(shmName, 128, L"Local\\ROI_MockTarget_Shm_%lu", pid_);
        std::swprintf(exitEventName, 128, L"Local\\ROI_MockTarget_Exit_%lu", pid_);

        hMap_ = OpenFileMappingW(FILE_MAP_READ, FALSE, shmName);
        if (!hMap_) {
            Stop();
            return false;
        }
        shm_ = static_cast<const MockTargetSharedState*>(
            MapViewOfFile(hMap_, FILE_MAP_READ, 0, 0, sizeof(MockTargetSharedState)));
        if (!shm_ || shm_->magic != kMockMagic) {
            Stop();
            return false;
        }

        hExitEvent_ = OpenEventW(EVENT_MODIFY_STATE, FALSE, exitEventName);
        return hExitEvent_ != nullptr;
    }

    void TerminateImmediately() {
        if (hProcess_) {
            TerminateProcess(hProcess_, 0xDEAD);
            WaitForSingleObject(hProcess_, 3000);
        }
    }

    void Stop() {
        if (hExitEvent_) {
            SetEvent(hExitEvent_);
            CloseHandle(hExitEvent_);
            hExitEvent_ = nullptr;
        }
        if (shm_) {
            UnmapViewOfFile(shm_);
            shm_ = nullptr;
        }
        if (hMap_) {
            CloseHandle(hMap_);
            hMap_ = nullptr;
        }
        if (hProcess_) {
            if (WaitForSingleObject(hProcess_, 1500) != WAIT_OBJECT_0) {
                TerminateProcess(hProcess_, 1);
                WaitForSingleObject(hProcess_, 2000);
            }
            CloseHandle(hProcess_);
            hProcess_ = nullptr;
        }
        if (hThread_) {
            CloseHandle(hThread_);
            hThread_ = nullptr;
        }
        if (!tempExePath_.empty()) {
            std::error_code ec;
            fs::remove(tempExePath_, ec);
            tempExePath_.clear();
        }
    }

    const std::wstring& ExeName() const { return exeName_; }
    DWORD Pid() const { return pid_; }
    HANDLE ProcessHandle() const { return hProcess_; }
    const MockTargetSharedState* Shm() const { return shm_; }

    bool WaitForDllLoaded(DWORD timeoutMs = 5000) const {
        if (!shm_) {
            return false;
        }
        const DWORD startMs = GetTickCount();
        while (GetTickCount() - startMs < timeoutMs) {
            if (shm_->dllLoaded != 0) {
                return true;
            }
            Sleep(10);
        }
        return false;
    }

    bool WaitForHeartbeats(uint64_t minTicks, DWORD timeoutMs = 3000) const {
        if (!shm_) {
            return false;
        }
        const uint64_t startHb = shm_->heartbeat;
        const DWORD startMs = GetTickCount();
        while (GetTickCount() - startMs < timeoutMs) {
            if (shm_->heartbeat >= startHb + minTicks) {
                return true;
            }
            Sleep(10);
        }
        return false;
    }

private:
    std::wstring exeName_;
    fs::path tempExePath_;
    HANDLE hProcess_ = nullptr;
    HANDLE hThread_ = nullptr;
    DWORD pid_ = 0;
    HANDLE hMap_ = nullptr;
    const MockTargetSharedState* shm_ = nullptr;
    HANDLE hExitEvent_ = nullptr;
};

bool TestAobParseAndScanBuffer() {
    std::cout << "[TEST] TestAobParseAndScanBuffer...\n";
    roi::AobPattern pat;

    CHECK(roi::AobPattern::Parse("  f3 0F ? ??\t58\nc6  ", pat), "valid pattern parse");
    CHECK(pat.bytes.size() == 6 && pat.mask.size() == 6, "parsed length == 6");
    CHECK(pat.bytes[0] == 0xF3 && pat.mask[0], "byte 0 exact");
    CHECK(pat.bytes[1] == 0x0F && pat.mask[1], "byte 1 exact");
    CHECK(!pat.mask[2] && !pat.mask[3], "wildcards masked false");
    CHECK(pat.bytes[4] == 0x58 && pat.mask[4], "byte 4 exact");
    CHECK(pat.bytes[5] == 0xC6 && pat.mask[5], "byte 5 exact");

    CHECK(!roi::AobPattern::Parse("", pat), "empty rejected");
    CHECK(!roi::AobPattern::Parse("   \t\n ", pat), "whitespace rejected");
    if (roi::AobPattern::Parse("?? ? ??", pat)) {
        const uint8_t sample[5] = {1, 2, 3, 4, 5};
        auto resAllWild = roi::ScanBuffer(sample, sizeof(sample), 0x1000, pat);
        CHECK(!resAllWild.uniqueOk && resAllWild.matchCount == 3,
              "all-wildcard cannot be unique on multi-byte buffer");
    }
    CHECK(!roi::AobPattern::Parse("F3 0", pat), "1-char token rejected");
    CHECK(!roi::AobPattern::Parse("F3 0F1", pat), "3-char token rejected");
    CHECK(!roi::AobPattern::Parse("F3 ZZ", pat), "non-hex rejected");
    CHECK(!roi::AobPattern::Parse("F3 1G", pat), "non-hex second nibble rejected");

    const std::vector<uint8_t> buf = {0xAA, 0xAA, 0xAA, 0x11, 0x22, 0x33, 0x44, 0x99, 0x11, 0xFF, 0x33};
    const uintptr_t base = 0x1804C8000ULL;

    CHECK(roi::AobPattern::Parse("DE AD BE EF", pat), "parse missing");
    auto res0 = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!res0.uniqueOk && res0.matchCount == 0, "0 matches");

    CHECK(roi::AobPattern::Parse("11 22 33 44", pat), "parse exact");
    auto res1 = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(res1.uniqueOk && res1.matchCount == 1 && res1.address == base + 3, "1 exact match");

    CHECK(roi::AobPattern::Parse("11 ?? 33", pat), "parse wildcard 2 matches");
    auto res2 = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!res2.uniqueOk && res2.matchCount == 2, "2 wildcard matches");

    CHECK(roi::AobPattern::Parse("AA AA", pat), "parse overlap");
    auto resOverlap = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!resOverlap.uniqueOk && resOverlap.matchCount == 2, "overlapping matches counted");

    CHECK(roi::AobPattern::Parse("FF 33", pat), "parse tail");
    auto resTail = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(resTail.uniqueOk && resTail.matchCount == 1 && resTail.address == base + buf.size() - 2,
          "tail boundary match");

    CHECK(roi::AobPattern::Parse("AA AA AA AA AA AA AA AA AA AA AA AA", pat), "parse longer");
    auto resShort = roi::ScanBuffer(buf.data(), buf.size(), base, pat);
    CHECK(!resShort.uniqueOk && resShort.matchCount == 0, "short buffer returns 0");

    // Chunk-boundary simulation: split a 128 KiB buffer into 64 KiB chunks with overlap >= patLen - 1
    std::vector<uint8_t> bigBuf(128 * 1024, 0xCC);
    const std::vector<uint8_t> marker = {0xF6, 0x47, 0x70, 0x01, 0x74, 0x0B, 0xC7, 0x87};
    const size_t straddleOffset = 64 * 1024 - 4;
    std::memcpy(bigBuf.data() + straddleOffset, marker.data(), marker.size());
    CHECK(roi::AobPattern::Parse("F6 47 70 01 ?? 0B C7 87", pat), "parse straddle pattern");
    auto resWhole = roi::ScanBuffer(bigBuf.data(), bigBuf.size(), base, pat);
    CHECK(resWhole.uniqueOk && resWhole.matchCount == 1 && resWhole.address == base + straddleOffset,
          "ScanBuffer finds straddling pattern");

    std::cout << "[PASS] TestAobParseAndScanBuffer\n";
    return true;
}

bool TestGameAssemblyDiskIl2cppSectionReadOnly() {
    std::cout << "[TEST] TestGameAssemblyDiskIl2cppSectionReadOnly...\n";
    const fs::path gameAsmPath = FindGameAssemblyPath();
    CHECK(!gameAsmPath.empty(), "Locate GameAssembly.dll on disk");

    std::ifstream file(gameAsmPath, std::ios::binary | std::ios::ate);
    CHECK(file.is_open(), "Open GameAssembly.dll read-only");
    const std::streamsize fileSize = file.tellg();
    CHECK(fileSize > 0x100000, "GameAssembly.dll non-empty");
    file.seekg(0, std::ios::beg);

    std::vector<uint8_t> pe(static_cast<size_t>(fileSize));
    CHECK(file.read(reinterpret_cast<char*>(pe.data()), fileSize).good(), "Read GameAssembly.dll");

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    CHECK(dos->e_magic == IMAGE_DOS_SIGNATURE, "Valid DOS header");
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(pe.data() + dos->e_lfanew);
    CHECK(nt->Signature == IMAGE_NT_SIGNATURE, "Valid NT header");
    CHECK(nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC, "Valid PE32+");

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const IMAGE_SECTION_HEADER* il2cppSec = nullptr;
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        char secName[9] = {};
        std::memcpy(secName, sec[i].Name, 8);
        if (std::strcmp(secName, "il2cpp") == 0) {
            il2cppSec = &sec[i];
            break;
        }
    }
    CHECK(il2cppSec != nullptr, "Found il2cpp PE section");
    CHECK((il2cppSec->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0, "il2cpp section is executable");

    const size_t scanSize = std::min(il2cppSec->Misc.VirtualSize, il2cppSec->SizeOfRawData);
    CHECK(il2cppSec->PointerToRawData + scanSize <= pe.size(), "il2cpp bounds valid");

    std::vector<uint8_t> il2cppCopy(pe.begin() + il2cppSec->PointerToRawData,
                                    pe.begin() + il2cppSec->PointerToRawData + scanSize);

    const auto specs = roi::CreateRoiLockHpPatchSpecs();
    CHECK(specs.size() == 1, "Single production Lock HP spec");
    const auto& spec = specs[0];
    CHECK(spec.id == "player_lock_hp_refresh", "Expected patch ID");
    CHECK(spec.moduleName == L"GameAssembly.dll", "Target module is GameAssembly.dll");
    CHECK(spec.sectionName == "il2cpp", "Target section is il2cpp");
    CHECK(spec.patchOffsetInAob == 34, "patchOffsetInAob == 34");
    CHECK(spec.origBytes.size() == 17 && spec.patchBytes.size() == 17, "17-byte patch payload");

    roi::AobPattern pat;
    CHECK(roi::AobPattern::Parse(spec.aobPattern, pat), "Parse production AOB");

    const auto resPre = roi::ScanBuffer(il2cppCopy.data(), il2cppCopy.size(), il2cppSec->VirtualAddress, pat);
    CHECK(resPre.uniqueOk && resPre.matchCount == 1, "Production AOB unique match == 1 in il2cpp");
    CHECK(resPre.address == 0x00B0E1AAULL, "Exact AOB match RVA == 0x00B0E1AA");

    const size_t patchOffInSection =
        static_cast<size_t>(resPre.address - il2cppSec->VirtualAddress) + spec.patchOffsetInAob;
    CHECK(resPre.address + spec.patchOffsetInAob == 0x00B0E1CCULL, "Exact patch RVA == 0x00B0E1CC");
    CHECK(patchOffInSection + spec.origBytes.size() <= il2cppCopy.size(), "Patch offset inside il2cpp");
    CHECK(std::memcmp(il2cppCopy.data() + patchOffInSection,
                      spec.origBytes.data(),
                      spec.origBytes.size()) == 0,
          "origBytes match at RVA 0x00B0E1CC");

    // Apply simulated patch bytes in-memory only and verify post-patch AOB uniqueness
    std::memcpy(il2cppCopy.data() + patchOffInSection, spec.patchBytes.data(), spec.patchBytes.size());
    const auto resPost = roi::ScanBuffer(il2cppCopy.data(), il2cppCopy.size(), il2cppSec->VirtualAddress, pat);
    CHECK(resPost.uniqueOk && resPost.matchCount == 1, "Post-patch AOB remains unique == 1");
    CHECK(resPost.address == 0x00B0E1AAULL, "Post-patch RVA unchanged");

    std::cout << "[PASS] TestGameAssemblyDiskIl2cppSectionReadOnly\n";
    return true;
}

bool VerifyRemoteSectionProtection(HANDLE hProcess,
                                   uintptr_t moduleBase,
                                   const roi::PatchSpec& spec,
                                   DWORD expectedProtect) {
    roi::AobPattern pat;
    if (!roi::AobPattern::Parse(spec.aobPattern, pat)) {
        return false;
    }
    DWORD win32Err = 0;
    auto res = roi::ScanRemoteSectionEx(hProcess, moduleBase, spec.sectionName.c_str(), pat, &win32Err);
    if (!res.uniqueOk || res.matchCount != 1) {
        return false;
    }
    MEMORY_BASIC_INFORMATION mbi{};
    const uintptr_t patchAddr = res.address + spec.patchOffsetInAob;
    if (VirtualQueryEx(hProcess, reinterpret_cast<LPCVOID>(patchAddr), &mbi, sizeof(mbi)) == 0) {
        return false;
    }
    if (mbi.Protect != expectedProtect) {
        std::cerr << "[FAIL] Unexpected page protect 0x" << std::hex << mbi.Protect
                  << " expected 0x" << expectedProtect << std::dec << "\n";
        return false;
    }
    return true;
}

bool TestDelayedDllLoad(const fs::path& mockExe, const fs::path& mockDll) {
    std::cout << "[TEST] TestDelayedDllLoad...\n";
    MockChildProcess child;
    CHECK(child.Start(mockExe, mockDll, 1, 350), "Start mock_target with 350ms delayed DLL load");

    const auto specs = CreateMockLockHpSpecs();
    roi::ProcessPatcher patcher(child.ExeName(), specs);

    // While mock_game_dll.dll is not loaded yet, RefreshAndPoll() must stay Detached (not ErrorAobMismatch).
    CHECK(child.Shm()->dllLoaded == 0, "DLL not loaded yet at start");
    auto stBefore = patcher.RefreshAndPoll();
    CHECK(stBefore.state == roi::AttachState::Detached,
          "RefreshAndPoll stays Detached while target DLL is not yet loaded");
    CHECK(!stBefore.isPatched, "Not patched before DLL load");

    // Wait for delayed DLL load, then poll again -> must cleanly transition to AttachedReady.
    CHECK(child.WaitForDllLoaded(5000), "Wait for delayed mock_game_dll.dll load");
    auto stAfter = patcher.RefreshAndPoll();
    CHECK(stAfter.state == roi::AttachState::AttachedReady,
          "Transitions cleanly to AttachedReady once GameAssembly/mock DLL loads");
    CHECK(stAfter.pid == child.Pid(), "Matched child PID");
    CHECK(stAfter.moduleBase != 0, "Resolved mock_game_dll.dll moduleBase");
    CHECK(!stAfter.isPatched, "Initially unpatched");

    // Also verify remote ScanRemoteSectionEx handles the 1 MiB chunk boundary inside mock_game_dll.dll il2cpp
    roi::AobPattern boundaryPat;
    const auto boundarySpec = CreateMockChunkBoundarySpec();
    CHECK(roi::AobPattern::Parse(boundarySpec.aobPattern, boundaryPat), "Parse chunk boundary pattern");
    DWORD win32Err = 0;
    auto boundaryRes = roi::ScanRemoteSectionEx(
        child.ProcessHandle(), stAfter.moduleBase, "il2cpp", boundaryPat, &win32Err);
    CHECK(boundaryRes.uniqueOk && boundaryRes.matchCount == 1,
          "ScanRemoteSectionEx finds pattern straddling 1 MiB chunk boundary in il2cpp");

    std::cout << "[PASS] TestDelayedDllLoad\n";
    return true;
}

bool TestCrossProcessSelectivityAndLifecycle(const fs::path& mockExe, const fs::path& mockDll) {
    std::cout << "[TEST] TestCrossProcessSelectivityAndLifecycle...\n";
    MockChildProcess child;
    CHECK(child.Start(mockExe, mockDll, 2, 0), "Start mock_target with mock_game_dll.dll");

    // 1. Pre-patch: Player (0x1), Transformed Player (0x5), Enemy (0x2), and Pet (0x4) all lose HP
    CHECK(child.WaitForHeartbeats(3), "Initial heartbeats before patch");
    const float p0 = child.Shm()->playerHp;
    const float tp0 = child.Shm()->transformedPlayerHp;
    const float e0 = child.Shm()->enemyHp;
    const float pet0 = child.Shm()->petHp;
    CHECK(child.WaitForHeartbeats(6), "Wait 6 heartbeats pre-patch");
    CHECK(child.Shm()->playerHp < p0, "Player HP decreases pre-patch");
    CHECK(child.Shm()->transformedPlayerHp < tp0, "Transformed Player HP decreases pre-patch");
    CHECK(child.Shm()->enemyHp < e0, "Enemy HP decreases pre-patch");
    CHECK(child.Shm()->petHp < pet0, "Pet HP decreases pre-patch");

    const auto specs = CreateMockLockHpSpecs();
    {
        roi::ProcessPatcher patcher1(child.ExeName(), specs);
        auto st = patcher1.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::AttachedReady, "patcher1 AttachedReady");
        CHECK(st.pid == child.Pid(), "patcher1 matched child PID");
        CHECK(st.moduleBase != 0, "patcher1 resolved mock_game_dll.dll moduleBase");
        CHECK(!st.isPatched, "patcher1 initially unpatched");

        CHECK(VerifyRemoteSectionProtection(child.ProcessHandle(), st.moduleBase, specs[0], PAGE_EXECUTE_READ),
              "il2cpp protection is PAGE_EXECUTE_READ before patch");

        std::string err;
        CHECK(patcher1.EnablePatches(err), "EnablePatches succeeds");
        CHECK(patcher1.GetStatus().isPatched, "isPatched == true after EnablePatches");

        CHECK(VerifyRemoteSectionProtection(child.ProcessHandle(), st.moduleBase, specs[0], PAGE_EXECUTE_READ),
              "il2cpp protection restored to PAGE_EXECUTE_READ after patch");

        // Sync past any in-flight tick, then verify selectivity:
        // Player (0x1) & Transformed Player (0x5) stay locked; Enemy (0x2) & Pet (0x4) keep losing HP!
        CHECK(child.WaitForHeartbeats(2), "Sync heartbeat post-patch");
        const float pLocked = child.Shm()->playerHp;
        const float tpLocked = child.Shm()->transformedPlayerHp;
        const float eStart = child.Shm()->enemyHp;
        const float petStart = child.Shm()->petHp;

        CHECK(child.WaitForHeartbeats(10), "Run 10+ combat ticks while patched");
        CHECK(child.Shm()->playerHp == pLocked, "Player (0x1) HP locked");
        CHECK(child.Shm()->transformedPlayerHp == tpLocked, "Transformed Player (0x5) HP locked");
        CHECK(child.Shm()->enemyHp < eStart, "Enemy (0x2) HP continues decreasing while Player locked");
        CHECK(child.Shm()->petHp < petStart, "Normal Pet (0x4) HP continues decreasing while Player locked");

        // Idempotent EnablePatches
        CHECK(patcher1.EnablePatches(err), "Idempotent EnablePatches succeeds");
        CHECK(patcher1.GetStatus().isPatched, "Still patched after idempotent call");
        const float eMid = child.Shm()->enemyHp;
        CHECK(child.WaitForHeartbeats(5), "Heartbeat continues after idempotent EnablePatches");
        CHECK(child.Shm()->playerHp == pLocked && child.Shm()->transformedPlayerHp == tpLocked,
              "Player & Transformed Player remain locked");
        CHECK(child.Shm()->enemyHp < eMid, "Enemy still loses HP");

        // Reconnect state sync: second ProcessPatcher attaches to already-patched target
        {
            roi::ProcessPatcher patcher2(child.ExeName(), specs);
            auto st2 = patcher2.RefreshAndPoll();
            CHECK(st2.state == roi::AttachState::AttachedReady, "patcher2 AttachedReady");
            CHECK(st2.pid == child.Pid(), "patcher2 matched child PID");
            CHECK(st2.isPatched, "patcher2 synced isPatched == true from patched target");

            CHECK(patcher2.DisablePatches(err), "patcher2 DisablePatches succeeds");
            CHECK(!patcher2.GetStatus().isPatched, "patcher2 isPatched == false after disable");
            CHECK(VerifyRemoteSectionProtection(child.ProcessHandle(), st2.moduleBase, specs[0], PAGE_EXECUTE_READ),
                  "il2cpp protection remains PAGE_EXECUTE_READ after disable");
        }

        // Verify all entities resume losing HP after DisablePatches
        CHECK(child.WaitForHeartbeats(2), "Sync heartbeat post-disable");
        const float pResumed = child.Shm()->playerHp;
        const float tpResumed = child.Shm()->transformedPlayerHp;
        const float eResumed = child.Shm()->enemyHp;
        CHECK(child.WaitForHeartbeats(8), "Wait heartbeats after DisablePatches");
        CHECK(child.Shm()->playerHp < pResumed, "Player HP resumed decreasing after DisablePatches");
        CHECK(child.Shm()->transformedPlayerHp < tpResumed, "Transformed Player HP resumed decreasing");
        CHECK(child.Shm()->enemyHp < eResumed, "Enemy HP continues decreasing");
    }

    // 2. RAII ~ProcessPatcher() auto-restores patches on scope exit
    {
        roi::ProcessPatcher patcherRaii(child.ExeName(), specs);
        auto st = patcherRaii.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::AttachedReady && !st.isPatched, "RAII patcher ready");
        std::string err;
        CHECK(patcherRaii.EnablePatches(err), "RAII patcher enables patches");
        CHECK(child.WaitForHeartbeats(2), "Sync RAII heartbeat");
        const float pLocked = child.Shm()->playerHp;
        CHECK(child.WaitForHeartbeats(6), "Wait in RAII scope");
        CHECK(child.Shm()->playerHp == pLocked, "Player HP locked inside RAII scope");
    }
    {
        roi::ProcessPatcher verifyPatcher(child.ExeName(), specs);
        auto st = verifyPatcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::AttachedReady && !st.isPatched,
              "Target restored to unpatched after ~ProcessPatcher()");
        const float pStart = child.Shm()->playerHp;
        CHECK(child.WaitForHeartbeats(6), "Wait after RAII destructor");
        CHECK(child.Shm()->playerHp < pStart, "Player HP resumed decreasing after ~ProcessPatcher()");
    }

    std::cout << "[PASS] TestCrossProcessSelectivityAndLifecycle\n";
    return true;
}

bool TestNegativeInvariants(const fs::path& mockExe, const fs::path& mockDll) {
    std::cout << "[TEST] TestNegativeInvariants...\n";
    MockChildProcess child;
    CHECK(child.Start(mockExe, mockDll, 3, 0), "Start mock_target for negative tests");

    // 1. 0-match AOB -> ErrorAobMismatch, refuses write, latched per PID
    {
        std::vector<roi::PatchSpec> badSpecs = {
            CreateMockLockHpSpecs()[0],
            CreateMockNonExistentSpec(),
        };
        roi::ProcessPatcher patcher(child.ExeName(), badSpecs);
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::ErrorAobMismatch, "0-match returns ErrorAobMismatch");
        CHECK(!st.isPatched, "Not patched on 0-match");

        // Latched per PID on repeat poll
        auto stRepeat = patcher.RefreshAndPoll();
        CHECK(stRepeat.state == roi::AttachState::ErrorAobMismatch, "ErrorAobMismatch latched per PID");

        std::string err;
        CHECK(!patcher.EnablePatches(err), "EnablePatches refuses on ErrorAobMismatch");
        const float pStart = child.Shm()->playerHp;
        CHECK(child.WaitForHeartbeats(5), "Wait heartbeats");
        CHECK(child.Shm()->playerHp < pStart, "Player HP untouched when EnablePatches refused");
    }

    // 2. 2+-match duplicate AOB -> ErrorAobMismatch and refuses write
    {
        roi::ProcessPatcher patcher(child.ExeName(), {CreateMockDuplicateSpec()});
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::ErrorAobMismatch, "2+-match returns ErrorAobMismatch");

        std::string err;
        CHECK(!patcher.EnablePatches(err), "EnablePatches refuses on 2+-match");
    }

    // 3. Missing section name -> ErrorAobMismatch and refuses write
    {
        roi::ProcessPatcher patcher(child.ExeName(), {CreateMockMissingSectionSpec()});
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::ErrorAobMismatch, "Missing PE section returns ErrorAobMismatch");

        std::string err;
        CHECK(!patcher.EnablePatches(err), "EnablePatches refuses on missing section");
    }

    std::cout << "[PASS] TestNegativeInvariants\n";
    return true;
}

bool TestEarlyTerminationRecovery(const fs::path& mockExe, const fs::path& mockDll) {
    std::cout << "[TEST] TestEarlyTerminationRecovery...\n";

    // Case A: Terminate while patched, then call RefreshAndPoll()
    {
        MockChildProcess child;
        CHECK(child.Start(mockExe, mockDll, 4, 0), "Start mock_target for early term A");
        roi::ProcessPatcher patcher(child.ExeName(), CreateMockLockHpSpecs());
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::AttachedReady, "Attached before termination A");

        std::string err;
        CHECK(patcher.EnablePatches(err), "EnablePatches before termination A");
        child.TerminateImmediately();

        st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::Detached, "RefreshAndPoll returns Detached after exit");
        CHECK(st.pid == 0 && !st.isPatched, "State reset after exit");
        CHECK(patcher.DisablePatches(err), "DisablePatches safe when already Detached");
    }

    // Case B: Terminate while patched, then call DisablePatches() directly without polling first
    {
        MockChildProcess child;
        CHECK(child.Start(mockExe, mockDll, 5, 0), "Start mock_target for early term B");
        roi::ProcessPatcher patcher(child.ExeName(), CreateMockLockHpSpecs());
        auto st = patcher.RefreshAndPoll();
        CHECK(st.state == roi::AttachState::AttachedReady, "Attached before termination B");

        std::string err;
        CHECK(patcher.EnablePatches(err), "EnablePatches before termination B");
        child.TerminateImmediately();

        CHECK(patcher.DisablePatches(err), "DisablePatches succeeds safely after process exit");
        st = patcher.GetStatus();
        CHECK(st.state == roi::AttachState::Detached && !st.isPatched && st.pid == 0,
              "GetStatus is Detached and unpatched after DisablePatches on exited process");
    }

    std::cout << "[PASS] TestEarlyTerminationRecovery\n";
    return true;
}

bool TestLanguageSettingsPersistence() {
    std::cout << "[TEST] TestLanguageSettingsPersistence...\n";

    std::wostringstream keyStream;
    keyStream << L"Software\\RealmOfInk_LockHP_Trainer_Test_" << GetCurrentProcessId();
    const std::wstring testSubKey = keyStream.str();

    struct RegCleanup {
        std::wstring subKey;
        ~RegCleanup() { RegDeleteTreeW(HKEY_CURRENT_USER, subKey.c_str()); }
    } cleanup{testSubKey};

    RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey.c_str());

    CHECK(roi::LoadLanguagePreference(testSubKey.c_str(), roi::Language::ZhCn) == roi::Language::ZhCn,
          "Missing key falls back to ZhCn");
    CHECK(roi::LoadLanguagePreference(testSubKey.c_str(), roi::Language::EnUs) == roi::Language::EnUs,
          "Missing key falls back to EnUs");

    CHECK(roi::SaveLanguagePreference(roi::Language::EnUs, testSubKey.c_str()),
          "Save EnUs succeeds");
    CHECK(roi::LoadLanguagePreference(testSubKey.c_str(), roi::Language::ZhCn) == roi::Language::EnUs,
          "Reload returns persisted EnUs");

    CHECK(roi::SaveLanguagePreference(roi::Language::ZhCn, testSubKey.c_str()),
          "Save ZhCn succeeds");
    CHECK(roi::LoadLanguagePreference(testSubKey.c_str(), roi::Language::EnUs) == roi::Language::ZhCn,
          "Reload returns persisted ZhCn");

    HKEY hKey = nullptr;
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, testSubKey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) ==
              ERROR_SUCCESS,
          "Open test key for invalid value check");
    const wchar_t badVal[] = L"jp";
    RegSetValueExW(hKey, roi::kLanguageValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(badVal), sizeof(badVal));
    RegCloseKey(hKey);
    CHECK(roi::LoadLanguagePreference(testSubKey.c_str(), roi::Language::EnUs) == roi::Language::EnUs,
          "Unknown value falls back to EnUs");

    std::cout << "[PASS] TestLanguageSettingsPersistence\n";
    return true;
}

}  // namespace

int main() {
    const fs::path exeDir = GetExeDir();
    const fs::path mockExe = exeDir / L"mock_target.exe";
    const fs::path mockDll = exeDir / L"mock_game_dll.dll";
    if (!fs::is_regular_file(mockExe)) {
        std::cerr << "[FAIL] mock_target.exe not found next to test_core.exe: "
                  << mockExe.string() << "\n";
        return 1;
    }
    if (!fs::is_regular_file(mockDll)) {
        std::cerr << "[FAIL] mock_game_dll.dll not found next to test_core.exe: "
                  << mockDll.string() << "\n";
        return 1;
    }

    bool ok = true;
    ok = TestAobParseAndScanBuffer() && ok;
    ok = TestLanguageSettingsPersistence() && ok;
    ok = TestGameAssemblyDiskIl2cppSectionReadOnly() && ok;
    ok = TestDelayedDllLoad(mockExe, mockDll) && ok;
    ok = TestCrossProcessSelectivityAndLifecycle(mockExe, mockDll) && ok;
    ok = TestNegativeInvariants(mockExe, mockDll) && ok;
    ok = TestEarlyTerminationRecovery(mockExe, mockDll) && ok;

    if (!ok || g_failures > 0) {
        std::cerr << "TEST SUITE FAILED (failures=" << g_failures << ")\n";
        return 1;
    }

    std::cout << "ALL CORE INTEGRATION TESTS PASSED.\n";
    return 0;
}
