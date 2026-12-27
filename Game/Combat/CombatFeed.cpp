#include "StdAfx.h"
#include "CombatFeed.h"
#include "CombatRolls.h"
#include "ModMonsterProjectiles.h"
#include "ModPhysicalHitChance.h"
#include "../Diagnostics/GameJournal.h"
#include "../Items/Item.h"
#include "../Players/PlayerClient.h"
#include "../Units/Unit.h"
#include "../Units/UnitServer.h"
#include "../World/WorldClient.h"
#include "../World/WorldServer.h"
#include <deque>
#include <mutex>

namespace {
using CombatReport::Strike;

// Server thread only.
CombatRolls::List prepared;

CombatReport::Roll base;
bool baseKnown = false;
Strike* active = nullptr;
unsigned strikes = 0;

std::mutex queueLock;
std::deque<Strike> captions, records;
constexpr std::size_t kQueue = 512;

// A journal file holds 100 MB, then the run continues in the next one. Blows of a run take less than a third of one file.
constexpr std::size_t kJournalBudget = 30u * 1024 * 1024;
std::size_t journalBytes = 0;

unsigned Tick() { return unsigned(theWorldServer.GetSegmentTimeCounter()); }

bool InSquad(CUnit* unit) {
    auto* client = theWorld.GetPlayer();
    return unit && unit->GetOwner() && client && client->GetPlayer() &&
        unit->GetPlayerNum() == client->GetPlayer()->GetPlayerNumber();
}
unsigned LostParts(const SRPGUnitStats& stats) {
    unsigned lost = 0;
    for (int i = 0; i < int(RPG_NUM_HIT_LOCATIONS); ++i)
        if (stats.hls[i].state == RPGALS_CRIPPLED || stats.hls[i].state == RPGALS_DEAD) lost |= 1u << i;
    return lost;
}
CUnitServer* Server(CUnit* unit) {
    auto* specific = unit ? unit->GetUnitSpecific() : nullptr;
    return specific && specific->WhoAmI() == HPC_UNITSERVERSPECIFIC ? static_cast<CUnitServer*>(specific) : nullptr;
}
void Fill(CombatReport::Side& side, CUnit* unit) {
    if (!unit) return;
    side.id = unit->GetID();
    if (const auto* prototype = unit->GetPrototype()) side.prototype = LPCSTR(prototype->szName);
    side.squad = InSquad(unit);
    if (auto* server = Server(unit)) {
        side.lostParts = LostParts(*server->GetRPGStats());
        if (auto* common = server->GetMapObjectServer()) {
            side.stamina = common->GetRPGStats()->ssMP.fpCurrent;
            side.staminaMax = common->GetRPGStats()->ssMP.fpMax;
        }
    }
}
// The spell of a weapon is a separate event: its damage or effect arrives after the blow.
bool enchanting = false;

void ToLog(Strike& strike) {
    strike.number = ++strikes;
    strike.tick = Tick();
    std::lock_guard<std::mutex> guard(queueLock);
    if (records.size() >= kQueue) records.pop_front();
    records.push_back(strike);
}
void Publish(Strike& strike) {
    strike.number = ++strikes;
    strike.tick = Tick();
    if (RuntimeDiagnostics::Enabled() && journalBytes < kJournalBudget) {
        const std::string line = CombatReport::JournalLine(strike, [](const char* text) { return GameJournal::Quote(text); });
        GameJournal::Event("COMBAT", "strike", "%s", line.c_str());
        journalBytes += line.size() + 48; // time and category
        if (journalBytes >= kJournalBudget)
            GameJournal::Event("COMBAT", "strike_limit", "bytes=%u strikes=%u", unsigned(journalBytes), strikes);
    }
    std::lock_guard<std::mutex> guard(queueLock);
    for (auto* queue : {&captions, &records}) {
        if (queue->size() >= kQueue) queue->pop_front();
        queue->push_back(strike);
    }
}
std::vector<Strike> Take(std::deque<Strike>& queue) {
    std::lock_guard<std::mutex> guard(queueLock);
    std::vector<Strike> result(std::make_move_iterator(queue.begin()), std::make_move_iterator(queue.end()));
    queue.clear();
    return result;
}
}

