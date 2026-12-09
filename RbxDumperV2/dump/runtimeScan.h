#pragma once
#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>

namespace RuntimeScan {
    struct AttributeLayout {
        uintptr_t componentMap, componentIndex, attributes, count, key, value, stride;
    };
    struct ScriptLayout {
        uintptr_t firstSource, firstBytecode, secondSource, secondBytecode;
        uintptr_t data, size;
    };

    std::optional<AttributeLayout> FindAttributes(uintptr_t instance);
    std::optional<uintptr_t> FindPrimitiveVector(uintptr_t world, size_t expectedCount);
    std::optional<ScriptLayout> FindSharedScriptLayout(uintptr_t first, uintptr_t second);
    std::optional<uintptr_t> FindStringProperty(uintptr_t instance, const std::string& property);
}
