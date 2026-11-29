[CmdletBinding()]
param(
    [string]$RuntimePath,
    [switch]$ExpectLegacy,
    [ValidateRange(1, 100)][int]$Repeats = 5,
    [string]$DevCmd = 'D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
if (!$RuntimePath) { $RuntimePath = "$root/OptiScaler/mods/gimi/GimiRuntime.cpp" }
$RuntimePath = (Resolve-Path -LiteralPath $RuntimePath).Path
$mode = if ($ExpectLegacy) { 'legacy' } else { 'strict' }
$output = "$root/build/gimi-flicker-81744/input/$mode"
[void][IO.Directory]::CreateDirectory($output)
$sourceBytes = [IO.File]::ReadAllBytes($RuntimePath)
$source = [Text.Encoding]::UTF8.GetString($sourceBytes).TrimStart([char]0xFEFF)
$runtimeHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($sourceBytes))

function Select-Runtime([string]$Pattern) {
    $match = [regex]::Matches($source, "(?ms)$Pattern")
    if ($match.Count -ne 1) { throw "Expected one runtime extraction for $Pattern; got $($match.Count)" }
    $match[0].Value
}

[IO.File]::WriteAllText("$output/InputRoot.inl", (Select-Runtime '^struct InputRoot\r?\n.*?^}\r?\n(?=bool NativeWindowIdentity)'))
[IO.File]::WriteAllText("$output/InputInbox.inl", (Select-Runtime '^struct InputInbox\r?\n.*?^};'))
[IO.File]::WriteAllText("$output/InputFields.inl", (Select-Runtime '^    struct InputPacket \{.*?^    bool primeKeyEdges[^\r\n]*'))
[IO.File]::WriteAllText("$output/InputSession.inl", (Select-Runtime '^    void ResetInputQueue\(\) noexcept\r?\n.*?^    }\r?\n(?=    bool HasPackets)'))
[IO.File]::WriteAllText("$output/InputFrame.inl", (Select-Runtime '^void InputFrame\(const OptiInput::KeyboardFrame& frame, bool accepting\) noexcept\r?\n.*?^}'))

