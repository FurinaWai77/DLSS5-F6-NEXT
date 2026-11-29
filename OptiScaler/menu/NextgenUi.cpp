#include "pch.h"
#include "F6Motion.h"
#include "NextgenUi.h"
#include "NextgenNrLayers.h"

#include <Config.h>
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include <algorithm>
#include <array>
#include <string>

// NEXT nav labels are simplified Chinese; keep narrow literals UTF-8 on any system codepage.
#if defined(_MSC_VER)
#pragma execution_character_set("utf-8")
#endif

namespace NextgenUi
{
namespace
{
constexpr int kStyleColorCount = 35;
constexpr int kStyleVarCount = 10;

ImVec4 Alpha(ImVec4 color, float alpha)
{
    color.w = alpha;
    return color;
}

const char* Label(const char* chinese, const char* english)
{
    if (English())
        return english;
    for (const char* p = chinese; *p;)
    {
        unsigned int code = 0;
        const int length = ImTextCharFromUtf8(&code, p, nullptr);
        if (length <= 0 || !ImGui::GetFont()->IsGlyphInFont(static_cast<ImWchar>(code)))
            return english;
        p += length;
    }
    return chinese;
}

bool Tab(const char* id, const char* label, bool selected, float width, float height, bool primary = false,
         bool drawStaticSelection = true, bool disabled = false)
{
    const ImVec2 low = ImGui::GetCursorScreenPos();
    const ImVec2 high(low.x + width, low.y + height);
    ImGui::BeginDisabled(disabled);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, height), ImGuiButtonFlags_EnableNav);
    const ImGuiID itemId = ImGui::GetItemID();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::EndDisabled();
    const float selT = F6Motion::Approach(itemId ^ 0x4101u, selected ? 1.0f : 0.0f, F6Motion::kToggleSpeed);
    const float hovT = F6Motion::Approach(itemId ^ 0x4102u, hovered ? 1.0f : 0.0f, F6Motion::kHoverSpeed);

    auto* draw = ImGui::GetWindowDrawList();
    const float rounding = std::min({ImGui::GetFontSize() * .28f, width * .25f, height * .25f});
    if (drawStaticSelection && selT > 0.01f)
    {
        const ImVec4 targetBg = ImGui::GetStyleColorVec4(primary ? ImGuiCol_Header : ImGuiCol_WindowBg);
        draw->AddRectFilled(low, high, ImGui::GetColorU32(F6Motion::WithAlpha(targetBg, targetBg.w * selT)), rounding);
    }
    if (hovT > 0.01f && !selected)
    {
        const ImVec4 hovBg = ImGui::GetStyleColorVec4(ImGuiCol_HeaderHovered);
        draw->AddRectFilled(low, high, ImGui::GetColorU32(F6Motion::WithAlpha(hovBg, hovBg.w * hovT)), rounding);
    }
    if (drawStaticSelection && !primary && selT > 0.05f)
    {
        const ImVec4 border = ImGui::GetStyleColorVec4(ImGuiCol_Border);
        draw->AddRect(low, high, ImGui::GetColorU32(F6Motion::WithAlpha(border, border.w * selT)), rounding);
    }

    const ImVec2 extent = ImGui::CalcTextSize(label);
    const float textBlend = disabled ? 0.0f : std::max(selT, hovT * 0.7f);
    const ImVec4 textColor = F6Motion::LerpColor(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled),
                                                 ImGui::GetStyleColorVec4(ImGuiCol_Text), textBlend);
    // Large fonts and very narrow windows must not paint over neighboring tabs.
    draw->PushClipRect(low, high, true);
    draw->AddText(ImVec2(low.x + std::max(2.0f, (width - extent.x) * 0.5f),
                         low.y + (height - extent.y) * 0.5f),
                  ImGui::GetColorU32(textColor), label);
    draw->PopClipRect();
    if (extent.x > width - 4.0f && hovered && !disabled)
        ImGui::SetTooltip("%s", label);
    return clicked && !disabled;
}

