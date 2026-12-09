#include "../globals.h"
#include "runtimeScan.h"

inline auto isAlnumString = [](const string& str) -> bool {
    for (char c : str) {
        if (!isalnum(static_cast<unsigned char>(c))) return false;
    }
    return true;
};

enum class AttributeType : __int32 {
    String = 0,
    Boolean,
    Number
};

void Dump::General() {
    Globals::offsets.add("This", "Instance", 0x8, "unsigned __int64");

    uintptr_t nameOffset = 0;
    uintptr_t nameBase = 0;

    for (int i = 0; i < 0x200; i++)
    {
        uintptr_t one = Mem::Read<uintptr_t>(Globals::dataModel + i);
        if (!Mem::IsValid(one)) continue;

        for (int j = 0; j < 0x40; j++)
        {
            string s = Mem::ReadString(one + j);
            if (s == "Ugc")
            {
                nameBase = i;
                nameOffset = j;
                goto foundname;
            }
        }
    }

foundname:
    if (nameOffset || nameBase)
    {
        Globals::offsets.add("NameContainer", "Instance", nameBase, "unsigned __int64");
        Globals::offsets.add("Name", "Instance", nameOffset, "unsigned __int64");
    }
    else
    {
        Logger::Log(Logger::Level::Warning, "!!!!! Name failed to bruteforce !!!!!");
    }

    uintptr_t childrenStartOffset = 0;
    uintptr_t nameBaseOff = Globals::offsets.get("NameContainer", "Instance").value;
    uintptr_t nameFieldOff = Globals::offsets.get("Name", "Instance").value;

    for (int i = 0; i < 0x1000; i++)
    {
        uintptr_t childrenListPtr = Mem::Read<uintptr_t>(Globals::dataModel + i);
        if (!Mem::IsValid(childrenListPtr)) continue;

        uintptr_t listStart = Mem::Read<uintptr_t>(childrenListPtr);
        if (!Mem::IsValid(listStart)) continue;

        bool found = false;
        for (int i2 = 0; i2 < 100; i2++)
        {
            uintptr_t child = Mem::Read<uintptr_t>(listStart + i2 * 0x10);
            if (!Mem::IsValid(child)) continue;

            uintptr_t childNameBase = Mem::Read<uintptr_t>(child + nameBaseOff);
            if (!Mem::IsValid(childNameBase)) continue;

            string name = Mem::ReadString(childNameBase + nameFieldOff);

            if (name == "Workspace" || name == "Players" || name == "Run Service")
            {
                childrenStartOffset = i;
                found = true;
                break;
            }
        }
        if (found) break;
    }

    Globals::offsets.add("ChildrenStart", "Instance", childrenStartOffset, "unsigned __int64");
    Globals::offsets.add("ChildrenEnd", "Instance", 0x8, "unsigned __int64");

    uintptr_t workspace = Roblox::FindFirstChild(Globals::dataModel, "Workspace");
    uintptr_t workspaceString = (Mem::Read<uintptr_t>(workspace + nameBaseOff) + nameFieldOff);

    Helper::DoBasicScan(BasicScanConfig<int>(
        "StringLength",
        "Misc",
        { workspaceString },
        { 9 }
    ));

    Helper::DoBasicScan(BasicScanConfig<uintptr_t>(
        "Parent",
        "Instance",
        { workspace },
        { Globals::dataModel }
    ));

    uintptr_t classDescriptorOffset = 0;
    uintptr_t classNameOffset = 0x8;

    while (true) {
        string className = Mem::ReadString(Mem::Read<uintptr_t>(Mem::Read<uintptr_t>(Globals::dataModel + classDescriptorOffset) + classNameOffset));
        if (className == "DataModel") {
            break;
        }

        classDescriptorOffset++;
    }

    Globals::offsets.add("ClassDescriptor", "Instance", classDescriptorOffset, "unsigned __int64");
    Globals::offsets.add("ClassName", "Instance", classNameOffset, "string");

    uintptr_t baseClassOffset = 0x150;
    while (true) {
        uintptr_t classDescriptor = Mem::Read<uintptr_t>(workspace + classDescriptorOffset);
        uintptr_t baseClass = Mem::Read<uintptr_t>(classDescriptor + baseClassOffset);
        string baseClassName = Mem::ReadString(Mem::Read<uintptr_t>(baseClass + classNameOffset));

        if (baseClassName == "WorldRoot") {
            break;
        }
        baseClassOffset++;
    }
    Globals::offsets.add("ClassBase", "Instance", baseClassOffset, "unsigned __int64");

    uintptr_t knownInstance = Roblox::FindFirstChild(workspace, "Position");
    const auto attributes = RuntimeScan::FindAttributes(knownInstance);
    if (!attributes) throw std::runtime_error("Attribute component layout could not be validated against test/test2");
    Globals::offsets.add("ComponentMap", "Instance", attributes->componentMap, "unsigned __int64");
    Globals::offsets.add("Start", "ComponentMap", 0, "unsigned __int64");
    Globals::offsets.add("End", "ComponentMap", 8, "unsigned __int64");
    Globals::offsets.add("EntrySize", "ComponentMap", 0x10, "unsigned __int64");
    Globals::offsets.add("AttributesIndex", "ComponentMap", attributes->componentIndex, "unsigned __int64");
    Globals::offsets.add("Length", "AttributesMap", attributes->count, "int");
    Globals::offsets.add("Attributes", "AttributesMap", attributes->attributes, "unsigned __int64");
    Globals::offsets.add("Key", "Attribute", attributes->key, "unsigned __int64");
    Globals::offsets.add("Value", "Attribute", attributes->value); // Variant payload: string, number, bool, etc.
    Globals::offsets.add("Size", "Attribute", attributes->stride, "unsigned __int64");

    uintptr_t boxHandleAdornment = Roblox::FindFirstChild(workspace, "BoxHandleAdornment");
    uintptr_t posPart = Roblox::FindFirstChild(workspace, "Position");

    Helper::DoBasicScan(BasicScanConfig<uintptr_t>(
        "Adornee",
        "Misc",
        { boxHandleAdornment },
        { posPart }
    ));

    uintptr_t lineHandleAdornment = Roblox::FindFirstChild(workspace, "LineHandleAdornment");
    Helper::DoBasicScan(BasicScanConfig<CFrame>(
        "CFrame",
        "HandleAdornment",
        { lineHandleAdornment },
        { CFrame(0.987480283, -0.0185016468, 0.156653807, 0.0284607131, 0.997696877, -0.061571151, -0.155153841, 0.0652587786, 0.985732555, 2.42000008, 8.92000008, 0.523000002) }
    ));
}
