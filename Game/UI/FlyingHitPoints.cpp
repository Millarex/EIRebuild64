#include "StdAfx.h"
#include "../Modding/ModRuntime.h"
#include "../Modding/ModPackage.h"
static const char LOCAL_FILE[] = __FILE__;
/////////////////////////////////////////////////////////////////////////////////////
#include "FlyingHitPoints.h"
#include "../Combat/CombatFeed.h"
#include "combat_ui.h"

#include "../World/WorldInterface.h"
#include "../Graphics/Texture.h"
#include "../Units/Unit.h"
#include "../Players/PlayerClient.h"
#include "../Graphics/Renderer.h"
#include "../Graphics/FigureClientSpecific.h"
#include "../World/WorldClient.h"
#include "../dx11/RendererDX11.h"
/////////////////////////////////////////////////////////////////////////////////////
namespace owned { void bridge_note_combat_hit() noexcept; }
CFlyingHitPoints::CFlyingHitPoints()
{
    pTexture = 0;
    CombatFeed::Clear(); // blows of the previous world
}
/////////////////////////////////////////////////////////////////////////////////////
CFlyingHitPoints::~CFlyingHitPoints()
{
    if (pTexture)
        pTexture->Release();
}
/////////////////////////////////////////////////////////////////////////////////////
void CFlyingHitPoints::ReceiveDamage(int nUnitID, int nAmount, DWORD dwDamageFlags)
{
    SFlyingHPDesc hp;
    if (nUnitID != 0 && nAmount >= 0)
    {
        if (dwDamageFlags & HLDAMAGE_EXPERIENCE)
            hp.dwTime = owned::embedded_combat_text_clock_ms(theWorld.GetRenderTimeSegments()) + 500;
        else
            hp.dwTime = owned::embedded_combat_text_clock_ms(theWorld.GetRenderTimeSegments());
        hp.nAmount = nAmount;
        hp.nUnitID = nUnitID;
        hp.dwDamageFlags = dwDamageFlags;
        damages.push_back(hp);
        owned::bridge_note_combat_hit();
    }
}