$fixture = @'
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <menu/input/input_system.h>
#include <mods/gimi/GimiCommands.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace
{
using namespace gimi;
using namespace std::chrono_literals;
std::atomic_uint64_t contractRevision{1};
void Require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

#include "InputRoot.inl"
#include "InputInbox.inl"

struct NativePresentSource { std::atomic_bool live{true}; };
using NativePresentSourcePtr = std::shared_ptr<const NativePresentSource>;
enum ModGrant { GrantChanging, OnlineGrant };
ModGrant ReadModGrant() noexcept { return OnlineGrant; }
bool Enabled() noexcept { return true; }
enum class Game { Genshin };
[[maybe_unused]] Game CurrentGame() noexcept { return Game::Genshin; }
namespace zzmi
{
std::atomic_bool requested{false};
void InputFrame(const OptiInput::KeyboardFrame&, bool) noexcept {}
}

struct CaptureRoute {};
enum class CaptureLoss { InputException };
struct CaptureRouting
{
    CaptureRoute Read() noexcept { return {}; }
    void Lose(CaptureRoute, CaptureLoss) noexcept { std::terminate(); }
} captureRouting;

struct MeasuredMutex
{
    std::mutex native;
    std::atomic_uint attempts{0}, acquisitions{0};
    void lock() { native.lock(); }
    void unlock() noexcept { native.unlock(); }
    bool try_lock()
    {
        ++attempts;
        const bool acquired = native.try_lock();
        if (acquired) ++acquisitions;
        return acquired;
    }
};

struct Session;
struct State
{
    MeasuredMutex ownerMutex;
    InputInbox inputInbox;
    std::atomic_uint64_t localInputRevision{1};
    std::uint64_t loaded = 1, nativePresentTicket = 0;
    bool observedRaster = false;
    unsigned rasterReturnCalls = 0;
    struct { unsigned inputRejected = 0, inputSnapshots = 0, inputConsumed = 0; } observation;
    Session* active = nullptr;
};
State* instance = nullptr;
State& Store() noexcept { return *instance; }
void ConsumeRasterReturn(State& state) noexcept { ++state.rasterReturnCalls; }

struct Session
{
    State& root;
    std::shared_ptr<const Plan> plan;
    std::unique_ptr<CommandState> commands;
    DWORD thread = GetCurrentThreadId();
    bool accepting = true, stateSaveBlocked = false, localMeshPackage = true, temporaryScene = false;
    struct UserState { void PollDirty(const CommandState&) noexcept {} } userState;
    void PublishUserState() noexcept {}
#include "InputFields.inl"
    Session(State& state, std::shared_ptr<const Plan> compiled)
        : root(state), plan(std::move(compiled)), commands(std::make_unique<CommandState>(plan)) {}
#include "InputSession.inl"
};

#include "InputFrame.inl"

struct HiddenWindow
{
    HWND handle = CreateWindowExW(0, L"STATIC", L"GIMI input owner fixture", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HiddenWindow() { Require(handle != nullptr, "cannot create hidden Win32 fixture window"); }
    ~HiddenWindow() { DestroyWindow(handle); }
};

void Send(HWND window, std::uint64_t generation, bool pressed)
{
    OptiInput::KeyboardFrame frame;
    frame.owner = window;
    frame.thread = GetCurrentThreadId();
    frame.focused = frame.valid = true;
    frame.generation = generation;
    frame.down[VK_F6] = pressed;
    InputFrame(frame, true);
}

template<class Job> void Foreign(State& state, bool holdOwner, Job job)
{
    std::promise<void> start, completion;
    auto ready = start.get_future();
    auto done = completion.get_future();
    const auto ownerThread = GetCurrentThreadId();
    std::jthread worker([&] {
        ready.get();
        try
        {
            Require(GetCurrentThreadId() != ownerThread, "producer is not a different Win32 thread");
            job();
            completion.set_value();
        }
        catch (...) { completion.set_exception(std::current_exception()); }
    });
    std::unique_lock lock(state.ownerMutex, std::defer_lock);
    if (holdOwner) lock.lock();
    start.set_value();
    const bool finished = done.wait_for(5s) == std::future_status::ready;
    if (lock.owns_lock()) lock.unlock();
    Require(finished, "publisher waited on interpreter mutex (did not finish before explicit release fence)");
    done.get();
}

std::shared_ptr<const Plan> Load(const std::filesystem::path& folder)
{
    std::filesystem::create_directories(folder);
    std::ofstream file(folder / "input-owner.ini", std::ios::binary);
    file << R"ini([Constants]
global $cycles = 0
global $held = 0
[KeyCycle]
key = F6
type = cycle
$cycles = 0,1,2,3,4
[KeyHold]
key = F6
type = hold
$held = 1
[CommandListEntry]
)ini";
    file.close();
    Require(static_cast<bool>(file), "failed to write fixture INI");
    LoadRequest request;
    request.root = folder;
    request.files = {"input-owner.ini"};
    const auto config = LoadConfig(request);
    Require(static_cast<bool>(config), "production config loader rejected fixture");
    CompileRequest compile;
    compile.config = config.config;
    compile.entries = {SectionName("CommandListEntry", config.config->files.front().nameSpace)};
    const auto result = CompilePlan(compile);
    Require(static_cast<bool>(result) && result.plan->KeyCycles().size() == 2, "production key plan did not compile");
    return result.plan;
}

float Value(const Session& session, std::string_view name)
{
    for (Id id = 0; id < session.plan->Variables().size(); ++id)
    {
        if (session.plan->Variables()[id].name != name) continue;
        float value = 0;
        Require(session.commands->ReadVariable(id, value), "production interpreter refused variable read");
        return value;
    }
    throw std::runtime_error("missing fixture variable");
}

void Run(const std::shared_ptr<const Plan>& plan, bool legacy)
{
    State state;
    instance = &state;
    HiddenWindow window;
    Session session(state, plan);
    state.active = &session;
    const auto presentSource = std::make_shared<NativePresentSource>();
    const auto owner = FindInputRoot(window.handle);
    Require(owner.window == window.handle && owner.thread == session.thread, "selected real root mismatch");
    session.SetInputOwner(owner, presentSource);
    Send(window.handle, 1, false);
    Require(state.observation.inputSnapshots == 1 && !session.primeKeyEdges, "owner control did not prime interpreter");

    auto observe = [&] (unsigned attempts, unsigned acquisitions, unsigned returns) {
        Require(state.ownerMutex.attempts == attempts, "unexpected number of interpreter mutex attempts");
        Require(state.ownerMutex.acquisitions == acquisitions, "unexpected foreign interpreter mutex acquisition");
        Require(state.rasterReturnCalls == returns, "unexpected foreign raster return access");
    };
    auto ownerDrain = [&] {
        std::lock_guard lock(state.ownerMutex);
        session.ConsumeInput();
    };

    Foreign(state, true, [&] { Send(window.handle, 2, true); Send(window.handle, 3, false); });
    observe(legacy ? 3u : 1u, 1, 1);
    Require(state.inputInbox.count == 2 && session.inputCount == 0 && Value(session, "$cycles") == 0,
        "contended short press/release must remain published, not interpreted");
    ownerDrain();
    Require(state.inputInbox.count == 0 && session.inputCount == 0 && state.observation.inputSnapshots == 3 &&
        state.observation.inputConsumed == 2 && Value(session, "$cycles") == 1 && Value(session, "$held") == 0,
        "owner did not apply short press exactly once and then release hold");

    Foreign(state, false, [&] {
        Send(window.handle, 4, true);
        Send(window.handle, 4, true);
        Send(window.handle, 5, true);
        Send(window.handle, 6, false);
    });
    observe(legacy ? 7u : 1u, legacy ? 5u : 1u, legacy ? 5u : 1u);
    Require(state.inputInbox.count == (legacy ? 0u : 4u) && session.inputCount == (legacy ? 3u : 0u) &&
        Value(session, "$cycles") == 1, "wrong-thread inbox transfer or state mutation");
    ownerDrain();
    Require(state.observation.inputSnapshots == 6 && state.observation.inputConsumed == 5 &&
        Value(session, "$cycles") == 2 && Value(session, "$held") == 0,
        "duplicate generation or held sample created a second edge; missed release");

    Foreign(state, false, [&] {
        HiddenWindow other;
        Require(FindInputRoot(other.handle).thread == GetCurrentThreadId(), "foreign fixture root thread mismatch");
        Send(other.handle, 7, true);
    });
    observe(legacy ? 8u : 1u, legacy ? 6u : 1u, legacy ? 6u : 1u);
    ownerDrain();
    Require(state.observation.inputRejected == 1 && state.observation.inputConsumed == 5 &&
        Value(session, "$cycles") == 2, "unselected real root delivered a key edge");

    Send(window.handle, 8, true);
    Require(Value(session, "$cycles") == 3 && Value(session, "$held") == 1, "owner InputFrame positive control did not press");
    Send(window.handle, 8, true);
    Send(window.handle, 9, true);
    Require(Value(session, "$cycles") == 3 && Value(session, "$held") == 1, "owner held or duplicate input repeated");
    Send(window.handle, 10, false);
    Require(Value(session, "$cycles") == 3 && Value(session, "$held") == 0 && state.observation.inputConsumed == 8,
        "owner InputFrame positive control did not release");
    observe(legacy ? 12u : 5u, legacy ? 10u : 5u, legacy ? 10u : 5u);
    std::cout << (legacy ? "legacy" : "strict") << ": foreign ownerMutex attempts=" << (legacy ? 7 : 0)
              << ", acquisitions=" << (legacy ? 5 : 0) << ", correct owner cycles=3, held=0, consumed=8\n";
}
}

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 3, "usage: fixture strict|legacy repeats");
        const bool legacy = std::string_view(argv[1]) == "legacy";
        const auto plan = Load(std::filesystem::absolute(argv[0]).parent_path() / "fixture");
        const auto repeats = std::stoi(argv[2]);
        for (int run = 0; run < repeats; ++run) Run(plan, legacy);
        std::cout << "PASS in " << repeats << " runs: extracted production input path + interpreter; hidden Win32 windows and real threads, no loaded game/graphics host\n";
    }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
