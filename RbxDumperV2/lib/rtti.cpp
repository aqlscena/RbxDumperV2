#include "../globals.h"

#include <Windows.h>
#include <TlHelp32.h>
#include <DbgHelp.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>
#include <unordered_set>

#pragma comment(lib, "Dbghelp.lib")

struct RttiCompleteObjectLocator {
    DWORD signature;
    DWORD offset;
    DWORD cdOffset;
    DWORD typeDescriptor;
    DWORD classDescriptor;
    DWORD baseOffset;
};

struct TypeDescriptor {
    void* vtable;
    uint64_t spare;
    char name[255];
};

struct ModuleInfo {
    uintptr_t baseAddress;
    uintptr_t endAddress;
};

static std::vector<ModuleInfo> storedModules;

static bool isAllZeros(const std::string& str) {
    return ranges::all_of(str,[](const char c) { return c == '\0'; });
}

static std::string demangleSymbol(const std::string& mangledName) {
    try {
        if (mangledName.empty() || mangledName.size() > 100) {
            return mangledName;
        }

        std::string name = mangledName;

        if (name.rfind(".?AV", 0) == 0) {
            name = "?" + name.substr(4);
        }

        char buffer[1024]{};

        const DWORD length = UnDecorateSymbolName(
            name.c_str(),
            buffer,
            static_cast<DWORD>(sizeof(buffer)),
            UNDNAME_COMPLETE
        );

        if (!length || length >= sizeof(buffer)) {
            return name;
        }

        std::string result(buffer, length);

        if (result.rfind(" ??", 0) == 0) {
            result.erase(0, 4);
        }

        return result.empty() ? name : result;
    }
    catch (...) {
        return mangledName;
    }
}

static std::vector<ModuleInfo> getModules(DWORD processId) {
    std::vector<ModuleInfo> modules;

    HANDLE snapshot = CreateToolhelp32Snapshot(
        TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
        processId
    );

    if (snapshot == INVALID_HANDLE_VALUE) {
        return modules;
    }

    MODULEENTRY32 moduleEntry{};
    moduleEntry.dwSize = sizeof(moduleEntry);

    if (Module32First(snapshot, &moduleEntry)) {
        do {
            const uintptr_t baseAddress =
                reinterpret_cast<uintptr_t>(moduleEntry.modBaseAddr);

            const uintptr_t moduleSize =
                static_cast<uintptr_t>(moduleEntry.modBaseSize);

            if (!baseAddress ||
                !moduleSize ||
                baseAddress > UINTPTR_MAX - moduleSize) {
                continue;
            }

            modules.push_back({
                baseAddress,
                baseAddress + moduleSize
            });
        } while (Module32Next(snapshot, &moduleEntry));
    }

    CloseHandle(snapshot);
    return modules;
}

static uintptr_t getModuleContaining(
    DWORD processId,
    uintptr_t address
) {
    if (!address) {
        return 0;
    }

    if (storedModules.empty()) {
        storedModules = getModules(processId);
    }

    for (const auto& module : storedModules) {
        if (address >= module.baseAddress &&
            address < module.endAddress) {
            return module.baseAddress;
        }
    }

    return 0;
}

std::string rtti::get(uintptr_t objectAddress) {
    if (!objectAddress || !Mem::IsValid(objectAddress)) {
        return "???";
    }

    const uintptr_t vtableAddress =
        Mem::Read<uintptr_t>(objectAddress);

    if (!vtableAddress || !Mem::IsValid(vtableAddress)) {
        return "???";
    }

    const uintptr_t colAddress =
        Mem::Read<uintptr_t>(
            vtableAddress - sizeof(uintptr_t)
        );

    if (!colAddress || !Mem::IsValid(colAddress)) {
        return "???";
    }

    const RttiCompleteObjectLocator col =
        Mem::Read<RttiCompleteObjectLocator>(colAddress);

    const uintptr_t moduleBase = getModuleContaining(Mem::TargetProcessId, colAddress);
    if (!moduleBase || col.signature != 1 || !col.typeDescriptor) {
        return "???";
    }
    const uintptr_t typeInfoAddress = moduleBase + col.typeDescriptor;

    if (!typeInfoAddress ||
        !Mem::IsValid(typeInfoAddress)) {
        return "???";
        }

    const TypeDescriptor typeInfo =
        Mem::Read<TypeDescriptor>(typeInfoAddress);

    const std::string typeName(typeInfo.name,
        std::find(std::begin(typeInfo.name), std::end(typeInfo.name), '\0'));
    if (typeName.empty() || isAllZeros(typeName)) {
        return "???";
    }

    return demangleSymbol(typeName);
}

std::unordered_map<std::string, uintptr_t> rtti::scan(
    const std::vector<std::string>& symbols
) {
    std::unordered_map<std::string, uintptr_t> results;

    if (symbols.empty() || !Globals::baseAddress) {
        return results;
    }

    for (const auto& symbol : symbols) {
        results.emplace(symbol, 0);
    }

    // Global objects move between client builds. Bound the scan by the loaded
    // module instead of a fixed RVA interval from an older version.
    const auto modules = getModules(Mem::TargetProcessId);
    const auto module = std::find_if(modules.begin(), modules.end(), [](const ModuleInfo& item) {
        return item.baseAddress == Globals::baseAddress;
    });
    if (module == modules.end()) {
        Logger::Log(Logger::Level::Error, "Could not determine module bounds for RTTI scan");
        return results;
    }

    size_t remaining = results.size();
    SYSTEM_INFO systemInfo{};
    GetNativeSystemInfo(&systemInfo);
    const auto maxAddress = reinterpret_cast<uintptr_t>(systemInfo.lpMaximumApplicationAddress);
    std::unordered_set<uintptr_t> visited;
    uintptr_t current = module->baseAddress;
    while (current < module->endAddress && remaining > 0) {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQueryEx(Mem::GetHandle(), reinterpret_cast<LPCVOID>(current),
            &region, sizeof(region)) != sizeof(region)) break;

        const uintptr_t regionEnd = (std::min)(
            reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize,
            module->endAddress);
        if (regionEnd <= current) break;

        const bool readable = region.State == MEM_COMMIT &&
            !(region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
            (region.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY));
        if (!readable) {
            current = regionEnd;
            continue;
        }

        while (current < regionEnd && remaining > 0) {
            const size_t size = (std::min)(size_t(0x10000), size_t(regionEnd - current));
            const auto buffer = Mem::ReadBytesSafe(current, size);
            for (size_t offset = 0; offset + sizeof(uintptr_t) <= buffer.size();
                 offset += sizeof(uintptr_t)) {
                uintptr_t objectAddress = 0;
                std::memcpy(&objectAddress, buffer.data() + offset, sizeof(objectAddress));
                if (!Mem::IsValid(objectAddress) || objectAddress > maxAddress ||
                    !visited.insert(objectAddress).second) continue;

                const auto result = results.find(get(objectAddress));
                if (result != results.end() && result->second == 0) {
                    result->second = current + offset - module->baseAddress;
                    if (--remaining == 0) break;
                }
            }
            current += size;
        }
    }

    return results;
}
