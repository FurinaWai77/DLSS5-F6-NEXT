#include <mods/gimi/GimiCommands.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

#if defined(_WINDOWS_) || defined(__d3d11_h__)
#error MI input semantics must remain independent of the Windows/graphics SDK
#endif

namespace
{
unsigned checks = 0;
void Check(bool ok, const char* message)
{ ++checks; if (!ok) throw std::runtime_error(message); }
void Write(const std::filesystem::path& path, std::string_view text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary); stream << text;
    Check(static_cast<bool>(stream), "Write fixture-owned input");
}
gimi::CompileResult Compile(const std::filesystem::path& path, std::string_view text,
                           const std::filesystem::path& library = {}, unsigned instructionLimit = 100000)
{
    Write(path / "main.ini", text);
    gimi::LoadRequest load; load.root = path; load.files = {"main.ini"};
    if (!library.empty()) load.libraries.push_back(library);
    const auto loaded = gimi::LoadConfig(load);
    Check(static_cast<bool>(loaded), "Real config loader accepts fixture");
    gimi::CompileRequest request; request.config = loaded.config;
    request.limits.instructions = instructionLimit;
    request.entries = {gimi::SectionName("CommandListEntry", loaded.config->files.front().nameSpace)};
    if (!library.empty()) request.triggerFiles.push_back(library);
    return gimi::CompilePlan(request);
}
gimi::Id Variable(const gimi::Plan& p, std::string_view name)
{
    for (gimi::Id i = 0; i < p.Variables().size(); ++i) if (p.Variables()[i].name == name) return i;
    throw std::runtime_error("Variable absent");
}
float Value(const gimi::CommandState& commands, std::string_view name)
{
    float value = 0;
    Check(commands.ReadVariable(Variable(*commands.PlanOwner(), name), value), "Read committed variable");
    return value;
}
void Press(gimi::CommandState& commands, const std::array<bool, 256>& keys, bool mods = true)
{
    Check(commands.ApplyKeyCycles({}, mods), "Release complete chord");
    Check(commands.ApplyKeyCycles(keys, mods), "Apply complete chord rising edge");
}
std::array<bool, 256> Keys(std::initializer_list<unsigned> list)
{
    std::array<bool, 256> keys{}; for (auto code : list) keys.at(code) = true; return keys;
}
}
int main(int argc, char** argv)
{
    try
    {
        Check(argc > 0, "Executable location available");
        const auto root = std::filesystem::absolute(argv[0]).parent_path() /
            ("key-input-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        // The four authentic Core declarations have identical input meaning
        // under distinct namespaces; no filename/default/persist whitelist.
        for (const auto ns : {"GIMIv8", "SRMIv1", "ZZMIv1"})
        {
            const auto result = Compile(root / ns, std::string("namespace = ") + ns + R"(
[Constants]
global persist $costume_mods = 1
global $show_user_guide = 0
global $show_hunting_mode_guide = 0
global persist $first_run = 1
[KeyToggleMods]
Key = no_modifiers F6
$costume_mods = 0,1
type = cycle
[KeyToggleUserGuide]
key = no_modifiers F12
type = cycle
$show_user_guide = 0,1
[KeyToggleHuntingModeGuide]
key = CTRL F12
type = cycle
$show_hunting_mode_guide = 0,1
[KeyHideFirstRunNotification]
Key = no_modifiers F10
type = cycle
$first_run = 0,1
condition = $first_run == 1
[CommandListEntry]
)");
            Check(static_cast<bool>(result), "All three namespaces compile through the same Core input grammar");
            Check(result.plan->KeyCycles().size() == 4, "All original Core key declarations retained");
            gimi::CommandState commands(result.plan);
            const auto mods = gimi::VariableName("$costume_mods", ns);
            const auto guide = gimi::VariableName("$show_user_guide", ns);
            const auto hunting = gimi::VariableName("$show_hunting_mode_guide", ns);
            const auto first = gimi::VariableName("$first_run", ns);
            Press(commands, Keys({0x75})); Check(Value(commands, mods) == 0, "F6 smart cycle starts from live value");
            Check(commands.ApplyKeyCycles(Keys({0x75})) && Value(commands, mods) == 0, "Held chord does not repeat");
            Press(commands, Keys({0x75})); Check(Value(commands, mods) == 1, "Release admits next rising edge");
            Press(commands, Keys({0xa2,0x75})); Check(Value(commands, mods) == 1, "no_modifiers rejects left Ctrl");
            Press(commands, Keys({0x5c,0x75})); Check(Value(commands, mods) == 1, "no_modifiers rejects right Win");
            Press(commands, Keys({0x7b})); Check(Value(commands, guide) == 1, "F12 ordinary guide cycle");
            Press(commands, Keys({0xa3,0xa4,0x7b}));
            Check(Value(commands, hunting) == 1 && Value(commands, guide) == 1, "Ctrl accepts either side and extra Alt without firing no_modifiers");
            Press(commands, Keys({0x79})); Check(Value(commands, first) == 0, "First-run condition allows dismiss");
            Press(commands, Keys({0x79})); Check(Value(commands, first) == 0, "False condition blocks second write");
        }
        const auto multi = Compile(root / "multi", R"(
[Constants]
global persist $a = 10
global persist $b = 100
global persist $condition = 0
[KeyMany]
key = no_alt no_shift CTRL VK_F2
type = cycle
smart = true
$a = 10,20,30,30
$b = 100,200
[KeyDuplicateValues]
key = F3
type = cycle
$condition = 0,1,1,2
[KeyNoWrap]
key = no_modifiers F4
type = cycle
smart = false
wrap = false
$a = 5,6
[KeyBlank]
key = LSHIFT A
type = cycle
smart = false
$a = ,9
$b = 7,8
[KeySide]
key = NO_RCTRL LCTRL F5
type = cycle
$b = 0,1
[KeySmartStop]
key = F7
type = cycle
wrap = false
$a = 0,1,2
[KeyEmptyColumn]
key = F9
type = cycle
$a =
$b = 0,1
[CommandListEntry]
)");
        Check(static_cast<bool>(multi) && multi.plan->KeyCycles().size() == 7, "Arbitrary count/names/multiple variable cycles compile");
        gimi::CommandState commands(multi.plan);
        Press(commands, Keys({0xa2,0x71}));
        Check(Value(commands,"$a") == 20 && Value(commands,"$b") == 200, "One key atomically advances multiple variable presets");
        Press(commands, Keys({0xa3,0x71}));
        Check(Value(commands,"$a") == 30 && Value(commands,"$b") == 200, "Shorter preset list retains its last value");
        Press(commands, Keys({0xa3,0xa4,0x71})); Check(Value(commands,"$a") == 30, "Explicit no_alt suppresses complete chord");
        Press(commands, Keys({0x72})); Press(commands, Keys({0x72})); Press(commands, Keys({0x72}));
        Check(Value(commands,"$condition") == 2, "Smart resync retains matching cursor across duplicate values");
        Press(commands, Keys({0x73})); Check(Value(commands,"$a") == 5, "Non-smart cycle starts at first preset");
        Press(commands, Keys({0x73})); Press(commands, Keys({0x73}));
        Check(Value(commands,"$a") == 6, "Nonwrapping cycle stops at last preset");
        Press(commands, Keys({0xa0,'A'}));
        Check(Value(commands,"$a") == 6 && Value(commands,"$b") == 7, "Blank preset leaves only that variable unchanged");
        Press(commands, Keys({0xa0,'A'})); Check(Value(commands,"$a") == 9 && Value(commands,"$b") == 8, "Next nonblank preset writes normally");
        Press(commands, Keys({0xa2,0xa3,0x74})); Check(Value(commands,"$b") == 8, "Side-specific negative modifier enforced");
        Press(commands, Keys({0xa2,0x74})); Check(Value(commands,"$b") == 0, "Side-specific positive modifier works");
        Check(commands.InitializeVariable(Variable(*multi.plan,"$a"),2), "External writer reaches nonwrapping final preset");
        Press(commands, Keys({0x76})); Check(Value(commands,"$a") == 2, "Smart nonwrap synchronization stops at final preset");
        Check(commands.InitializeVariable(Variable(*multi.plan,"$a"),9), "External writer leaves the preset set");
        Press(commands, Keys({0x76})); Check(Value(commands,"$a") == 9, "Nonwrap retains synchronized final cursor after an unmatched external write");
        Press(commands, Keys({0x78})); Check(Value(commands,"$a") == 9 && Value(commands,"$b") == 1, "Entire blank column never writes while the other variable cycles");

        const auto atomic = Compile(root / "atomic", R"(
[Constants]
global persist $a = 0
global persist $b = 0
global persist $denominator = 0
[KeyFirst]
key = F8
type = cycle
smart = false
$b = 10,20
[KeyFailure]
key = CTRL F8
type = cycle
condition = 1 + $denominator + 1
$a = 1,2
[CommandListEntry]
)", {}, 2);
        Check(static_cast<bool>(atomic), "Compile dependent conditions");
        gimi::CommandState transaction(atomic.plan);
        Check(!transaction.ApplyKeyCycles(Keys({0x11,0x77})) && Value(transaction,"$a") == 0 && Value(transaction,"$b") == 0, "Later instruction limit rolls back earlier variable writes");
        Check(transaction.ApplyKeyCycles(Keys({0x77})) && Value(transaction,"$a") == 0 && Value(transaction,"$b") == 10, "Still-held F8 retries because failure rolled back latches/cursors");
        const gimi::CommandQueries queries{}; const gimi::DrawContext draw{};
        Check(static_cast<bool>(transaction.Prepare(atomic.plan->Entries()[0],gimi::Phase::Pre,draw,queries)), "Open actual pending command batch");
        Check(!transaction.ApplyKeyCycles({}), "Input cannot mutate a pending command batch");
        transaction.Accept(); Check(!transaction.ApplyKeyCycles({}), "Input cannot mutate an open PRE/POST pair");
        Check(static_cast<bool>(transaction.Prepare(atomic.plan->Entries()[0],gimi::Phase::Post,draw,queries)), "Prepare real POST");
        transaction.Accept(); Check(transaction.FinishInvocation() && transaction.ApplyKeyCycles({}), "Input resumes after pair finishes");

        const auto core = root / "scope-core" / "core.ini";
        Write(core, "namespace = SRMIv1\n[Constants]\nglobal $core = 0\n[KeyCore]\nkey = F6\ntype = cycle\n$core = 0,1\n");
        const auto scope = Compile(root / "scope-mod", "[Constants]\nglobal $mod = 0\n[KeyMod]\nkey = F6\ntype = cycle\n$mod = 0,1\n[CommandListEntry]\n", core);
        Check(static_cast<bool>(scope) && scope.plan->KeyCycles().size() == 2, "Core and MOD retain separate admitted package owners");
        gimi::CommandState scoped(scope.plan);
        Press(scoped,Keys({0x75}),false);
        Check(Value(scoped,"$mod") == 0 && Value(scoped,gimi::VariableName("$core","SRMIv1")) == 1, "MOD input suppression preserves Core input");
        Check(scoped.ApplyKeyCycles(Keys({0x75}),true) && Value(scoped,"$mod") == 1, "Skipped MOD latch resumes from its own last accepted state");

        const auto pointer = Compile(root / "pointer", R"(
[Constants]
global $menu = 0
global $held = 0
global $clicked = 0
global $punctuation = 0
[KeyMenu]
key = /
type = cycle
$menu = 0,1
[KeySemicolon]
key = ;
type = cycle
$punctuation = 0,1
'
[KeyMouse]
key = VK_LBUTTON
condition = $menu
type = hold
$held = 1
$clicked = 1
[KeyOtherMouse]
key = VK_RBUTTON
type = hold
$held = 2
[CommandListEntry]
$clicked = 0
)");
        Check(static_cast<bool>(pointer), "Compile literal punctuation and pointer buttons");
        gimi::CommandState held(pointer.plan);
        Press(held, Keys({1}));
        Check(Value(held, "$held") == 0, "Condition prevents hold activation");
        Press(held, Keys({0xba, 0xbf}));
        Check(Value(held, "$menu") == 1 && Value(held, "$punctuation") == 1, "Literal slash and semicolon select the declared presets");
        Press(held, Keys({1}));
        Check(Value(held, "$clicked") == 1 && Value(held, "$held") == 1, "Hold activates on press");
        const auto entry = pointer.plan->Entries().front();
        Check(static_cast<bool>(held.Prepare(entry, gimi::Phase::Pre, draw, queries)), "Consume click while held");
        held.Accept();
        Check(static_cast<bool>(held.Prepare(entry, gimi::Phase::Post, draw, queries)), "Close click consumption");
        held.Accept();
        Check(held.FinishInvocation() && held.ApplyKeyCycles(Keys({1})) && Value(held, "$clicked") == 0 &&
              Value(held, "$held") == 1, "Holding is not another click");
        Check(held.ApplyKeyCycles(Keys({1,2})) && Value(held, "$held") == 2, "Overlapping hold uses the latest activation");
        Check(held.ApplyKeyCycles(Keys({2})) && Value(held, "$held") == 2, "Releasing one owner does not restore the shared value");
        Check(held.ApplyKeyCycles({}) && Value(held, "$held") == 0, "Last release restores the pre-hold value");
        Press(held, Keys({1}));
        held.ReleaseKeyHolds();
        held.PrimeKeyEdges(Keys({1}));
        Check(held.ApplyKeyCycles(Keys({1})) && Value(held, "$held") == 0 && Value(held, "$clicked") == 0,
              "Focus loss releases the hold; refocus with a held button does not reactivate it");
        Press(held, Keys({1}));
        Check(held.ApplyKeyCycles(Keys({1}), false) && Value(held, "$held") == 0, "MOD input suppression releases its held state");

        const std::pair<const char*,const char*> rejects[] = {
            {"key = F6\ntype = hold\n$a = 0,1\n","hold"},
            {"key = xbox_a\ntype = cycle\n$a = 0,1\n","controller"},
            {"key = F6 F6\ntype = cycle\n$a = 0,1\n","duplicate chord"},
            {"key = F6\ntype = cycle\n$a = 0,nan\n","nonfinite"},
            {"key = F6\ntype = cycle\n$a = 0,1\ncondition = time > 1\n","unsampled native input"},
            {"key = F6\ntype = cycle\n$a = 0,1\ncondition = x0\n","draw parameter input"},
            {"key = F6\ntype = cycle\n$a = 0,1\ndelay = 10\n","timed input"},
            {"key = F6\ntype = cycle\n$a = 0,1\nrun = CommandListEntry\n","command action"}
        };
        unsigned caseId = 0;
        for (const auto& test : rejects)
        {
            const auto result = Compile(root / ("reject-"+std::to_string(caseId++)),
                std::string("[Constants]\nglobal $a = 0\n[KeyRejected]\n") + test.first + "[CommandListEntry]\n");
            Check(!result && !result.diagnostics.empty(),test.second);
            Check(result.diagnostics.front().source.file.filename() == "main.ini", "Unsupported Key keeps precise source diagnostics");
        }
        const auto locked = Compile(root/"locked", "[Constants]\nglobal locked $a=0\n[KeyLocked]\nkey=F6\ntype=cycle\n$a=0,1\n[CommandListEntry]\n");
        Check(!locked && locked.diagnostics.front().message.find("Locked") != std::string::npos, "Common writer rejects locked input targets");
        std::cout << "MiKeyInput: " << checks << " production compiler/input transaction checks passed\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