void SecondaryTabs(MenuPages::Page currentPage, MenuPages::Group group, bool revealCurrent, MenuPages::ModAccess modAccess)
{
    std::array<MenuPages::Page, MenuPages::kPageCount> pages {};
    std::array<float, MenuPages::kPageCount> widths {};
    size_t count = 0;
    float textWidth = 0.0f;
    for (const auto page : MenuPages::kNavigationPages)
    {
        if (MenuPages::GroupOf(page) != group || !MenuPages::IsVisiblePage(page))
            continue;
        if (!NextgenNrLayers::IsVisiblePage(page))
            continue;
        pages[count] = page;
        widths[count] = ImGui::CalcTextSize(Label(MenuPages::Label(page), MenuPages::Info(page).english)).x;
        textWidth += widths[count++];
    }

    // Single-page groups omit the secondary strip.
    if (count <= 1) return;
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float font = ImGui::GetFontSize(), height = ImGui::GetFrameHeight(), gap = std::max(1.0f, font * .16f);
    const float padding = std::clamp((available - gap * (count - 1) - textWidth) / count,
                                     font * 0.35f, font * 1.2f);
    float totalWidth = gap * (count - 1);
    for (size_t i = 0; i < count; ++i)
    {
        widths[i] = std::min(available, widths[i] + padding);
        totalWidth += widths[i];
    }
    const bool overflow = totalWidth > available + 0.1f;
    if (!overflow)
    {
        const float extra = std::max(0.0f, available - totalWidth) / count;
        for (size_t i = 0; i < count; ++i) widths[i] += extra;
        totalWidth = available;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, 0));
    ImGui::SetNextWindowContentSize(ImVec2(totalWidth, height));
    ImGui::BeginChild("##secondary-strip", ImVec2(available, height + (overflow ? ImGui::GetStyle().ScrollbarSize : 0.0f)),
                       ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoBackground);
    const auto strip = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    const float stripRounding = font * .35f;
    draw->AddRectFilled(strip, ImVec2(strip.x + totalWidth, strip.y + height),
                        ImGui::GetColorU32(ImGuiCol_FrameBg), stripRounding);
    draw->AddRect(strip, ImVec2(strip.x + totalWidth, strip.y + height),
                  ImGui::GetColorU32(ImGuiCol_Border), stripRounding);

    // Compute selected pill geometry and glide smoothly inside the recessed strip.
    float targetLeft = 0.0f, targetWidth = widths[0];
    float cursor = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        if (pages[i] == currentPage)
        {
            targetLeft = cursor;
            targetWidth = widths[i];
            break;
        }
        cursor += widths[i] + gap;
    }
    const ImGuiID pillLeftKey = ImGui::GetID("sub-pill-left") ^ (static_cast<ImGuiID>(group) << 4);
    const ImGuiID pillWidthKey = ImGui::GetID("sub-pill-width") ^ (static_cast<ImGuiID>(group) << 4);
    const float pillLeft = F6Motion::Approach(pillLeftKey, targetLeft, F6Motion::kTabGlideSpeed, 0.25f);
    const float pillWidth = F6Motion::Approach(pillWidthKey, targetWidth, F6Motion::kTabGlideSpeed, 0.25f);
    const float pillRounding = std::min({font * .28f, pillWidth * .25f, height * .25f});
    const ImVec2 pillMin(strip.x + pillLeft + 1.0f, strip.y + 1.0f);
    const ImVec2 pillMax(strip.x + pillLeft + pillWidth - 1.0f, strip.y + height - 1.0f);
    draw->AddRectFilled(pillMin, pillMax, ImGui::GetColorU32(ImGuiCol_WindowBg), pillRounding);
    draw->AddRect(pillMin, pillMax, ImGui::GetColorU32(ImGuiCol_Border), pillRounding);

    for (size_t i = 0; i < count; ++i)
    {
        if (i)
            ImGui::SameLine();
        ImGui::PushID(static_cast<int>(pages[i]));
        if (Tab("##secondary-tab", Label(MenuPages::Label(pages[i]), MenuPages::Info(pages[i]).english),
                pages[i] == currentPage, widths[i], height, false, false, !modAccess.Enables(pages[i])) && pages[i] != currentPage)
            MenuPages::RequestPage(pages[i]);
        if (revealCurrent && pages[i] == currentPage)
            ImGui::SetScrollHereX(0.5f);
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
}
} // namespace

