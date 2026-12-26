# ИИ врагов и отряда

## Главное

- За спиной проще пройти проверку зрения, но шаги проверяются отдельно. В приседе шаг тише, ползком силуэт меньше (§2).
- Попадание может выдать стрелка и соседям жертвы (§3). Для скрытной атаки важно, кто стоит рядом с часовым.
- При выборе удара есть премия за прежнюю цель. Плотная группа повышает оценку площадной магии (§4).

Разбор исходников main b2c6715. В игре ничего не проверял. Пути ниже от Game/, без каталога — AI/aiUnitLogic.cpp. Уже описаны [урон](physical-damage.md), [журнал](combat-log.md) и [поиск пути](navigation-queries.md).

## 2. Зрение и слух

AI/aiScanUnits.cpp, CAIMarkManager::Scan и RollVisionLow. При первом обнаружении горизонтальная дистанция d до головы должна укладываться в R = GetVisionSense наблюдателя × GetVisionDetect цели. Проекция направления на цель должна быть ≥ d × GetVisionArc. Затем нужно R × TraceRelief × GetNextRnd() > d. Поэтому даже на открытом месте предел и гарантированное обнаружение различаются. При неудаче впереди достаточно d < GetPeripheral(), без повторной проверки рельефа в этой ветке. Для живых есть ещё чувство жизни.

World/MapObjectManager.cpp, CMapObjectManager::SetupStats берёт косинус половины угла расы и fpPeripheral прототипа. Например, при 120° граница в 60° от носа. Rpg/RPGSystem.cpp, SRPGUnitStats::RecalcStats задаёт герою −2, то есть 360°. Units/UnitServer.h, GetVisionSense и Units/UnitServerStats.cpp, RecalcAIParams дают обоим RPGS_SIGHT эффективного зрения × GetVisionBonus × (1 − N + N × RPGS_INFRA / 100), N = GetNightPower(). При зрении 20, бонусе 1 и заметности 1 герой днём получает предел 20, полной ночью с INFRA 40 — 8. Это пример, единого числа для всех героев не найдено.

Units/UnitServerStats.cpp, RecalcAIParams, GetVisionDetect, GetFSSoundDetect и AI/aiSensesConst.h. Пешком множители применяются к percepts. При исходном R = 20 и шуме 1 получаются такие варианты.

|Поза|Предел зрения противника|Шум шага|
|---|---:|---:|
|Обычный шаг|20|1|
|Присед UP_CRAWL|15|0,2|
|Ползком UP_LAY|10|0,4|
|Бег стоя|20|2, собственный слух ×0,5|
|Стоя без движения|20|0|

AI/aiScanUnits.cpp, ProduceSoundFootstep проверяет RollDetect по расстоянию и силе звука × GetFSSoundSense без угла. При интересе ≥ 900 шаг пропускается. Например, занятый точкой силы 1000 страж на такой шорох не переключится. Прямой поправки за броню в RecalcAIParams не найдено. Влияние через характеристики вещей не установлено.

## 3. Тревога

CAIUnitLogic::CallForHelp ищет союзников вокруг зовущего, исключает его самого и передаёт HearSound(ptPoint, AI_HEAR_CALL_FOR_HELP_DELAY = 26) без проверки направления. Радиус fpCallForHelpRadius при создании 10 (AI/aiSensesConst.h), PatchCallForHelpRadius заменяет значение, равное fpCallForHelpRadiusDefault, на fpCallForHelpRadius общих настроек (оба исходно 7, AI/aiSettings.cpp, CAIGeneralSettings). При радиусе 7 сосед в 6 м от жертвы может услышать о стрелке в 20 м.

CAIUnitLogic::TakeDamage записывает pHitBy. Для известного несоюзника передаёт его позицию, для неизвестного источника — свою. Для HPC_UNIT вызывает AddVisibleUnit даже без обычного броска зрения. Например, удар из темноты раскрывает нападающего, если обработчик получил его объект. AC_IS_ATTACKED вызывает InvokeAlarm, если тревоги ещё не было.

Units/UnitServerAttack.cpp, CUnitServer::UseAttack при fBackStabMultiplier == 1 создаёт шум у атакующего с силой GetFSSoundNativeDetect() × 2. Поэтому при выстреле стоит различать шум стрелка и попадание. Отдельной реакции на падение промахнувшейся стрелы не найдено.

AI/aiScanUnits.cpp, CAIMarkManager::Feel переносит умершего видимого союзника в seenCorpses и добавляет точку интереса 800 с изменением −3 (AI/aiSensesConst.h). Например, место гибели напарника уступает свежему шуму 900. Автоматический вызов всей группы из этой ветки не найден.
