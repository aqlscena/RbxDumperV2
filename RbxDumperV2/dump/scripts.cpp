#include "../globals.h"
#include "runtimeScan.h"

void Dump::Scripts() {
    const auto workspace = Roblox::FindFirstChild(Globals::dataModel, "Workspace");
    const auto localScript = Roblox::FindFirstChild(workspace, "LocalScript");
    const auto moduleScript = Roblox::FindFirstChild(workspace, "ModuleScript");
    const auto script = Roblox::FindFirstChild(workspace, "Script");
    if (!Mem::IsValid(localScript) || !Mem::IsValid(moduleScript) || !Mem::IsValid(script)) {
        throw std::runtime_error("Script fixtures are missing");
    }
    const auto layout = RuntimeScan::FindSharedScriptLayout(localScript, moduleScript);
    const auto serverLayout = RuntimeScan::FindSharedScriptLayout(script, moduleScript);
    if (!layout || !serverLayout || layout->secondSource != serverLayout->secondSource ||
        layout->secondBytecode != serverLayout->secondBytecode || layout->data != serverLayout->data ||
        layout->size != serverLayout->size) {
        throw std::runtime_error("Script source/bytecode containers failed cross-instance validation");
    }
    Helper::DoBasicScan(BasicScanConfig<string>("GUID", "LocalScript", {localScript},
        {"{704E7537-4EFC-4E9E-BB5A-60CDCA238EAD}"}));
    Helper::DoBasicScan(BasicScanConfig<string>("GUID", "ModuleScript", {moduleScript},
        {"{4330BBB6-38D5-43C8-B302-C2DC97068AF6}"}));
    Helper::DoBasicScan(BasicScanConfig<string>("GUID", "Script", {script},
        {"{7C692C7B-5ABE-400F-AA26-035C6BC2A36A}"}));
    // LocalScript/Script retain a textual MD5 field. ModuleScript exposes its
    // source digest through a shared ProtectedString, not an inline MD5.
    Helper::DoBasicScan(BasicScanConfig<string>("Hash", "LocalScript", {localScript},
        {"d41d8cd98f00b204e9800998ecf8427e"}, layout->firstBytecode + 8, layout->firstBytecode + 0x30));
    Helper::DoBasicScan(BasicScanConfig<string>("Hash", "Script", {script},
        {"d41d8cd98f00b204e9800998ecf8427e"}, serverLayout->firstBytecode + 8, serverLayout->firstBytecode + 0x30));
    Globals::offsets.add("Source", "LocalScript", layout->firstSource, "unsigned __int64");
    Globals::offsets.add("Source", "ModuleScript", layout->secondSource, "unsigned __int64");
    Globals::offsets.add("Source", "Script", serverLayout->firstSource, "unsigned __int64");
    Globals::offsets.add("Hash", "ModuleScript", layout->secondSource, "unsigned __int64");
    Globals::offsets.add("Hash", "ProtectedString", 0, "Hash128");
    Globals::offsets.add("HashSize", "ProtectedString", 16, "unsigned __int64");
    Globals::offsets.add("ByteCode", "LocalScript", layout->firstBytecode, "unsigned __int64");
    Globals::offsets.add("ByteCode", "ModuleScript", layout->secondBytecode, "unsigned __int64");
    Globals::offsets.add("ByteCode", "Script", serverLayout->firstBytecode, "unsigned __int64");
    Globals::offsets.add("Size", "ByteCode", layout->size, "unsigned __int64");
    Globals::offsets.add("Pointer", "ByteCode", layout->data, "unsigned __int64");
    Logger::Log(Logger::Level::Info, "ModuleScript::Hash is a ProtectedString pointer; read its 16-byte digest at ProtectedString::Hash");
}
