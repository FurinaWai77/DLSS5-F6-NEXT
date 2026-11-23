// Real ImGui input and production scalar controls; no OS input or game access.
#include <menu/NextgenSliderStyle.h>
#include <menu/PendingFloatEdits.h>
#include <dlssnr/ModelScalarBounds.h>
#include <SimpleIni.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>

static bool live = false;
static unsigned checks = 0;
static ImRect numberRect, resetRect;
static ImGuiID numberId = 0;
static void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
struct Config { static Config* Instance() { static Config c; return &c; } };
namespace DlssNr {
void CommitPendingMenuEdits();
bool IsRunningVk() { return false; }
namespace ModelScalars {
enum class Consumer { Dx12, Vulkan };
bool Live(Consumer) { return live; }
}
}
static void ModelScalarHelp(const char*) {}
static bool DriverProxyProfilesLocked(const Config*) { return false; }
#define LOG_INFO(...) ((void)0)
namespace MenuText {
bool SliderFloat(const char* label, float* value, float low, float high, const char* format)
{
    const auto origin = ImGui::GetCursorScreenPos();
    const auto row = NextgenSliderStyle::Layout(true, NextgenSliderStyle::NumberWidth(*value,low,high,format,nullptr));
    numberRect = ImRect(ImVec2(origin.x+row.width-row.number,origin.y),
        ImVec2(origin.x+row.width,origin.y+row.height));
    const auto hidden = NextgenSliderStyle::HiddenLabel(label);
    ImGui::PushID(hidden.c_str()); numberId = ImGui::GetID("##number"); ImGui::PopID();
    return NextgenSliderStyle::Render(label,label,value,low,high,format,ImGuiSliderFlags_None,
        [](const char* id,float* v,float l,float h,const char* f,ImGuiSliderFlags flags) {
            return ImGui::SliderFloat(id,v,l,h,f,flags);
        });
}
bool SmallButton(const char* label, bool visible)
{
    if (!visible) return false;
    const bool clicked = ImGui::SmallButton(label);
    resetRect = GImGui->LastItemData.Rect;
    return clicked;
}
}
// Extracted unchanged, including release, reset, live transition and flush.
#include "ModelScalarEditsProduction.inl"

struct Option {
    std::optional<float> stored;
    bool has_value() const { return stored.has_value(); }
    float value() const { return stored.value(); }
    Option& operator=(float v) { stored=v; return *this; }
    Option& operator=(std::optional<float> v) { stored=v; return *this; }
};
static Option skin;
static std::optional<bool> mask=false;
static bool show = true, inherit = false;
static void Frame(const std::function<void()>& after = {})
{
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(0,0));
    ImGui::SetNextWindowSize(ImVec2(800,400));
    ImGui::Begin("Fixture",nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize);
    if (show) ModelSkinSlider(&skin,&mask,1.f,inherit);
    if (after) after();
    ImGui::End(); ImGui::Render();
}
static void Click(ImVec2 position)
{
    auto& io=ImGui::GetIO();
    io.AddMousePosEvent(position.x,position.y);Frame();
    io.AddMouseButtonEvent(0,true);Frame();
    io.AddMouseButtonEvent(0,false);Frame();
}
static void Edit(const char* text)
{
    Frame();Click(numberRect.GetCenter());
    Check(GImGui->ActiveId==numberId,"actual numeric editor owns input");
    auto& io=ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl,true);io.AddKeyEvent(ImGuiKey_A,true);Frame();
    io.AddKeyEvent(ImGuiKey_A,false);io.AddKeyEvent(ImGuiMod_Ctrl,false);Frame();
    io.AddInputCharactersUTF8(text);Frame();
}
static void Enter()
{
    auto& io=ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_Enter,true);Frame();
    io.AddKeyEvent(ImGuiKey_Enter,false);Frame();
}
int main()
{
    try {
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize=ImVec2(900,600);
        io.DeltaTime=1.f/60;io.ConfigInputTrickleEventQueue=false;
        io.BackendFlags|=ImGuiBackendFlags_RendererHasTextures;
        skin=21.f;mask=false;
        Frame();Frame();
        Check(skin.value()==21.f&&mask==false,"deferred browsing preserves out-of-range saved value and mask");
        live=true;Frame();
        Check(skin.value()==21.f&&mask==false,"live browsing preserves out-of-range saved value and mask");
        live=false;skin=1.f;Frame();
        for (const auto* text : {"20","-1"}) {
            const float expected=std::stof(text);
            const auto before=skin.stored;
            Edit(text);
            Check(skin.stored==before,"deferred numeric typing does not recreate the model");
            Enter();Check(skin.value()==expected,"Enter submits full numeric value");
            Check(!pendingSliderEdits.Contains(&skin),"submitted edit leaves no stale preview");
        }
        Edit("20");
        mask=false;
        Frame([] { DlssNr::CommitPendingMenuEdits(); });
        Check(skin.value()==20,"save flushes a still active numeric edit");
        Check(mask==true,"save commits the required mask with the skin value");
        CSimpleIniA ini;ini.SetDoubleValue("DlssNr","SkinStructure",skin.value());
        std::string saved;Check(ini.Save(saved)>=0,"scalar INI serialized");
        CSimpleIniA loaded;Check(loaded.LoadData(saved.data(),saved.size())>=0,"scalar INI reloaded");
        Check(loaded.GetDoubleValue("DlssNr","SkinStructure")==20,"saved skin value round trips as twenty");
        Enter();
        Edit("-1");show=false;Frame([] { DlssNr::CommitPendingMenuEdits(); });
        Check(skin.value()==-1,"hidden page pending edit can flush on save/close");
        show=true;Frame();Enter();
        Edit("20");inherit=true;Frame();Click(resetRect.GetCenter());
        Check(!skin.has_value()&&!pendingSliderEdits.Contains(&skin),"reset restores inheritance and discards preview");
        inherit=false;Frame();Edit("20");live=true;Frame();
        Check(skin.value()==20&&!pendingSliderEdits.Contains(&skin),"becoming live submits the previous deferred edit");
        mask=false;
        Edit("-1");Check(skin.value()==-1,"live evaluator receives numeric edits immediately");Enter();
        Check(mask==true,"live skin edit enables its own model mask");
        DlssNr::CommitPendingMenuEdits();
        ImGui::DestroyContext();
        std::printf("PASS real ImGui model scalar edits: %u checks\n",checks);
        return 0;
    } catch(const std::exception& error) {
        std::fprintf(stderr,"FAIL after %u checks: %s\n",checks,error.what());return 1;
    }
}
