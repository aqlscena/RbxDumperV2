#include "../globals.h"
#include "runtimeScan.h"

std::optional<RuntimeScan::AttributeLayout> RuntimeScan::FindAttributes(uintptr_t instance) {
    if (!Mem::IsValid(instance)) return std::nullopt;
    for (uintptr_t mapOffset = 0x20; mapOffset < 0x80; mapOffset += sizeof(uintptr_t)) {
        const auto map = Mem::Read<uintptr_t>(instance + mapOffset);
        if (!Mem::IsValid(map)) continue;
        const auto start = Mem::Read<uintptr_t>(map);
        const auto end = Mem::Read<uintptr_t>(map + 8);
        if (!Mem::IsValid(start) || end <= start || end - start > 0x400 || (end - start) % 0x10) continue;
        for (uintptr_t entry = start; entry < end; entry += 0x10) {
            const auto component = Mem::Read<uintptr_t>(entry);
            if (!Mem::IsValid(component)) continue;
            for (uintptr_t listOffset = 0; listOffset < 0x30; listOffset += 8) {
                const auto listing = Mem::Read<uintptr_t>(component + listOffset);
                const auto count = Mem::Read<uint32_t>(component + listOffset + 8);
                if (!Mem::IsValid(listing) || count < 2 || count > 128) continue;
                for (uintptr_t stride = 0x30; stride <= 0x100; stride += 8) {
                    for (uintptr_t key = 0; key < 0x18; key += 8) {
                        if (Mem::ReadString(Mem::Read<uintptr_t>(listing + key)) != "test") continue;
                        for (uintptr_t value = 0x10; value <= 0x30; value += 8) {
                            if (Mem::ReadString(listing + value) != "meow") continue;
                            for (uint32_t i = 1; i < count; ++i) {
                                const auto record = listing + i * stride;
                                if (Mem::ReadString(Mem::Read<uintptr_t>(record + key)) == "test2" &&
                                    Mem::ReadString(record + value) == "meow2") {
                                    // Verify that intervening records also follow this layout.
                                    bool valid = true;
                                    for (uint32_t j = 0; j < count; ++j) {
                                        const auto name = Mem::ReadString(Mem::Read<uintptr_t>(listing + j * stride + key));
                                        if (name == "invalid_str" || name.empty()) { valid = false; break; }
                                    }
                                    if (valid) return AttributeLayout{mapOffset, entry - start, listOffset, listOffset + 8, key, value, stride};
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<uintptr_t> RuntimeScan::FindPrimitiveVector(uintptr_t world, size_t expectedCount) {
    if (!Mem::IsValid(world) || !expectedCount || expectedCount > 100000) return std::nullopt;
    for (uintptr_t offset = 0x100; offset < 0x1000; offset += 8) {
        const auto start = Mem::Read<uintptr_t>(world + offset);
        const auto end = Mem::Read<uintptr_t>(world + offset + 8);
        if (!Mem::IsValid(start) || end < start || end - start != expectedCount * sizeof(uintptr_t)) continue;
        bool valid = true;
        for (size_t i = 0; i < expectedCount; ++i) {
            const auto primitive = Mem::Read<uintptr_t>(start + i * 8);
            if (!Mem::IsValid(primitive) || Mem::Read<uint32_t>(primitive + 8) != 6) { valid = false; break; }
        }
        if (valid) return offset;
    }
    return std::nullopt;
}

std::optional<RuntimeScan::ScriptLayout> RuntimeScan::FindSharedScriptLayout(uintptr_t first, uintptr_t second) {
    if (!Mem::IsValid(first) || !Mem::IsValid(second)) return std::nullopt;
    // The fixture scripts have identical empty source and compiled payload.
    // Match both containers across independent instances, not an old compressed
    // payload length, which changes with compiler/client versions.
    for (uintptr_t a = 0xc0; a < 0x200; a += 8) {
        const auto source = Mem::Read<uintptr_t>(first + a);
        const auto bytecode = Mem::Read<uintptr_t>(first + a + 8);
        if (!Mem::IsValid(source) || !Mem::IsValid(bytecode) || source == bytecode) continue;
        // BLAKE2b-128 of the fixtures' empty source. This identifies the
        // ProtectedString digest rather than an unrelated shared allocation.
        const std::vector<uint8_t> emptySourceDigest{0xca,0xe6,0x69,0x41,0xd9,0xef,0xbd,0x40,
            0x4e,0x4d,0x88,0x75,0x8e,0xa6,0x76,0x70};
        if (Mem::ReadBytesSafe(source, emptySourceDigest.size()) != emptySourceDigest) continue;
        for (uintptr_t size = 0x20; size <= 0x40; size += 8) {
            const auto length = Mem::Read<uint64_t>(bytecode + size);
            const auto capacity = Mem::Read<uint64_t>(bytecode + size + 8);
            if (length < 16 || length > 0x100000 || capacity < length || capacity > 0x100000) continue;
            if (Mem::Read<uint64_t>(source + size) != 0 || Mem::Read<uint64_t>(source + size + 8) != 15) continue;
            const auto dataOffset = size - 0x10;
            const auto data = Mem::Read<uintptr_t>(bytecode + dataOffset);
            if (Mem::ReadBytesSafe(data, static_cast<size_t>(length)).size() != length) continue;
            for (uintptr_t b = 0xc0; b < 0x200; b += 8) {
                if (Mem::Read<uintptr_t>(second + b) == source &&
                    Mem::Read<uintptr_t>(second + b + 8) == bytecode) {
                    return ScriptLayout{a, a + 8, b, b + 8, dataOffset, size};
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<uintptr_t> RuntimeScan::FindStringProperty(uintptr_t instance, const std::string& property) {
    if (!Mem::IsValid(instance)) return std::nullopt;
    const auto descriptor = Mem::Read<uintptr_t>(instance + Globals::offsets.get("ClassDescriptor", "Instance").value);
    if (!Mem::IsValid(descriptor)) return std::nullopt;
    for (uintptr_t listOffset = 0x20; listOffset < 0x100; listOffset += 8) {
        const auto list = Mem::Read<uintptr_t>(descriptor + listOffset);
        const auto count = Mem::Read<uint64_t>(descriptor + listOffset + 8);
        if (!Mem::IsValid(list) || !count || count > 1024) continue;
        for (uint64_t i = 0; i < count; ++i) {
            const auto prop = Mem::Read<uintptr_t>(list + i * 16);
            if (Mem::ReadString(Mem::Read<uintptr_t>(prop + 8)) != property ||
                Mem::Read<uintptr_t>(prop + 0x30) != descriptor) continue;
            for (uintptr_t getterOffset = 0x80; getterOffset < 0x100; getterOffset += 8) {
                const auto getter = Mem::Read<uintptr_t>(prop + getterOffset);
                const auto type = rtti::get(getter);
                if (type.find("GetImpl") == std::string::npos && type.find("GetSetImpl") == std::string::npos) continue;
                const auto vtable = Mem::Read<uintptr_t>(getter);
                const auto wrapper = Mem::Read<uintptr_t>(vtable + 0x18);
                const auto function = Mem::Read<uintptr_t>(getter + 8);
                std::optional<uintptr_t> adjustment;
                for (const auto& instruction : Helper::DisassembleRuntime(wrapper, 0x60, 0)) {
                    if (instruction.info.mnemonic == ZYDIS_MNEMONIC_RET) break;
                    const auto& dst = instruction.operands[0];
                    const auto& src = instruction.operands[1];
                    if (instruction.info.mnemonic == ZYDIS_MNEMONIC_LEA && dst.type == ZYDIS_OPERAND_TYPE_REGISTER &&
                        dst.reg.value == ZYDIS_REGISTER_RCX && src.type == ZYDIS_OPERAND_TYPE_MEMORY &&
                        (src.mem.base == ZYDIS_REGISTER_R8 || src.mem.base == ZYDIS_REGISTER_RDX) &&
                        src.mem.disp.value >= 0 && src.mem.disp.value < 0x1000) adjustment = src.mem.disp.value;
                }
                if (!adjustment) continue;
                for (const auto& instruction : Helper::DisassembleRuntime(function, 0x80, 0)) {
                    if (instruction.info.mnemonic == ZYDIS_MNEMONIC_RET) break;
                    const auto& dst = instruction.operands[0];
                    const auto& src = instruction.operands[1];
                    if (instruction.info.mnemonic != ZYDIS_MNEMONIC_LEA || dst.type != ZYDIS_OPERAND_TYPE_REGISTER ||
                        dst.reg.value != ZYDIS_REGISTER_RDX || src.type != ZYDIS_OPERAND_TYPE_MEMORY ||
                        src.mem.base != ZYDIS_REGISTER_RCX || src.mem.disp.value < 0 || src.mem.disp.value >= 0x2000) continue;
                    const uintptr_t offset = *adjustment + src.mem.disp.value;
                    if (Mem::ReadString(instance + offset) != "invalid_str") return offset;
                }
            }
        }
    }
    return std::nullopt;
}
