#include "battle_settings.h"
#include "ui_language.h"
#include "../../../Game/Combat/NewCombatSettings.h"
#include "../../../Game/AI/CrowdRules.h"
#include "../../../Game/Graphics/PoseFade.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace owned {
namespace {
constexpr int kCrowdFirst = NewCombat::kSwitchCount + NewCombat::kSliderCount;
constexpr int kFade = kCrowdFirst + CrowdRules::kSliderCount;
struct { const char* key; float low, high, step; const char* format; } const kFadeSlider{PoseFade::kKey, 0, 400, 10, "%.0f"};
// The group is registered in one run, so one search finds all of it.
const RendererOption* battle_options(const RendererConfig& config) noexcept {
    const RendererOption* first = config.find(NewCombat::kEnabledKey);
    return first && first + kFade < config.options().data() + config.options().size() ? first : nullptr;
}
bool shown(const ImGuiTextFilter& filter, const RendererOption& option) {
    return !filter.IsActive() || filter.PassFilter(ui_option_label(option)) || filter.PassFilter(option.label.c_str()) ||
        filter.PassFilter(option.key.c_str());
}
// One row: the slider, its name and a tooltip with the initial value.
template <class Slider>
void draw_slider(RendererConfig& config, const RendererOption& option, const Slider& slider, float initial) {
    ImGui::PushID(slider.key);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .42f);
    float value = option.floating_value;
    if (ImGui::SliderFloat("##value", &value, slider.low, slider.high, slider.format, ImGuiSliderFlags_AlwaysClamp))
        config.set_floating_point(slider.key, std::round(value / slider.step) * slider.step);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled);
    ImGui::SameLine();
    // A moved value stands out against the initial one.
    const bool moved = std::fabs(option.floating_value - initial) > slider.step * .5f;
    if (moved) ImGui::TextColored(ImVec4(1.f, .8f, .3f, 1.f), "%s", ui_option_label(option));
    else ImGui::TextUnformatted(ui_option_label(option));
    if (hovered || ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (ImGui::BeginTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.f);
            ImGui::TextUnformatted(ui_option_description(option));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextUnformatted(ui_text("Initial value:"));
            ImGui::SameLine();
            ImGui::Text(slider.format, initial);
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    ImGui::PopID();
}
bool section_header(const ImGuiTextFilter& filter, const char* section) {
    if (filter.IsActive()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    return ImGui::CollapsingHeader(ui_text(section), ImGuiTreeNodeFlags_DefaultOpen);
}
} // namespace

void register_battle_options(RendererConfig& config) {
    config.register_boolean(NewCombat::kEnabledKey, "New battle rules", NewCombat::kOptionGroup, true, false,
        "On: hit chance, dodge, parry, armour and critical hits follow the new rules below. Off: everything as in Dejavu 0.12. Takes effect with the next blow.");
    config.register_boolean(NewCombat::kForecastKey, "Forecast at the cursor", NewCombat::kOptionGroup, true, false,
        "Chance and damage of the selected hero's next blow beside the cursor when it points at an enemy.");
    config.register_boolean(NewCombat::kFreeChestsKey, "Chests without sleight of hand", NewCombat::kOptionGroup, true, false,
        "On: locks no longer ask for the Sleight of hand skill and the skill is hidden in the camp. Off: as in Dejavu 0.12.");
    const NewCombat::Settings defaults;
    for (const auto& slider : NewCombat::kSliders)
        config.register_floating_point(slider.key, slider.label, NewCombat::kOptionGroup, defaults.*slider.field,
            slider.low, slider.high, slider.step, false, slider.help);
    for (const auto& slider : CrowdRules::kSliders)
        config.register_floating_point(slider.key, slider.label, NewCombat::kOptionGroup, slider.initial,
            slider.low, slider.high, slider.step, false, slider.help);
    config.register_floating_point(PoseFade::kKey, "Smooth change of movements, milliseconds", NewCombat::kOptionGroup, PoseFade::kMilliseconds,
        kFadeSlider.low, kFadeSlider.high, kFadeSlider.step, false,
        "How long a figure takes to pass from one movement to the next, such as from a broken off strike to a run. Strikes and spells take two thirds of it. 0: at once, as before. Only the picture changes, never the time of a hit.");
}

void publish_battle_options(const RendererConfig& config) noexcept {
    const RendererOption* option = battle_options(config);
    if (!option) return;
    auto& shared = NewCombat::State();
    shared.enabled.store(option[0].boolean_value, std::memory_order_relaxed);
    shared.forecast.store(option[1].boolean_value, std::memory_order_relaxed);
    shared.freeChests.store(option[2].boolean_value, std::memory_order_relaxed);
    for (int i = 0; i < NewCombat::kSliderCount; ++i)
        shared.values[i].store(option[NewCombat::kSwitchCount + i].floating_value, std::memory_order_relaxed);
    for (int i = 0; i < CrowdRules::kSliderCount; ++i)
        CrowdRules::kSliders[i].value->store(option[kCrowdFirst + i].floating_value, std::memory_order_relaxed);
    PoseFade::milliseconds.store(option[kFade].floating_value, std::memory_order_relaxed);
}

void draw_battle_options(RendererConfig& config, const ImGuiTextFilter& filter) {
    const RendererOption* options = battle_options(config);
    if (!options) return;
    for (int i = 0; i < NewCombat::kSwitchCount; ++i) {
        bool value = options[i].boolean_value;
        if (ImGui::Checkbox(ui_option_label(options[i]), &value)) config.set_boolean(options[i].key.c_str(), value);
        ImGui::SetItemTooltip("%s", ui_option_description(options[i]));
    }
    if (ImGui::Button(ui_text("Restore the initial values"))) {
        for (const auto& slider : NewCombat::kSliders) config.reset_to_default(slider.key);
        for (const auto& slider : CrowdRules::kSliders) config.reset_to_default(slider.key);
        config.reset_to_default(PoseFade::kKey);
    }
    const NewCombat::Settings defaults;
    const char* section = "";
    bool open = false, any = false;
    for (int i = 0; i < NewCombat::kSliderCount; ++i) {
        const auto& slider = NewCombat::kSliders[i];
        const auto& option = options[NewCombat::kSwitchCount + i];
        if (!shown(filter, option)) continue;
        any = true;
        if (std::strcmp(section, slider.section) != 0) {
            section = slider.section;
            open = section_header(filter, section);
        }
        if (!open) continue;
        // Loot and prices work without the new battle too.
        ImGui::BeginDisabled(!options[0].boolean_value && std::strcmp(section, NewCombat::kLootSection) != 0);
        draw_slider(config, option, slider, defaults.*slider.field);
        ImGui::EndDisabled();
    }
    // The crowd rules work without the new battle too.
    open = false;
    bool headed = false;
    for (int i = 0; i < CrowdRules::kSliderCount; ++i) {
        const auto& slider = CrowdRules::kSliders[i];
        const auto& option = options[kCrowdFirst + i];
        if (!shown(filter, option)) continue;
        any = true;
        if (!headed) { headed = true; open = section_header(filter, CrowdRules::kSection); }
        if (open) draw_slider(config, option, slider, slider.initial);
    }
    if (shown(filter, options[kFade])) {
        any = true;
        if (section_header(filter, "Movements")) draw_slider(config, options[kFade], kFadeSlider, PoseFade::kMilliseconds);
    }
    if (!any) ImGui::TextDisabled("%s", ui_text("No matching options."));
}
} // namespace owned
