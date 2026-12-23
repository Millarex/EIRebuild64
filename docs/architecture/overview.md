# Карта кода

Входная точка сборки — [EI_Rebuild.vcxproj](../../EI_Rebuild.vcxproj). Проект использует MSVC v143, C++17, статические
CRT и MFC. [Directory.Build.targets](../../Directory.Build.targets) задаёт /MT для Release. Состав исходников и ссылки
проектов определяет MSBuild.

## Где искать реализацию

| Область                             | Отправная точка                                                                                               |
|-------------------------------------|---------------------------------------------------------------------------------------------------------------|
| Инициализация игры и состояние мира | [GameMain](../../Game/GameMain.cpp), [World](../../Game/World/World.cpp)                                            |
| Игровая симуляция и клиент          | [WorldServer](../../Game/World/WorldServer.cpp), [WorldClient](../../Game/World/WorldClient.cpp)                          |
| Юниты и расчёты урона               | [UnitServer](refactoring.md#границы-unitservercpp), [RPGSystem](../../Game/Rpg/RPGSystem.cpp), SRPGGeneralAttack::CalcDamage |
| Заклинания и инвентарь              | [SpellSystem](../../Game/Magic/SpellSystem.cpp), [Inventory](../../Game/Items/Inventory.cpp)                              |
| AI и навигация                      | [aiUnitLogic](../../Game/AI/aiUnitLogic.cpp), [NavigationWorld](../../Game/AI/NavigationWorld.cpp)                  |
| Загрузка модов и LuaJIT GC64        | [ModRuntime](../../Game/Modding/ModRuntime.cpp), [ModLuaBridge](../../Game/Modding/ModLuaBridge.cpp)                          |
| Сохранение и восстановление         | [GameSave](../../Game/Save/GameSave.cpp), [SaveLoader](../../Game/Save/SaveLoader.cpp)                                  |
| Видеоролики Bink и звук             | [VideoPlayer](../../Game/Media/VideoPlayer.cpp), [SoundManager](../../Game/Media/SoundManager.cpp)                        |
| Клиентские физические эффекты       | [PhysicsFxPhysX](../../Game/Effects/PhysicsFxPhysX.cpp)                                                               |

В одиночной игре клиент и сервер обмениваются сообщениями внутри процесса. Сетевой режим x86 в эту ветку не переносился.
При разборе боевой механики проследи цепочку от серверного события до изменения HP. Один вызов функции расчёта не
подтверждает нанесение удара.

Рендер встроен в хост. Проекты в [OwnedRenderer](../../OwnedRenderer)
используют [исходники рендера](../../external/owned-renderer). Отдельно собираются модуль и ресурсы шейдеров. Подключать
x86 ddraw.dll или addon.dll к x64 нельзя.

## Папки Game

В корне `Game` остаются точки входа (`GameMain`, `NavBakeMain`) и ресурсы (`Game.rc`, `Resource.h`).
Новый файл клади в папку его подсистемы и добавляй в `EI_Rebuild.vcxproj` и `EI_Rebuild.vcxproj.filters`.
Свои заголовки подключай путём относительно текущего файла, например `"../World/World.h"`. `"StdAfx.h"` пиши без пути.

| Папка | Что внутри |
|---|---|
| `Core` | Базовые типы, контейнеры, строки, настройки |
| `Resources`, `Formats` | Чтение архивов и файлов, форматы данных |
| `Math`, `Diagnostics` | Математика, журналы, профилирование, отчёты о сбоях |
| `Graphics`, `Effects` | Фигуры, материалы, текстуры, свет, частицы, физические эффекты |
| `Media`, `Input` | Звук, музыка, видео, клавиши и геймпад |
| `UI` | Экраны `I3DScreen*`, курсор, текст, подсказки |
| `World` | Мир, карта, объекты, ландшафт, камера |
| `Units`, `AI`, `Players` | Юниты, поведение и навигация, игроки и партия |
| `Combat`, `Magic`, `Items`, `Rpg` | Бой, заклинания, предметы, характеристики, перки, квесты |
| `Encounters` | Особые бои и боссы мода |
| `Scripting`, `Modding` | Язык скриптов, Lua, пакеты модов |
| `Save`, `Net` | Сохранения и сетевой протокол |
| `LiveObserver` | Внешнее наблюдение и управление игрой, фоновый режим |
| `OwnedRender`, `dx11`, `ModGroupSearch`, `ModWorldBackground` | Существовали раньше, состав не менялся |

## Границы запуска

Для установки x64 предусмотрены Engine64, Saves64, Config64 и Logs64. Профиль запуска — restarter64-settings.xml.
Лаунчер ReStarter64 и данные самой игры поставляются отдельно. NavBake — отдельный инструмент подготовки навигации.
Выпуск EXE хоста сам по себе не создаёт игровую установку.

## Как читать трассу

Срез `103bbdd` фиксирует `a073839` с локальными правками после clang-tidy. MSVC Release x64 собрался,
clang-tidy разобрал 273 из 273 файлов. Контрольного запуска ещё не было. Ниже описаны ветви по исходникам.
Места замеров — существующие области профилирования или предложения для первой трассы. Частота срабатывания
особых ветвей и их влияние на время кадра пока неизвестны. Номера строк относятся к этому срезу, пути — от корня проекта.

## 1. Запуск и время жизни хоста

В [Game/GameMain.cpp](../../Game/GameMain.cpp#L1574) `WinMain` сначала проверяет команды профиля и вызывает
`GuardLegacyEntry → RunLegacyEntry → ModCli::Dispatch` (1491–1505). Команда может завершиться сразу или передать
готовый хост в `RunGame`. При `NotCli` после диагностических проверок обычный путь идёт через
`RunMainEntry → RunGame → ModRuntime::Host::FromCommandLine` (1570–1578, 1539, 1074).

Время жизни мода ограничивает `unique_ptr<ModRuntime::Host>` в `RunGame`. Хост держит пакет и сессию.
При выходе он выгружает фон мира, сбрасывает указатель ресурсов и уничтожает сессию до пакета ([Game/Modding/ModRuntime.cpp:59–63](../../Game/Modding/ModRuntime.cpp#L59)). Окно создаёт
`NGame::InitInstance`.
В конце `WinMainInit` клиентский мир и интерфейс получают `theRenderer`, инициализируются курсор и карта ([Game/GameMain.cpp:1034](../../Game/GameMain.cpp#L1034),
1023–1026).

**Что измерить.** Разделить выбор и загрузку мода, `WinMainInit` и ожидание первого показанного кадра меню.
Сопоставить события `SESSION/settings`, `ZONE/new_zone` и первый успешный показ с активным экраном меню.
В [Game/GameMain.cpp:1085–1092](../../Game/GameMain.cpp#L1085) отсутствие `Current()` завершает запуск
с `SESSION/mod_required` ещё до инициализации окна игры. Это контрольная граница чистого стенда.
Для прогона с модом записать также выбранный цикл сообщений. В режиме `AgentBackground` используется
`AgentProcessMessages` (1125–1129), поэтому следующая трасса относится к обычному запуску.

## 2. Игровой тик и клиентский кадр

Что дорожает от числа юнитов и что исправить первым, разобрано в статье [«Игровые циклы и цена боя»](game-loops.md).

Пока очередь Win32 пуста, [Game/GameMain.cpp:727–798](../../Game/GameMain.cpp#L727) выполняет
`NGame::ProcessMessages → RuntimeFrame::Begin → CountTime`. При активном состоянии следуют
`theInterface.OnIdle → NGame::DrawFrame`. Затем цикл вызывает `LiveObserver::Frame` и `WaitForIdleWork`.
За одну итерацию может пройти несколько сегментов или ни одного.
Перед первым кадром меню цикл ждёт шейдеры в `StartGraphics::Prepare` и до готовности не считает мир и не рисует игру.

| Кто хранит состояние                             | Что происходит за шаг                                                                                                                                                                                                                                                       |
|--------------------------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| [CountTime](../../Game/GameMain.cpp#L494)        | Статические накопители серверного и клиентского времени расходуются в цикле (561–595). Сначала вызывается `theWorldServer.Segment()`, затем при наличии пакета или отсутствии соединения — `theWorld.Segment()`. После цикла выполняется `IWorldConnector.DoGo()`.          |
| [CWorldServer](../../Game/World/WorldServer.cpp#L1044) | В обычной ветви вне боевой паузы после обработки сети и подготовки игроков вызывает `WorldSegment()`, затем обновляет видимость. Внутри сегмента мира идут продвижение навигации, счётчик и `GameJournal::Tick`, эффекты, AI-карта, вода, заклинания и скрипты (1005–1060). |
| [CWorldClient](../../Game/World/WorldClient.cpp#L940)  | Обновляет клиентский ландшафт, музыку, окружение, туман и вызывает `NetSegment()`. Долю времени для интерполяции задаёт `CountTime` вне боевой паузы (600–603).                                                                                                             |

**Где проверить расхождение времени.** Базовый шаг равен 55 мс ([Game/World/ServerConsts.h:78](../../Game/World/ServerConsts.h#L78)). Текущий `DW_SEGMENT_TIME` меняет экран миссии
([Game/UI/I3DScreenMission.cpp:6242](../../Game/UI/I3DScreenMission.cpp#L6242)).
В [Game/GameMain.cpp:528–537](../../Game/GameMain.cpp#L528) дельта выше `0x80000000` обнуляется,
остальная ограничена пятью текущими шагами. При базовой скорости из длинной задержки в накопители поступит
максимум 275 мс до масштабирования клиента. Это ограничение входной дельты. Число вызовов зависит ещё от
остатка и скорости клиента, которую баланс пакетов ограничивает диапазоном 0,1–10 (607–615).

Снять дельту до и после ограничения, глубину очереди, скорость клиента и число серверных, мировых и клиентских
сегментов на кадр при задержке, паузе и смене скорости. Сопоставить `CorePerf::CountTime`, `WorldSegment`,
`ClientSegment` и номер тика. Отдельно помечать [Game/World/WorldInterface.cpp:737](../../Game/World/WorldInterface.cpp#L737),
где при загрузке вызывается `WorldSegment(true)` напрямую.

Длинный `frame.simulation` с несколькими `server.segment` показывает догоняющие тики.
Один длинный `server.segment` локализует дорогой шаг. В миссии полный шаг объектов идёт по
`activeSet`, вне миссии — по `dynamicObjs`. Для серверного шага сопоставить
`simulation.active_objects` с `unit.segment` и `unit.ai`. На стороне клиента отдельно проверить
обход объектов, эффекты, частицы и разбор пакетов. Боевая пауза оставляет часть сетевой работы.
[WorldServer.cpp](../../Game/World/WorldServer.cpp) · [WorldClient.cpp](../../Game/World/WorldClient.cpp)

В миссии `ActiveObjectsSegment` сначала обходит `dynamicObjs` для обновления эффектов
у объектов вне активного набора, затем вызывает полный `Segment` для `activeSet`.
Для обоих обходов строится отсортированный снимок ключей, а объект извлекается через
`unordered_map::find` перед обработкой. Буфер снимка `tickObjectOrder` переиспользует
ёмкость между обходами. Временный список ID завершившихся эффектов в `WorldSegment`
растёт при добавлении ID и освобождается в конце вызова.

На клиенте отдельно учитывай видимые секторы ландшафта, `objList`, эффекты и следы.
Автосохранение помечается флагом во время шага, а обрабатывается позже в `OnIdle`.
В профиле сверяй длительности `simulation.active_objects` и `simulation.client.*`
с числом тиков внутри `frame.count_time`. Базовые 55 мс задают интервал симуляции.
[Исследование 80](../research/kimi/80.md)

## 3. Рендер и показ кадра

[Game/GameMain.cpp:1397–1472](../../Game/GameMain.cpp#L1397) связывает экран и рендер.
`DrawFrame → LockFrame → theRenderer.BeginDrawFrame → CDX11::BeginFrame → theInterface.Draw`.
Для игрового мира [CWorldClientInterface::Draw](../../Game/World/WorldInterface.cpp#L184) передаёт управление
[CWorldClient::Draw](../../Game/World/WorldClient.cpp#L2807). После `theRenderer.EndDrawFrame` возможен проход
`theInterface.Draw2D`, затем вызывается `CDX11::EndFrame(present)`.

Клиент хранит сцену, интерфейс выбирает экран, `NGame` управляет разрешением отрисовки и показа.
[CDX11](../../Game/dx11/RendererDX11.h#L64) держит разделяемую ссылку на фасад рендера.
В [Game/dx11/RendererDX11.cpp:1026–1054](../../Game/dx11/RendererDX11.cpp#L1026) при ложном
`present` фасад получает `DiscardFrame`, иначе — `EndFrame`. Успех фиксируется по результату вызова.

**Что измерить.** Разнести ожидание `LockFrameWait`, `Draw3D`, `Draw2D`, `Present` и число отброшенных кадров.
Область `Present` включает подготовку курсора и возможный снимок экрана. Для оценки времени GPU нужна отдельная
трасса GPU. В [Game/GameMain.cpp:1397–1414](../../Game/GameMain.cpp#L1397) фоновая пауза и отсутствие экрана
дают `Sleep(50)` с причинами `DrawSkipped(0/3)`. При запрете или отсутствии потребности в рендере (1/2)
выход происходит без этого сна. Проверить сворачивание и возврат в игру отдельно от активной сцены.

В обычном цикле сообщение Win32 обслуживается сразу. Когда отрисовка быстро пропущена,
`WaitForIdleWork` ждёт логического дедлайна с пробуждением по вводу. В активном кадре
embedded `Renderer::present` синхронизирует очередь scene перед вызовом `present_frame`.
Сравни `wait.idle`, `wait.limiter`, `wait.present_slot` и `frame_waits` с GPU-временем.
Начинай разбор просадки с отделения ожиданий от работы, затем проверяй число тиков,
подготовку рендера и конкретные GPU-проходы.
[GameMain.cpp](../../Game/GameMain.cpp) · [renderer_game.cpp](../../external/owned-renderer/Source/renderer_game.cpp) · [Кадр миссии](../rendering/mission-frame.md)

## 4. Навигация зоны и движение

Ключи повторных запросов, бюджет кадра и сценарий проверки вступительного дракона описаны
в [поиске пути Nav64](../engine/navigation-queries.md).

1. [CWorldServer::NewZone](../../Game/World/WorldServer.cpp#L3374) вызывает `LoadMainMob → NavigationWorld::Scene`
   (3434, 3578). После `FinishZoneLoading` успешный `ZoneIce::Load` обходит обычный вызов
   [NavigationWorld::Load](../../Game/AI/NavigationWorld.cpp#L87). Если оба вернули false, вход в зону прерывается (3440). Для восстановления слота проверить отдельный
   путь [Game/Save/SaveSlot.cpp:389, 467](../../Game/Save/SaveSlot.cpp#L389).
2. [CWorldServer](../../Game/World/WorldServer.h#L83) содержит `CAIMap`, а [CAIMap](../../Game/AI/aiMap.h#L490) —
   `NavigationWorld`. Здесь живут сетки, незавершённые поиски и кэш отказов. Положение опоры хранится
   в `unit->navLocation`. [CAIMap::NavRoute](../../Game/AI/aiMap.cpp#L2197) вызывает
   [NavigationWorld::Find](../../Game/AI/NavigationWorld.cpp#L631), который в общей ветви выбирает сетку,
   готовит запрос и вызывает `Navigation::Find` (726). Только `Complete` проходит проверку в `NavRoute`.
3. Исполнение движения проверять отдельно в [UnitServerMotion.cpp](../../Game/Units/UnitServerMotion.cpp).
   `CUnitServer::L1ExecMove` передаёт путь и счётчик ожидания в `NavigationWorld::Move`.

**Что измерить.** Сопоставить `world.new_zone`, загрузку Nav64, `NavigationPath` и `MoveCollisions` по зоне,
ID юнита, кадру и тику. В [Game/World/WorldServer.cpp:986–987](../../Game/World/WorldServer.cpp#L986)
`Navigation().Advance()` выполняется до начала `CorePerf::WorldSegment`. Его длительность снять отдельно.

В [Game/AI/NavigationWorld.cpp:700–732](../../Game/AI/NavigationWorld.cpp#L700) совпавший отказ может вернуться
без нового поиска. Для кэшируемых результатов срок задан как `GetTickCount64() + 1500` мс. Проверить повторный
приказ до и после истечения срока и при смене поколения сетки. Отдельно считать `Updating` при грязных объектах (653) и при поиске с бюджетом на кадр (705–727). По одному
`false` из `NavRoute` нельзя заключить,
что цель недостижима.

## 5. Скрипты карты и Lua мода

**MOB.** При `!bSkipScript && !objectsOnly` [Game/World/ObjectDBReader.cpp:143–146](../../Game/World/ObjectDBReader.cpp#L143)
передаёт текст в `theWorldServer.script.LoadText` и пишет результат разбора в событие `MOB script parsed`.
При загрузке состояния зоны есть отдельный вход
[LoadScriptFromMOB](../../Game/World/WorldServer.cpp#L3702), очищающий основной скрипт перед загрузкой.
[CScript::LoadText](../../Game/Scripting/Script.cpp#L3161) вызывает `ParseText` и при наличии мирового потока и флага
`bRun` ставит его на отложенное выполнение. Сервер хранит `script` и `scriptTemp`
([Game/World/WorldServer.h:84](../../Game/World/WorldServer.h#L84)). Каждый [CScript::Segment](../../Game/Scripting/Script.cpp#L3026)
проверяет `bLoaded`, обходит потоки и сценарии, обновляет ссылки глобальных переменных.

В [Game/World/WorldServer.cpp:1036–1039](../../Game/World/WorldServer.cpp#L1036) основной скрипт получает шаг при
`bCanRunScript || bForceScriptRun`, временный вызывается независимо от этого условия. Сравнить области
`CorePerf::Script` и `ScriptTemp`, число активных потоков и первый тик после загрузки зоны с принудительным
шагом и без него. Время разбора текста учитывать отдельно.

**Lua.** [Game/Modding/ModRuntime.cpp:59–63, 110–116](../../Game/Modding/ModRuntime.cpp#L110) задаёт порядок
`Host → CModPackage::Load → Session → CModPackage::InitializeScript → ResetRuntimeState`.
Пакет хранит `lua_State`, сессия публикует текущий пакет через `current`.
[Game/Modding/ModPackage.cpp:173–184](../../Game/Modding/ModPackage.cpp#L173) выбирает `LuaMainScriptPath` из `ai.reg`
с базовым значением `main.lua`, создаёт VM и загружает модули. Затем идут `ModLua::Register`,
`luaL_loadbuffer → Call(0,0) → ModLua::InstallFactories` (212–235).

**Обход совместимости.** [Game/Modding/ModPackage.cpp:225–235](../../Game/Modding/ModPackage.cpp#L225) ищет в тексте
`local DualAnims = {` и `function GetDualAnims(`. При совпадении в буфер перед компиляцией вставляется
построение отсутствующего индекса `TableIndexes.DualAnims`. Файл на диске сохраняется. Изменение пробелов
может отключить вставку, повторный якорь функции при совпадении условий вызывает исключение. На Дежавю 0.12
проверить выбранный файл, срабатывание вставки и доступность индекса. Время загрузки пакета, компиляции
и первого исполнения Lua снять раздельно.

## Границы и пробный перенос

Сопоставление с [планом рефакторинга](refactoring.md) описывает целевое дерево. Текущие проекты сохраняются.

| Целевая область                        | Где проходит граница сегодня                                                                                                                                                                            |
|----------------------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `Engine` и `Game/Networking`           | Цикл и часы в GameMain. Сервер и клиент обрабатывают сообщения, но внутри их сегментов также живут правила мира и обновление сцены. Перенос обоих классов целиком в Networking смешает эти обязанности. |
| `Rendering`                            | Экран отдаёт сцену через GameMain и CDX11 фасаду. Выделение RendererAdapter и смена поставщика остаются предложениями.                                                                                  |
| `Game/AI`, `Game/World` и `Navigation` | Приказ и исполнение принадлежат игровой стороне. NavigationWorld соединяет юнитов и правила мода с запросом к сетке. NavBake готовит данные отдельно.                                                   |
| `Scripting` и `Game/Modding`           | Язык MOB и исполнение CScript связаны с сервером. Загрузка Lua и регистрация API привязаны к пакету мода.                                                                                               |

**Предложение для первого переноса** — четыре файла `Game/Media/VideoPlayer.{cpp,h}` и `Game/Media/VideoAudio.{cpp,h}`
в `src/Engine/Video/` внутри того же проекта. Цель — проверить смену путей для связанной пары декодирования
и звука без изменения цикла, форматов или интерфейса воспроизведения. Оба .cpp используют заголовки пары.
Внешний вход [MoviePlayback.h:2](../../Game/Media/MoviePlayback.h#L2) остаётся на месте.

До переноса нужны воспроизводимая сборка и контрольный запуск по [стратегии тестирования](../testing/strategy.md).
Зафиксировать воспроизведение одного ролика со звуком до конца, пропуск и возврат в меню. Проверить
[EI_Rebuild.vcxproj:128–131](../../EI_Rebuild.vcxproj#L128), фильтры, PCH `StdAfx.h`, пути поиска заголовков,
особенно [VideoAudio.cpp:24](../../Game/Media/VideoAudio.cpp#L24) с относительным путём к miniaudio,
генерацию compile_commands.json и сценарии упаковки. После переноса повторить чистую сборку, сверить
предупреждения, индексацию CLion, состав поставки и те же сценарии с Logs64. Перенос пока не выполнен.
