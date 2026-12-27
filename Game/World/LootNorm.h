#pragma once
#include "../Core/GameBase.h"
#include "../Scripting/GSVars.h"

class CItem;
class CItemManager;
class CUnit;
struct SUDBUnitPrototype;

// Постоянное число врага: прохождение, карта, номер и сколько раз этот номер уже обыскивали.
// От перезагрузки не меняется, у вновь появившегося врага другое. После обыска вызвать MarkLooted.
int LootRoll(CUnit &unit);
void MarkLooted(CUnit &unit);
// Задаёт число прохождения, вызывается один раз в начале новой игры.
void StartLootRolls(CGSVariableSet &vars);

// Создаёт добычу с тела: всё по списку мода или норму (docs/engine/loot-norm.md, правила в LootRules.h).
// Ссылку на каждую вещь получает вызвавший. Возвращает, сколько вещей вышло.
int DropLoot(CItemManager &manager, const SUDBUnitPrototype &prototype, int roll, CList<CItem *, CItem *> &allItems, CList<CItem *, CItem *> &newItems);
// Монеты с тела.
int BodyCoins(const SUDBUnitPrototype &prototype, int roll);
