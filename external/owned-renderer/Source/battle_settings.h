#pragma once
// The "Battle" tab of the F10 menu: rules of the new combat (Game/Combat/NewCombatSettings.h).
#include "debug_overlay_config.h"
#include "imgui.h"

namespace owned {
void register_battle_options(RendererConfig& config);
// Hands the current values to the game. Called every frame, also while the menu is closed.
void publish_battle_options(const RendererConfig& config) noexcept;
void draw_battle_options(RendererConfig& config, const ImGuiTextFilter& filter);
} // namespace owned