namespace CombatFeed {

Strike* Active() noexcept { return active; }

void NoteBase(int attack, float spread, float jitter, float distance, float weight, float damageMin, float damageMax) noexcept {
    base = {};
    base.attack = attack; base.spread = spread; base.jitter = jitter; base.distance = distance; base.weight = weight;
    base.damageMin = damageMin; base.damageMax = damageMax;
    baseKnown = true;
}

RollScope::RollScope(const CUnit* a, const CUnit* v) noexcept
    : attacker(a ? int(a->GetID()) : 0), victim(v ? int(v->GetID()) : 0) { baseKnown = false; }

void RollScope::Finish(bool magic, float bonus, float score, int defense, float avoidance, bool avoidable, bool avoided) noexcept try {
    const float place = roll.place;
    if (!magic && baseKnown) {
        roll = base;
        roll.known = true; roll.place = place; roll.bonus = bonus; roll.score = score; roll.defense = defense;
        // The same formula as the chance shown to the player, with the penalties of this very blow.
        roll.chance = float(PhysicalHitChance::Percent(roll.attack, defense, roll.spread, roll.spread > 0 ? MINT(roll.spread) : 0,
            roll.distance - roll.weight - place - bonus, avoidable ? avoidance : 0.f, false));
    }
    baseKnown = false;
    roll.avoided = avoided;
    prepared.Add(attacker, victim, Tick(), roll);
} catch (...) {}

void RollScope::Modern(float accuracy, float bonus, float place, float dodge, float levelled, float chance, float rolled) noexcept try {
    roll = {};
    roll.known = roll.modern = true;
    roll.accuracy = accuracy; roll.bonus = bonus; roll.place = -place; roll.dodge = dodge; roll.levelled = levelled; roll.chance = chance; roll.score = rolled;
    baseKnown = false;
    prepared.Add(attacker, victim, Tick(), roll);
} catch (...) {}

StrikeScope::StrikeScope(CUnit* target, CUnit* attacker, const SRPGAttackPortion& portion, bool skill) noexcept
    : previous(active), victim(target), states{}, observed(false) {
    // A nested blow that is not reported must not write into the outer report.
    active = nullptr;
    try {
        auto* server = Server(victim);
        if (!server || !server->GetMapObjectServer() || victim->IsDead()) return;
        Fill(strike.victim, victim); Fill(strike.attacker, attacker);
        const auto& stats = *server->GetRPGStats();
        for (int i = 0; i < int(RPG_NUM_HIT_LOCATIONS); ++i) states[i] = int(stats.hls[i].state);
        strike.hpBefore = strike.hpAfter = server->GetMapObjectServer()->GetCurrentHP();
        strike.hpMax = server->GetMapObjectServer()->GetRPGStats()->ssHP.fpMax;
        strike.kind = !attacker ? CombatReport::Kind::Other : portion.IsMagicAttack() ? CombatReport::Kind::Magic : CombatReport::Kind::Weapon;
        strike.area = portion.hl == RPGHL_ALL; strike.skill = skill;
        strike.aimed = strike.landed = (std::min)(int(portion.hl), CombatReport::kAllParts);
        strike.called = portion.bCalledShot; strike.backstab = portion.fBackStabMultiplier;
        strike.rolled = portion.fpDamage;
        strike.tool = strike.area || strike.kind == CombatReport::Kind::Magic ? CombatReport::Tool::Spell
            : attacker && ModMonsterProjectiles::Classify(attacker->GetPrototype()->szName).ranged ? CombatReport::Tool::Arrow : CombatReport::Tool::Blade;
        strike.enchant = enchanting && strike.tool == CombatReport::Tool::Spell;
        for (int i = 0; i < CombatReport::kTypes; ++i) strike.share[i] = portion.fpAttacks[i];
        observed = true;
        active = &strike;
    } catch (...) { observed = false; }
}
StrikeScope::~StrikeScope() { active = previous; }

void StrikeScope::Weapon(const CItemWeapon* weapon, bool left) noexcept try {
    if (!observed || !weapon) return;
    strike.kind = CombatReport::Kind::Weapon; strike.left = left;
    const auto type = weapon->GetWeaponType();
    strike.tool = type == RPGWST_BOW || type == RPGWST_CROSSBOW ? CombatReport::Tool::Arrow
        : type == RPGWST_HANDS3 || type == RPGWST_HANDS7 ? CombatReport::Tool::Spell : CombatReport::Tool::Blade;
    strike.weapon = LPCSTR(weapon->GetShapeEntry()->szName);
    strike.weaponMin = weapon->GetDamageMin(); strike.weaponMax = weapon->GetDamageMax();
} catch (...) {}

void StrikeScope::TakeRoll() noexcept {
    if (!observed) return;
    if (const auto* roll = prepared.Take((std::max)(0, strike.attacker.id), strike.victim.id, Tick(),
            strike.aimed, strike.rolled, strike.kind == CombatReport::Kind::Weapon))
        strike.roll = *roll;
}
void StrikeScope::Defense(float block, float parryChance, float multiplier, bool parry, int critical) noexcept {
    strike.block = block; strike.parryChance = parryChance; strike.multiplier = multiplier;
    strike.parry = parry; strike.critical = critical;
}
void StrikeScope::Finish(bool reached, bool damaged) noexcept try {
    if (!observed || done) return;
    done = true;
    if (!damaged && strike.rolled == 0) return; // carries an effect, not damage
    using CombatReport::Outcome;
    if (damaged) strike.outcome = Outcome::Hit;
    else if (reached) strike.outcome = CombatReport::Stopped(strike);
    else strike.outcome = strike.roll.avoided && strike.forced != CombatReport::Forced::Miss ? Outcome::Avoid : Outcome::Miss;
    if (auto* server = Server(victim)) {
        strike.hpAfter = server->GetMapObjectServer()->GetCurrentHP();
        strike.killed = victim->IsDead() != FALSE;
        const auto& stats = *server->GetRPGStats();
        // A blow to the whole body is already measured in health.
        if (strike.landed < CombatReport::kAllParts) {
            const auto& place = stats.hls[strike.landed];
            if (place.fpMaxHP > 0 && place.fpVitality > 0) strike.health = strike.hpMax * place.fpVitality / place.fpMaxHP;
        }
        for (int i = 0; i < int(RPG_NUM_HIT_LOCATIONS); ++i)
            if (states[i] == RPGALS_ACTIVE && stats.hls[i].state != RPGALS_ACTIVE) strike.newlyLost |= 1u << i;
    }
    // Killing by a script strikes the unit once more from inside the deadly blow, before death is
    // marked. That second blow meets no life and would read as fully stopped by armour.
    if (strike.hpBefore <= 0 && !strike.killed) return;
    Publish(strike);
} catch (...) {}

void ReportDirect(CUnit* victim, float before, float after, float maximum, CUnit* attacker, const char* talent) noexcept try {
    Strike strike;
    Fill(strike.victim, victim);
    if (attacker) Fill(strike.attacker, attacker);
    strike.outcome = CombatReport::Outcome::Hit; strike.area = !*talent;
    strike.talents = talent;
    strike.rolled = before - after; strike.hpBefore = before; strike.hpAfter = after; strike.hpMax = maximum;
    strike.killed = after <= 0;
    Publish(strike);
} catch (...) {}

EnchantScope::EnchantScope(bool enchant) noexcept : previous(enchanting) { enchanting = enchant; }
EnchantScope::~EnchantScope() { enchanting = previous; }

void ReportEffect(CUnit* victim, CUnit* caster, const std::string& note, bool friendly) noexcept try {
    if (!victim || !caster || victim->IsDead()) return;
    Strike strike;
    Fill(strike.victim, victim); Fill(strike.attacker, caster);
    strike.kind = CombatReport::Kind::Magic; strike.tool = CombatReport::Tool::Spell;
    strike.outcome = CombatReport::Outcome::Effect;
    strike.enchant = enchanting; strike.friendly = friendly; strike.note = note;
    ToLog(strike);
} catch (...) {}

std::vector<Strike> TakeForCaptions() { return Take(captions); }
std::vector<Strike> TakeForLog() { return Take(records); }
void Clear() noexcept {
    std::lock_guard<std::mutex> guard(queueLock);
    captions.clear(); records.clear();
}

} // namespace CombatFeed
