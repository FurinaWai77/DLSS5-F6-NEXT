#include "../GimiPlan.h"
#include "../GimiDiffuseContract.h"

#include <cstdio>
#include <string>

namespace {
unsigned failures = 0;

void Check(bool condition, const char* name)
{
    if (!condition) { std::printf("FAIL %s\n", name); ++failures; }
}

std::string Candidate()
{
    return "dcl_output o0.xyzw\n"
        "dcl_output o1.xyzw\n"
        "dcl_output o2.xyzw\n"
        "dcl_output o3.x\n"
        "dcl_output o4.x\n"
        "dcl_output o5.x\n"
        "dcl_temps 16\n"
        "lt r0.x, cb0[0].x, l(0.950000)\n"
        "sample_indexable(texture2d)(float,float,float,float) r0.xyz, v0.xyxx, t0.xyzw, s0\n"
        "mov o4.x, r0.x\nret\n";
}
}

int main()
{
    const auto valid = Candidate();
    Check(gimi::diffuse::MayMatch(valid), "all necessary TexFx anchors reach the original matcher");

    const auto expectRejected = [](std::string candidate, std::string_view token, const char* name) {
        const auto position = candidate.find(token);
        if (position == std::string::npos) { Check(false, name); return; }
        candidate.erase(position, token.size());
        Check(!gimi::diffuse::MayMatch(candidate), name);
    };
    expectRejected(valid, "0.950000", "missing threshold literal is pruned");
    expectRejected(valid, "sample_indexable", "missing sample instruction is pruned");
    expectRejected(valid, "mov o4.x", "missing Bloom output instruction is pruned");

    auto longNonTarget = std::string("dcl_output o0.xyzw\n") + std::string(1u << 20, 'r');
    Check(!gimi::diffuse::MayMatch(longNonTarget), "large unrelated shader is pruned by a necessary anchor");

    auto complexCandidate = valid;
    complexCandidate.insert(complexCandidate.find("mov o4.x"), std::string(1u << 20, 'r') + '\n');
    Check(gimi::diffuse::MayMatch(complexCandidate), "complex candidates with every anchor remain fail-closed in PCRE2");

    auto uppercase = valid;
    for (auto& ch : uppercase) if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - ('a' - 'A'));
    Check(gimi::diffuse::MayMatch(uppercase), "prefilter preserves PCRE2 case-insensitive matching");
    auto tab = valid;
    tab[tab.find("mov o4.x") + 3] = '\t';
    Check(gimi::diffuse::MayMatch(tab), "Bloom instruction allows PCRE2 horizontal whitespace");

    std::printf("GIMI diffuse prefilter: %u failure(s)\n", failures);
    return failures ? 1 : 0;
}