/////////////////////////////////////////////////////////////////////////////////////
// A miss and a blow stopped by armour change no health, so the unit update never tells about them.
void CFlyingHitPoints::AddSign(const CombatReport::Strike& strike, DWORD now)
{
    const DWORD flag = strike.Overhead() == CombatReport::Sign::Miss ? HLDAMAGE_MISS :
        strike.Overhead() == CombatReport::Sign::Armor ? HLDAMAGE_ARMOR : 0;
    if (!flag) return;
    // Several blows at once show one sign, otherwise a crowd covers the hero with them.
    for (const auto& other : damages)
        if (other.nUnitID == strike.victim.id && other.dwDamageFlags == flag && now - other.dwTime < 400) return;
    damages.push_back({ strike.victim.id, 0, flag, now });
}
/////////////////////////////////////////////////////////////////////////////////////
// Texts next to the numbers. The renderer places them so that they do not cover each other.
void CFlyingHitPoints::PublishCaptions(DWORD now, float width, float height)
{
    const auto strikes = CombatFeed::TakeForCaptions();
    if (theSettings.nDrawFlyingHP)
        for (const auto& strike : strikes)
        {
            captions.Add(strike, now);
            AddSign(strike, now);
        }
    else
        captions.Clear();
    captions.Expire(now);
    std::vector<owned::CombatCaptionValue> values;
    values.reserve(captions.Items().size());
    for (const auto& item : captions.Items())
    {
        CUnit* unit = IWorldClient.GetUnit(item.strike.victim.id);
        if (!unit || !unit->CheckFlag(OBJ_VISIBLE) || unit->CheckFlag(OBJ_HIDDEN) || !unit->CheckFlag(UNIT_VISIBLE)) continue;
        CRect rect = unit->GetScreenRect();
        CFigure* figure = unit->MatchFigure("hd");
        if (!figure) figure = unit->MatchFigure("bd");
        if (figure && figure->CheckFlag(FIG_VISIBLE))
            if (auto* specific = static_cast<CFigureClientSpecific*>(figure->GetFigureSpecific())) rect = specific->Get2DClipRect();
        owned::CombatCaptionValue value;
        value.x = float(rect.left + rect.right) * .5f / width;
        value.y = float(rect.top) / height;
        // The text stays in place while it is being updated and fades after the last blow.
        value.age = float(now - item.touched) / float(CombatCaptions::kLife);
        const bool own = item.strike.victim.squad;
        switch (item.strike.outcome)
        {
        case CombatReport::Outcome::Hit: value.rgb = own ? 0xFF9C84 : 0xB4F0A0; break;
        case CombatReport::Outcome::Miss: value.rgb = 0xD8D4C8; break;
        default: value.rgb = 0xA8CCF0; break; // stopped by the target
        }
        value.order = item.order;
        value.brief = CombatCaptions::List::Text(item, false);
        value.full = CombatCaptions::List::Text(item, true);
        values.push_back(std::move(value));
    }
    owned::combat_ui_publish_captions(std::move(values));
}
/////////////////////////////////////////////////////////////////////////////////////
// The renderer owns anchor selection, layout, glyph geometry and scale.
BOOL CFlyingHitPoints::Draw(CRenderer *pRend)
{
    if (!pTexture) return FALSE;
    const double gameTime = theWorld.GetRenderTimeSegments();
    const DWORD now = owned::embedded_combat_text_clock_ms(gameTime);
    DWORD width, height;
    pRend->GetCurrentMode(width, height);
    if (width && height) PublishCaptions(now, float(width), float(height));
    damages.remove_if([now](const SFlyingHPDesc& event) {
        return owned::embedded_combat_text_expired(now, event.dwTime);
    });
    if (!theSettings.nDrawFlyingHP || damages.empty()) return TRUE;
    if (!pRend->BindTexture(0, pTexture))
        return ReportError("CFlyingHitPoints::Draw.\n SetTexture failed.\n");
    std::vector<owned::EmbeddedCombatTextEvent> events;
    events.reserve(damages.size());
    for (const auto& source : damages)
    {
        owned::EmbeddedCombatTextEvent event;
        event.unit_id = source.nUnitID; event.amount = source.nAmount;
        event.flags = source.dwDamageFlags; event.time_ms = source.dwTime;
        if (CUnit* unit = IWorldClient.GetUnit(source.nUnitID)) {
            auto& value = event.unit;
            value.present = true;
            value.visible = unit->CheckFlag(OBJ_VISIBLE) != 0;
            value.hidden = unit->CheckFlag(OBJ_HIDDEN) != 0;
            value.unit_visible = unit->CheckFlag(UNIT_VISIBLE) != 0;
            value.owned_unit = unit->GetOwner() != 0;
            CFigure* figure = unit->MatchFigure("hd");
            if (!figure) figure = unit->MatchFigure("bd");
            if (!figure) figure = unit->MatchFigure("hp");
            value.has_figure = figure != nullptr;
            const auto& rect = unit->GetScreenRect();
            value.unit_rect = {rect.left, rect.top, rect.right, rect.bottom};
            if (figure && figure->CheckFlag(FIG_VISIBLE)) {
                auto* specific = static_cast<CFigureClientSpecific*>(figure->GetFigureSpecific());
                if (specific) {
                    value.figure_visible = true;
                    const auto& bounds = specific->Get2DClipRect();
                    value.figure_rect = {bounds.left, bounds.top, bounds.right, bounds.bottom};
                } else value.has_figure = false;
            }
        }
        events.push_back(event);
    }
    owned::EmbeddedCombatTextInput input;
    input.events = events.data(); input.count = static_cast<std::uint32_t>(events.size());
    input.game_time_segments = gameTime; input.screen_width = float(width); input.screen_height = float(height);
    input.addon_layout = ModRuntime::Current() && ModRuntime::Current()->CombatSetting("JMVGraphics2");
    pRend->GetD3D()->SubmitC74CombatText(input);
    if (!input.addon_layout)
        damages.remove_if([](const SFlyingHPDesc& event) { return (event.dwDamageFlags & BRIEFING_TO_SAY) != 0; });
    return TRUE;
}
