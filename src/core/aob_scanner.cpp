#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "aob_scanner.h"

#include <algorithm>
#include <cstring>
#include <sstream>

namespace roi {
namespace {

bool ParseHexDigit(char c, uint8_t& outNibble) {
    if (c >= '0' && c <= '9') {
        outNibble = static_cast<uint8_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        outNibble = static_cast<uint8_t>(10 + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        outNibble = static_cast<uint8_t>(10 + (c - 'A'));
        return true;
    }
    return false;
}

std::string FormatWin32Error(const char* prefix, DWORD err) {
    std::ostringstream oss;
    oss << prefix << " (Win32 error " << err << ")";
    return oss.str();
}

bool ReadRemoteExact(HANDLE hProcess,
                     uintptr_t address,
                     void* outBuf,
                     size_t size,
                     DWORD& outErr) {
    outErr = ERROR_SUCCESS;
    SIZE_T bytesRead = 0;
    if (!ReadProcessMemory(hProcess,
                           reinterpret_cast<LPCVOID>(address),
                           outBuf,
                           size,
                           &bytesRead) ||
        bytesRead != size) {
        DWORD err = GetLastError();
        if (err == ERROR_SUCCESS) {
            err = ERROR_PARTIAL_COPY;
        }
        outErr = err;
        return false;
    }
    return true;
}

}  // namespace

bool AobPattern::Parse(const std::string& patternStr, AobPattern& out) {
    AobPattern parsed;

    size_t i = 0;
    const size_t n = patternStr.size();
    while (i < n) {
        while (i < n && (patternStr[i] == ' ' || patternStr[i] == '\t' ||
                         patternStr[i] == '\r' || patternStr[i] == '\n')) {
            ++i;
        }
        if (i >= n) {
            break;
        }

        const size_t start = i;
        while (i < n && patternStr[i] != ' ' && patternStr[i] != '\t' &&
               patternStr[i] != '\r' && patternStr[i] != '\n') {
            ++i;
        }
        const size_t len = i - start;

        if ((len == 1 && patternStr[start] == '?') ||
            (len == 2 && patternStr[start] == '?' && patternStr[start + 1] == '?')) {
            parsed.bytes.push_back(0);
            parsed.mask.push_back(false);
        } else if (len == 2) {
            uint8_t hi = 0;
            uint8_t lo = 0;
            if (!ParseHexDigit(patternStr[start], hi) ||
                !ParseHexDigit(patternStr[start + 1], lo)) {
                out.bytes.clear();
                out.mask.clear();
                return false;
            }
            parsed.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
            parsed.mask.push_back(true);
        } else {
            out.bytes.clear();
            out.mask.clear();
            return false;
        }
    }

    if (parsed.bytes.empty()) {
        out.bytes.clear();
        out.mask.clear();
        return false;
    }

    out = static_cast<AobPattern&&>(parsed);
    return true;
}

ScanResult ScanBuffer(const uint8_t* buf, size_t size, uintptr_t baseAddr, const AobPattern& pat) {
    ScanResult res;
    if (buf == nullptr || size == 0 || pat.bytes.empty() || pat.bytes.size() != pat.mask.size()) {
        res.error = "Invalid buffer or AOB pattern";
        return res;
    }

    const size_t patLen = pat.bytes.size();
    if (size < patLen) {
        res.error = "Pattern not found (buffer smaller than pattern)";
        return res;
    }

    size_t anchorIdx = patLen;
    for (size_t j = 0; j < patLen; ++j) {
        if (pat.mask[j]) {
            anchorIdx = j;
            break;
        }
    }

    const size_t maxStart = size - patLen;
    uintptr_t firstMatchAddr = 0;

    if (anchorIdx == patLen) {
        for (size_t i = 0; i <= maxStart; ++i) {
            ++res.matchCount;
            if (res.matchCount == 1) {
                firstMatchAddr = baseAddr + i;
            }
        }
    } else {
        const uint8_t anchorByte = pat.bytes[anchorIdx];
        const uint8_t* searchPtr = buf + anchorIdx;
        const uint8_t* const searchEnd = buf + maxStart + anchorIdx + 1;

        while (searchPtr < searchEnd) {
            const void* found = std::memchr(searchPtr, anchorByte,
                                            static_cast<size_t>(searchEnd - searchPtr));
            if (found == nullptr) {
                break;
            }

            const uint8_t* hit = static_cast<const uint8_t*>(found);
            const size_t candOffset = static_cast<size_t>(hit - buf) - anchorIdx;

            bool matched = true;
            for (size_t j = 0; j < patLen; ++j) {
                if (pat.mask[j] && buf[candOffset + j] != pat.bytes[j]) {
                    matched = false;
                    break;
                }
            }

            if (matched) {
                ++res.matchCount;
                if (res.matchCount == 1) {
                    firstMatchAddr = baseAddr + candOffset;
                }
            }

            searchPtr = hit + 1;
        }
    }

    if (res.matchCount == 1) {
        res.uniqueOk = true;
        res.address = firstMatchAddr;
    } else if (res.matchCount == 0) {
        res.error = "AOB pattern not found (0 matches)";
    } else {
        std::ostringstream oss;
        oss << "AOB pattern not unique (" << res.matchCount << " matches)";
        res.error = oss.str();
    }

    return res;
}

ScanResult ScanRemoteSection(HANDLE hProcess,
                             uintptr_t moduleBase,
                             const char* sectionName,
                             const AobPattern& pat) {
    return ScanRemoteSectionEx(hProcess, moduleBase, sectionName, pat, nullptr);
}

ScanResult ScanRemoteSectionEx(HANDLE hProcess,
                               uintptr_t moduleBase,
                               const char* sectionName,
                               const AobPattern& pat,
                               DWORD* outWin32Error) {
    auto setErr = [outWin32Error](DWORD err) {
        if (outWin32Error != nullptr) {
            *outWin32Error = err;
        }
    };

    setErr(ERROR_SUCCESS);
    ScanResult res;

    if (hProcess == nullptr || hProcess == INVALID_HANDLE_VALUE || moduleBase == 0) {
        res.error = "Invalid process handle or module base";
        return res;
    }
    if (sectionName == nullptr || sectionName[0] == '\0') {
        res.error = "Invalid PE section name";
        return res;
    }
    if (pat.bytes.empty() || pat.bytes.size() != pat.mask.size()) {
        res.error = "Invalid AOB pattern";
        return res;
    }

    IMAGE_DOS_HEADER dosHeader{};
    DWORD winErr = ERROR_SUCCESS;
    if (!ReadRemoteExact(hProcess, moduleBase, &dosHeader, sizeof(dosHeader), winErr)) {
        setErr(winErr);
        res.error = FormatWin32Error("Failed to read remote DOS header", winErr);
        return res;
    }

    if (dosHeader.e_magic != IMAGE_DOS_SIGNATURE ||
        dosHeader.e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
        dosHeader.e_lfanew > 0x100000) {
        res.error = "Invalid remote PE DOS header";
        return res;
    }

    struct NtHeaderPrefix {
        DWORD Signature;
        IMAGE_FILE_HEADER FileHeader;
    } ntPrefix{};

    const uintptr_t ntHeaderAddr = moduleBase + static_cast<uintptr_t>(dosHeader.e_lfanew);
    if (!ReadRemoteExact(hProcess, ntHeaderAddr, &ntPrefix, sizeof(ntPrefix), winErr)) {
        setErr(winErr);
        res.error = FormatWin32Error("Failed to read remote NT header", winErr);
        return res;
    }

    if (ntPrefix.Signature != IMAGE_NT_SIGNATURE ||
        ntPrefix.FileHeader.NumberOfSections == 0 ||
        ntPrefix.FileHeader.NumberOfSections > 128 ||
        ntPrefix.FileHeader.SizeOfOptionalHeader < sizeof(WORD) ||
        ntPrefix.FileHeader.SizeOfOptionalHeader > 0x1000) {
        res.error = "Invalid remote PE NT header";
        return res;
    }

    const uintptr_t sectionTableAddr =
        ntHeaderAddr + sizeof(NtHeaderPrefix) + ntPrefix.FileHeader.SizeOfOptionalHeader;
    std::vector<IMAGE_SECTION_HEADER> sections(ntPrefix.FileHeader.NumberOfSections);
    if (!ReadRemoteExact(hProcess,
                         sectionTableAddr,
                         sections.data(),
                         sections.size() * sizeof(IMAGE_SECTION_HEADER),
                         winErr)) {
        setErr(winErr);
        res.error = FormatWin32Error("Failed to read remote section headers", winErr);
        return res;
    }

    bool foundSection = false;
    uintptr_t secBase = 0;
    size_t secSize = 0;

    for (const auto& sec : sections) {
        char nameBuf[9] = {};
        std::memcpy(nameBuf, sec.Name, 8);
        if (std::strcmp(nameBuf, sectionName) == 0) {
            foundSection = true;
            secBase = moduleBase + static_cast<uintptr_t>(sec.VirtualAddress);
            const size_t vSize = static_cast<size_t>(sec.Misc.VirtualSize);
            const size_t rSize = static_cast<size_t>(sec.SizeOfRawData);
            if (vSize > 0 && rSize > 0) {
                secSize = (std::min)(vSize, rSize);
            } else {
                secSize = (std::max)(vSize, rSize);
            }
            break;
        }
    }

    if (!foundSection) {
        res.error = std::string(sectionName) + " section not found in remote PE";
        return res;
    }

    constexpr size_t kMaxSectionSize = 256ULL * 1024ULL * 1024ULL;
    if (secSize == 0 || secSize > kMaxSectionSize) {
        res.error = std::string(sectionName) + " section size out of safe bounds";
        return res;
    }

    const size_t patLen = pat.bytes.size();
    if (secSize < patLen) {
        std::vector<uint8_t> smallBuf(secSize);
        if (!ReadRemoteExact(hProcess, secBase, smallBuf.data(), secSize, winErr)) {
            setErr(winErr);
            res.error = FormatWin32Error(
                (std::string("Failed to read remote ") + sectionName + " section").c_str(),
                winErr);
            return res;
        }
        return ScanBuffer(smallBuf.data(), smallBuf.size(), secBase, pat);
    }

    constexpr size_t kChunkSize = 1024ULL * 1024ULL;
    const size_t overlap = patLen - 1;

    std::vector<uint8_t> chunkBuf;
    chunkBuf.reserve(overlap + kChunkSize);

    size_t totalMatches = 0;
    uintptr_t firstMatchAddr = 0;

    size_t offset = 0;
    size_t carryLen = 0;
    uintptr_t chunkBaseAddr = secBase;

    while (offset < secSize) {
        const size_t readSize = (offset == 0 && patLen > kChunkSize)
                                    ? (std::min)(patLen, secSize)
                                    : (std::min)(kChunkSize, secSize - offset);
        chunkBuf.resize(carryLen + readSize);

        if (!ReadRemoteExact(hProcess,
                             secBase + offset,
                             chunkBuf.data() + carryLen,
                             readSize,
                             winErr)) {
            setErr(winErr);
            res.error = FormatWin32Error(
                (std::string("Failed to read remote ") + sectionName + " section").c_str(),
                winErr);
            return res;
        }

        const ScanResult chunkRes =
            ScanBuffer(chunkBuf.data(), chunkBuf.size(), chunkBaseAddr, pat);
        if (chunkRes.matchCount > 0) {
            if (totalMatches == 0) {
                firstMatchAddr = chunkRes.address;
            }
            totalMatches += chunkRes.matchCount;
        }

        offset += readSize;
        if (offset < secSize && overlap > 0) {
            const size_t bufLen = chunkBuf.size();
            std::memmove(chunkBuf.data(), chunkBuf.data() + (bufLen - overlap), overlap);
            carryLen = overlap;
            chunkBaseAddr = secBase + offset - overlap;
        } else {
            carryLen = 0;
            chunkBaseAddr = secBase + offset;
        }
    }

    res.matchCount = totalMatches;
    if (totalMatches == 1) {
        res.uniqueOk = true;
        res.address = firstMatchAddr;
    } else if (totalMatches == 0) {
        res.error = "AOB pattern not found (0 matches)";
    } else {
        std::ostringstream oss;
        oss << "AOB pattern not unique (" << totalMatches << " matches)";
        res.error = oss.str();
    }

    return res;
}

ScanResult ScanRemoteTextSection(HANDLE hProcess, uintptr_t moduleBase, const AobPattern& pat) {
    return ScanRemoteTextSectionEx(hProcess, moduleBase, pat, nullptr);
}

ScanResult ScanRemoteTextSectionEx(HANDLE hProcess,
                                   uintptr_t moduleBase,
                                   const AobPattern& pat,
                                   DWORD* outWin32Error) {
    return ScanRemoteSectionEx(hProcess, moduleBase, ".text", pat, outWin32Error);
}

}  // namespace roi
