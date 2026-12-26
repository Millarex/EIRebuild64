#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <d3d11.h>

namespace owned {
class RendererConfig;
namespace widescreen { struct HudComposition; }

struct CombatEffectValue {
    std::uint8_t id;
    std::int32_t ticks;
    float amount = 0;
    bool amount_available = false;
    bool whole_amount = false;
};

// Completed gameplay values. No borrowed engine address survives publication.
struct CombatUnitValue {
    std::int32_t id = 0;
    std::uint64_t incarnation = 0;
    int health = 0, maximum_health = 0;
    bool dead = false;
    std::array<std::int32_t, 3> attack_targets{};
    bool attacking = false;
    std::uint16_t effect_count = 0;
    // Only [0, effect_count) is initialized and consumed.
    std::array<CombatEffectValue, 256> effects;
};
struct CombatEffectDefinition {
    bool valid = false;
    bool hd_icon = false;
    bool debuff = false;
    std::uint32_t icon = 0;
    std::array<char, 64> name{};
};
struct CombatPortraitAnchor {
    std::int32_t id = 0;
    float left = 0, top = 0, right = 0, bottom = 0;
};

// A text explaining one blow. Positions are fractions of the game screen.
struct CombatCaptionValue {
    float x = 0, y = 0;      // top centre of the unit's head
    float age = 0;           // 0..1
    std::uint32_t rgb = 0;   // 0xRRGGBB
    std::uint64_t order = 0; // creation order, unique
    std::string brief, full; // UTF-8; the player's option chooses one, empty is not drawn
};

// The texts of this frame only: the game sends them again with every world frame.
void combat_ui_publish_captions(std::vector<CombatCaptionValue> captions) noexcept;
// Chance and damage of the next blow, drawn beside the cursor in this frame (UTF-8).
void combat_ui_publish_forecast(std::string text) noexcept;
void combat_ui_publish_unit(const CombatUnitValue& value) noexcept;
void combat_ui_retire_unit(std::int32_t id, std::uint64_t incarnation = 0) noexcept;
void combat_ui_publish_catalog(const std::array<CombatEffectDefinition, 256>& catalog) noexcept;
void combat_ui_publish_font(const void* bytes, std::size_t size, std::uint64_t generation) noexcept;
void combat_ui_set_mission(bool active) noexcept;
void combat_ui_set_options(const RendererConfig& config) noexcept;
void combat_ui_publish_paused(bool paused) noexcept;
void combat_ui_publish_hover(std::int32_t id, std::uint64_t incarnation) noexcept;
void combat_ui_set_status(const char* status) noexcept;
void combat_ui_publish_plate(std::int32_t id, float x, float y) noexcept;
void combat_ui_publish_portraits(const CombatPortraitAnchor* anchors, std::size_t count) noexcept;
void combat_ui_publish_spell_list(std::int32_t id, std::uint64_t incarnation,
    std::uint64_t epoch, std::uint64_t frame, const RECT& local_viewport) noexcept;
void combat_ui_place_spell_list(std::uint64_t epoch, std::uint64_t frame,
    const RECT& destination, const RECT& source, const widescreen::HudComposition& composition,
    unsigned canvas_width, unsigned canvas_height) noexcept;
bool combat_ui_has_output() noexcept;
// Core mode: the game-thread half of the state (units, effects, catalog,
// font, mission, pane effect lists, portraits, hover, status) travels to the
// host's renderer as one snapshot whenever it changed. revision moves with
// every game-side publication; encode writes the snapshot (catalog and font
// only when their revision/generation differs from what was sent), decode
// replaces the host's game-side half and keeps its own placements.
std::uint64_t combat_ui_game_revision() noexcept;
bool combat_ui_encode_game(std::vector<std::uint8_t>& bytes, std::uint64_t& catalog_sent,
    std::uint64_t& font_sent) noexcept;
bool combat_ui_decode_game(const std::uint8_t* data, std::size_t size) noexcept;
bool combat_ui_needs_plate(std::int32_t id) noexcept;
void register_combat_ui_options(RendererConfig& config);
#ifdef EID3D11_EMBEDDED
// Synchronous typed entries; the normal c74 renderer consumes the same state.
void combat_ui_begin_embedded_frame(bool paused) noexcept;
void combat_ui_retire_embedded_world() noexcept;
bool combat_ui_embedded_portrait(std::int32_t id, unsigned slot,
    const RECT& native, const POINT& shift, CombatPortraitAnchor& output) noexcept;
#endif

// One icon atlas and the existing owned UI backend; background I/O never calls
// an engine resource manager or the immediate D3D context.
class CombatUiRenderer {
public:
    CombatUiRenderer();
    ~CombatUiRenderer();
    void initialize();
    void shutdown() noexcept;
    bool prepare(RendererConfig& config);
    void draw(RendererConfig& config, bool interactive = true);
    void draw_settings(RendererConfig& config);
    bool process_input(UINT message, WPARAM wparam, LPARAM lparam) noexcept;
private:
    bool start_worker();
    void draw_captions(RendererConfig& config);
    void draw_forecast(RendererConfig& config);
    struct Implementation;
    std::unique_ptr<Implementation> implementation_;
};
} // namespace owned
