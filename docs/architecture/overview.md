# Карта кода

Входная точка сборки — [EI_Rebuild.vcxproj](../../EI_Rebuild.vcxproj). Проект использует MSVC v143, C++17, статические
CRT и MFC. [Directory.Build.targets](../../Directory.Build.targets) задаёт /MT для Release. Состав исходников и ссылки
проектов определяет MSBuild.

## Где искать реализацию

| Область                             | Отправная точка                                                                                               |
|-------------------------------------|---------------------------------------------------------------------------------------------------------------|
| Инициализация игры и состояние мира | [GameMain](../../Game/GameMain.cpp), [World](../../Game/World.cpp)                                            |
| Игровая симуляция и клиент          | [WorldServer](../../Game/WorldServer.cpp), [WorldClient](../../Game/WorldClient.cpp)                          |
| Юниты и расчёты урона               | [UnitServer](../../Game/UnitServer.cpp), [RPGSystem](../../Game/RPGSystem.cpp), SRPGGeneralAttack::CalcDamage |
| Заклинания и инвентарь              | [SpellSystem](../../Game/SpellSystem.cpp), [Inventory](../../Game/Inventory.cpp)                              |
| AI и навигация                      | [aiUnitLogic](../../Game/aiUnitLogic.cpp), [NavigationWorld](../../Game/NavigationWorld.cpp)                  |
| Загрузка модов и LuaJIT GC64        | [ModRuntime](../../Game/ModRuntime.cpp), [ModLuaBridge](../../Game/ModLuaBridge.cpp)                          |
| Сохранение и восстановление         | [GameSave](../../Game/GameSave.cpp), [SaveLoader](../../Game/SaveLoader.cpp)                                  |
| Видеоролики Bink и звук             | [VideoPlayer](../../Game/VideoPlayer.cpp), [SoundManager](../../Game/SoundManager.cpp)                        |
| Клиентские физические эффекты       | [PhysicsFxPhysX](../../Game/PhysicsFxPhysX.cpp)                                                               |

В одиночной игре клиент и сервер обмениваются сообщениями внутри процесса. Сетевой режим x86 в эту ветку не переносился.
При разборе боевой механики проследи цепочку от серверного события до изменения HP. Один вызов функции расчёта не
подтверждает нанесение удара.

Рендер встроен в хост. Проекты в [OwnedRenderer](../../OwnedRenderer)
используют [исходники рендера](../../external/owned-renderer). Отдельно собираются модуль и ресурсы шейдеров. Подключать
x86 ddraw.dll или addon.dll к x64 нельзя.

## Границы запуска

Для установки x64 предусмотрены Engine64, Saves64, Config64 и Logs64. Профиль запуска — restarter64-settings.xml.
Лаунчер ReStarter64 и данные самой игры поставляются отдельно. NavBake — отдельный инструмент подготовки навигации.
Выпуск EXE хоста сам по себе не создаёт игровую установку.
