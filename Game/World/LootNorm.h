#pragma once
#include "../Core/GameBase.h"

class CItem;
class CItemManager;
struct SUDBUnitPrototype;

// Создаёт добычу с тела: всё по списку мода или норму (docs/engine/loot-norm.md, правила в LootRules.h).
// Ссылку на каждую вещь получает вызвавший. Возвращает, сколько вещей вышло.
int DropLoot(CItemManager &manager, const SUDBUnitPrototype &prototype, CList<CItem *, CItem *> &allItems, CList<CItem *, CItem *> &newItems);
