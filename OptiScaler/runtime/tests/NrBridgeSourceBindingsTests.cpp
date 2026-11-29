#include "../NrBridgeSourceBindings.h"
#include <cstdio>
#include <initializer_list>

int main()
{
    using source_colour::BridgeSourceBindings;
    int owners[8]{};
    const BridgeSourceBindings captured{owners, 1, 2, 3, owners + 1, owners + 2, owners + 3, owners + 4, owners + 5};
    if (!captured.Matches(captured)) return 1;
    for (auto member : {&BridgeSourceBindings::provider, &BridgeSourceBindings::list, &BridgeSourceBindings::queue,
                        &BridgeSourceBindings::output, &BridgeSourceBindings::depth, &BridgeSourceBindings::motion})
    {
        auto changed = captured;
        changed.*member = owners + 6;
        if (captured.Matches(changed)) return 2;
        changed.*member = nullptr;
        if (changed.Matches(changed)) return 3;
    }
    for (auto member : {&BridgeSourceBindings::feature, &BridgeSourceBindings::generation, &BridgeSourceBindings::ordinal})
    {
        auto changed = captured;
        ++(changed.*member);
        if (captured.Matches(changed)) return 4;
        changed.*member = 0;
        if (changed.Matches(changed)) return 5;
    }
    for (auto member : {&BridgeSourceBindings::ordinal, &BridgeSourceBindings::generation})
    {
        auto invalid = captured;
        invalid.*member = UINT64_MAX;
        if (invalid.Matches(invalid)) return 6;
    }
    auto alias = captured;
    alias.motion = captured.depth;
    if (alias.Matches(alias)) return 7;
    std::puts("PASS source Evaluate bindings: missing, aliased, substituted, stale and wrong-owner inputs rejected");
}