'@

[IO.File]::WriteAllText("$output/InputOwnerFixture.cpp", $fixture)
$identity = "Runtime SHA256 $runtimeHash $RuntimePath"
[IO.File]::WriteAllText("$output/source.txt", "$identity`n")
Write-Host $identity
$gimi = "$root/OptiScaler/mods/gimi"
$argsFile = "/nologo /utf-8 /std:c++20 /EHsc /W4 /WX /O2 /fp:precise /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING /I`"$root/OptiScaler`" /I`"$root/OptiScaler/include`" /I`"$root/external/simpleini`" InputOwnerFixture.cpp "
$argsFile += ((@('GimiConfig.cpp', 'GimiHostConfig.cpp', 'GimiPlan.cpp', 'GimiCommands.cpp') | ForEach-Object { "`"$gimi/$_`"" }) -join ' ')
$argsFile += ' /link User32.lib'
[IO.File]::WriteAllText("$output/InputOwnerFixture.rsp", $argsFile)
Push-Location $output
try {
    cmd.exe /d /c "`"$DevCmd`" -no_logo -arch=x64 && cl @InputOwnerFixture.rsp" | Tee-Object -FilePath compile.txt
    if ($LASTEXITCODE) { throw "Fixture compile failed ($LASTEXITCODE)" }
    & ./InputOwnerFixture.exe $mode $Repeats | Tee-Object -FilePath result.txt
    if ($LASTEXITCODE) { throw "Fixture failed ($LASTEXITCODE)" }
} finally { Pop-Location }