StyleScope::StyleScope(bool lightTheme)
{
    // Font-relative rhythm applies to the real pages while retaining the user's light/dark choice.
    const ImVec4 accent = lightTheme ? ImVec4(0.56f, 0.38f, 0.14f, 1.0f)
                                    : ImVec4(0.91f, 0.67f, 0.30f, 1.0f);
    const ImVec4 accentHover = lightTheme ? ImVec4(0.48f, 0.31f, 0.10f, 1.0f)
                                         : ImVec4(0.98f, 0.75f, 0.38f, 1.0f);
    const ImVec4 button = lightTheme ? ImVec4(0.86f, 0.84f, 0.78f, 1.0f)
                                    : ImVec4(0.18f, 0.19f, 0.18f, 1.0f);

    const auto base = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    const auto text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    const ImVec4 field(base.x + (text.x - base.x) * .055f, base.y + (text.y - base.y) * .055f,
                       base.z + (text.z - base.z) * .055f, base.w);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, field);
    ImGui::PushStyleColor(ImGuiCol_Border, Alpha(text, lightTheme ? .20f : .14f));
    ImGui::PushStyleColor(ImGuiCol_Header, Alpha(text, lightTheme ? 0.065f : 0.075f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Alpha(accentHover, lightTheme ? 0.12f : 0.15f));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, Alpha(accent, lightTheme ? 0.22f : 0.26f));
    ImGui::PushStyleColor(ImGuiCol_Button, Alpha(button, 0.78f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Alpha(accentHover, lightTheme ? 0.24f : 0.34f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Alpha(accent, lightTheme ? 0.38f : 0.48f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Alpha(accentHover, lightTheme ? 0.14f : 0.20f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Alpha(accent, lightTheme ? 0.22f : 0.30f));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, accent);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, Alpha(accent, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, accentHover);
    ImGui::PushStyleColor(ImGuiCol_Separator, Alpha(text, lightTheme ? 0.14f : 0.12f));
    // Native widgets nested inside custom sheets must use the same palette:
    // combo menus, tooltips, tab bars, table headers and keyboard selection.
    ImGui::PushStyleColor(ImGuiCol_Tab, field);
    ImGui::PushStyleColor(ImGuiCol_TabHovered, Alpha(accentHover, lightTheme ? .20f : .28f));
    ImGui::PushStyleColor(ImGuiCol_TabSelected, Alpha(accent, lightTheme ? .16f : .24f));
    ImGui::PushStyleColor(ImGuiCol_TabSelectedOverline, accent);
    ImGui::PushStyleColor(ImGuiCol_TabDimmed, field);
    ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, Alpha(accent, lightTheme ? .10f : .16f));
    ImGui::PushStyleColor(ImGuiCol_TabDimmedSelectedOverline, Alpha(accent, .55f));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, field);
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, Alpha(accent, lightTheme ? .22f : .32f));
    ImGui::PushStyleColor(ImGuiCol_NavCursor, accentHover);
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, accentHover);
    ImGui::PushStyleColor(ImGuiCol_TextLink, accentHover);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, Alpha(accent, lightTheme ? .40f : .45f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, Alpha(accentHover, .65f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, accentHover);
    ImGui::PushStyleColor(ImGuiCol_SeparatorHovered, Alpha(accentHover, .65f));
    ImGui::PushStyleColor(ImGuiCol_SeparatorActive, accentHover);
    ImGui::PushStyleColor(ImGuiCol_ResizeGrip, Alpha(accent, .25f));
    ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, Alpha(accentHover, .65f));
    ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, accentHover);
    ImGui::PushStyleColor(ImGuiCol_TreeLines, Alpha(text, lightTheme ? .20f : .25f));

    const float font = ImGui::GetFontSize();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, font * .50f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, font * .35f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, font * .30f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, font * .30f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(font * .50f, font * .28f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(font * .55f, font * .38f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(font * .85f, font * .65f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(font * .35f, font * .24f));
    ImGui::PushStyleVar(ImGuiStyleVar_IndentSpacing, font * .90f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, font * .60f);
}

StyleScope::~StyleScope()
{
    ImGui::PopStyleVar(kStyleVarCount);
    ImGui::PopStyleColor(kStyleColorCount);
}

void RenderHeader(MenuPages::Page currentPage, MenuPages::ModAccess modAccess)
{
    using MenuPages::Group;
    using MenuPages::Page;
    if (!NextgenNrLayers::IsVisiblePage(currentPage))
    {
        currentPage = Page::NrStatus;
        MenuPages::RequestPage(currentPage);
    }
    const float available = ImGui::GetContentRegionAvail().x;
    const Group selected = MenuPages::GroupOf(currentPage);
    ImGui::PushID("nextgen-navigation");
    // Window-owned state avoids sharing remembered pages across ImGui contexts/windows.
    auto* storage = ImGui::GetStateStorage();
    const char* keys[] = { "last-sr", "last-nr", "last-fg", "last-mod", "last-filter", "last-settings" };
    static_assert(IM_ARRAYSIZE(keys) == MenuPages::kGroupCount);
    std::array<ImGuiID, MenuPages::kGroupCount> rememberedKeys {};
    for (size_t i = 0; i < rememberedKeys.size(); ++i)
        rememberedKeys[i] = ImGui::GetID(keys[i]);
    storage->SetInt(rememberedKeys[static_cast<size_t>(selected)], static_cast<int>(currentPage));
    const ImGuiID pageKey = ImGui::GetID("last-page");
    const ImGuiID widthKey = ImGui::GetID("last-width");
    const ImGuiID fontKey = ImGui::GetID("last-font");
    const ImGuiID languageKey = ImGui::GetID("last-language");
    const bool revealCurrent = storage->GetInt(pageKey, -1) != static_cast<int>(currentPage) ||
                               storage->GetFloat(widthKey, -1.0f) != available ||
                               storage->GetFloat(fontKey, -1.0f) != ImGui::GetFontSize() ||
                               storage->GetInt(languageKey, -1) != static_cast<int>(English());
    storage->SetInt(pageKey, static_cast<int>(currentPage));
    storage->SetFloat(widthKey, available);
    storage->SetFloat(fontKey, ImGui::GetFontSize());
    storage->SetInt(languageKey, static_cast<int>(English()));

    const char* labels[] = { "SR", "NR", "FG", "MOD", Label("滤镜", "Filters"), Label("设置", "Settings") };
    static_assert(IM_ARRAYSIZE(labels) == MenuPages::kGroupCount);
    const float font = ImGui::GetFontSize();
    const float barPad = std::max(2.0f, font * .16f);
    const float gap = std::max(1.0f, font * .20f);
    const float innerAvailable = std::max(1.0f, available - 2.0f * barPad);
    const size_t visibleGroups = MenuPages::kGroupCount - (modAccess.available ? 0 : 1);
    const float width = std::max(1.0f, (innerAvailable - gap * (visibleGroups - 1)) / visibleGroups);
    const float tabHeight = font * 1.75f;
    const ImVec2 barOrigin = ImGui::GetCursorScreenPos();
    const float barRounding = font * .38f;
    auto* headerDraw = ImGui::GetWindowDrawList();
    headerDraw->AddRectFilled(barOrigin,
                              ImVec2(barOrigin.x + available, barOrigin.y + tabHeight + 2.0f * barPad),
                              ImGui::GetColorU32(ImGuiCol_FrameBg), barRounding);
    headerDraw->AddRect(barOrigin,
                        ImVec2(barOrigin.x + available, barOrigin.y + tabHeight + 2.0f * barPad),
                        ImGui::GetColorU32(ImGuiCol_Border), barRounding);
    ImGui::SetCursorScreenPos(ImVec2(barOrigin.x + barPad, barOrigin.y + barPad));
    size_t visibleIndex = 0;
    size_t selectedIndex = 0;
    for (size_t i = 0; i < MenuPages::kGroupCount; ++i)
    {
        const Group group = static_cast<Group>(i);
        if (!modAccess.Shows(group)) continue;
        if (group == selected) selectedIndex = visibleIndex;
        if (visibleIndex)
            ImGui::SameLine(0, gap);
        ImGui::PushID(static_cast<int>(i));
        if (Tab("##primary-tab", labels[i], selected == group, width, tabHeight, true, true) && selected != group)
        {
            Page target = static_cast<Page>(storage->GetInt(rememberedKeys[i], static_cast<int>(MenuPages::DefaultPage(group))));
            if (static_cast<size_t>(target) >= MenuPages::kPageCount || MenuPages::GroupOf(target) != group ||
                !MenuPages::IsVisiblePage(target) || !NextgenNrLayers::IsVisiblePage(target))
                target = MenuPages::DefaultPage(group);
            MenuPages::RequestPage(modAccess.Resolve(target));
        }
        ImGui::PopID();
        ++visibleIndex;
    }
    ImGui::SetCursorScreenPos(ImVec2(barOrigin.x, barOrigin.y + tabHeight + 2.0f * barPad + font * .28f));

    // Gliding amber underline under the active primary tab.
    const float rounding = std::min({font * .28f, width * .25f, tabHeight * .25f});
    const float targetUnderlineX = barPad + static_cast<float>(selectedIndex) * (width + gap) + rounding;
    const float targetUnderlineW = std::max(8.0f, width - 2.0f * rounding);
    const float animatedX = F6Motion::Approach(ImGui::GetID("primary-line-x"), targetUnderlineX, F6Motion::kTabGlideSpeed, 0.25f);
    const float animatedW = F6Motion::Approach(ImGui::GetID("primary-line-w"), targetUnderlineW, F6Motion::kTabGlideSpeed, 0.25f);
    const float lineThickness = std::max(2.0f, font * .13f);
    const float lineY = barOrigin.y + barPad + tabHeight - lineThickness * 0.5f;
    headerDraw->AddLine(
        ImVec2(barOrigin.x + animatedX, lineY),
        ImVec2(barOrigin.x + animatedX + animatedW, lineY),
        ImGui::GetColorU32(ImGuiCol_CheckMark), lineThickness);

    SecondaryTabs(currentPage, selected, revealCurrent, modAccess);
    ImGui::PopID();
    ImGui::Dummy(ImVec2(0, font * .10f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, font * .08f));
}

void FooterSameLineIfFits(float nextWidth, float spacing)
{
    const float gap = spacing < 0.0f ? ImGui::GetStyle().ItemSpacing.x : spacing;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    if (ImGui::GetItemRectMax().x + gap + nextWidth <= right)
        ImGui::SameLine(0.0f, gap);
}

bool RenderFooterLanguage()
{
    // Compact language names keep both theme choices inside the second footer
    // row at the supported minimum width. Original zh/en identities are retained.
    const char* labels[] = { "CN###zh", "EN###en" };
    bool themeChanged = false;
    ImGui::PushID("nextgen-footer-language");
    ImGui::BeginGroup();
    // Keep the variant visible with the menu open, without changing any window/key IDs.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("F6");
    for (int i = 0; i < IM_ARRAYSIZE(labels); ++i)
    {
        const float width = ImGui::CalcTextSize(labels[i], nullptr, true).x +
                            2.0f * ImGui::GetStyle().FramePadding.x;
        FooterSameLineIfFits(width);
        const bool selected = English() == (i == 1);
        const char* text = i == 0 ? "CN" : "EN";
        if (Tab(labels[i], text, selected, width, ImGui::GetFrameHeight()) && !selected)
            SetEnglish(i == 1);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", Label("切换整个 F6 的显示语言；点击保存设置后记住选择。",
                                        "Change the F6 display language. Use Save Settings to remember the choice."));
    }
    auto* config = Config::Instance();
    for (int i = 0; i < 2; ++i)
    {
        const char* text = i == 0 ? Label("深色", "Dark") : Label("浅色", "Light");
        const float width = ImGui::CalcTextSize(text).x + 2.0f * ImGui::GetStyle().FramePadding.x;
        FooterSameLineIfFits(width);
        const bool selected = config->LightTheme.value_or_default() == (i == 1);
        if (Tab(i == 0 ? "##dark-theme" : "##light-theme", text, selected, width, ImGui::GetFrameHeight()) && !selected)
        {
            config->LightTheme = i == 1;
            themeChanged = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", Label("立即切换浅色／深色；点击保存设置后记住选择。",
                                        "Change light/dark appearance now. Use Save Settings to remember the choice."));
    }
    ImGui::EndGroup();
    ImGui::PopID();
    return themeChanged;
}

ImVec4 ReadableTextColor(const ImVec4& colour)
{
    if (!Config::Instance()->LightTheme.value_or_default()) return colour;
    const auto background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    if (background.x * .2126f + background.y * .7152f + background.z * .0722f <= .5f)
        return colour; // Explicitly dark overlays retain their bright status text.
    // Existing status hues were chosen for dark backgrounds. Lower their
    // luminance for light cards, popups and disabled text without changing hue
    // or caller alpha; dark mode and non-text graphics keep their own palette.
    const float luminance = colour.x * .2126f + colour.y * .7152f + colour.z * .0722f;
    const float scale = luminance > .28f ? .28f / luminance : 1.0f;
    return ImVec4(colour.x * scale, colour.y * scale, colour.z * scale, colour.w);
}

bool English()
{
    return Config::Instance()->MenuLanguage.value_or_default() == "en";
}

void SetEnglish(bool english)
{
    Config::Instance()->MenuLanguage = std::string(english ? "en" : "zh");
}
} // namespace NextgenUi
