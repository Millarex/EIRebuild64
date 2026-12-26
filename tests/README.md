# Проверки

Все команды запускай из корня репозитория. Выходную папку указывай вне каталога сборки.

| Папка | Что проверяет | Как запускать |
|---|---|---|
| `unit` | Расчёты и навигацию без игры, [описание](../docs/testing/unit-tests.md) | `tools\test-unit.cmd`, на Mac `tools/test-unit.sh` |
| `assets` | Данные из `Assets/`: значения, слои, ошибки, установка в мод. Нужен .NET SDK 10 | `dotnet test tests/assets` |
| `engine` | Ресурсы, владение предметами, геймпад, физика, диагностика, таймеры | `check-*.ps1 -OutputDirectory <папка>` |
| `renderer` | Функции рендера из `external/owned-renderer` | `check-*.ps1 -OutputDirectory <папка>` |
| `render-adapter` | Связь игры с рендером, код из `Game/OwnedRender` | [Описано ниже](#проверки-render-adapter) |
| `tooling` | Скрипты сборки из `tools` | `test-*.ps1 -FixtureRoot <новая папка>`, `test-kit-inputs.py --scratch <папка>`, `check-sdk-files.ps1` |

Файлы `.cpp` без одноимённого `.ps1` собираются вручную. Команды для части из них есть в
[стратегии тестирования](../docs/testing/strategy.md) и [описании захвата F11](../docs/testing/f11-capture.md).

Для локальной Release x64 проверки `check-audit-fixes.ps1`, `check-owner-membership.ps1`,
`check-diagnostics-off.ps1` и `check-physics-fx.ps1` принимают `-PreparedRoot <корень подготовленного клона>`.
Используй каталог с выходами `tools\build-local.cmd` той же ревизии. Для аудита дополнительно
обязателен `-ModConfig` с настоящим `config.reg` мода, а `-ResourcePaths` может указать
архивы для проверки. `-SourceCases` у физики подключает дополнительные закрытые сравнения.

## Что лежит в других местах

- `PhysicsFxRenderCheck.vcxproj` остаётся в корне. Он импортирует `EI_Rebuild.vcxproj`, а MSBuild считает пути
  импортированных файлов от папки запускаемого проекта. Исходник лежит в `engine`.
- `Game/**/Mod*Check.inl` входят в код игры и подключаются из него.
- `EIRebuild64ModelCheck`, `ScriptCheck` и `tools/validate-save.cpp` — инструменты для ресурсов, скриптов и сохранений.
- `tools/check-environment-renderer.py` — шаг повторного использования шейдеров, его вызывает `tools/reuse-renderer-shaders.py`.

## Проверки render-adapter

Рендер вызывает функции игры, поэтому одной `OwnedRenderer.lib` для сборки большинства проверок мало. Такие проверки
собираются вместе с кодом игры. Сначала собери игру через `build-local.cmd`, затем запусти проверку из PowerShell 7:

```powershell
tests/render-adapter/run-host-check.ps1 E1SceneCheck
```

Скрипт добавляет к `EI_Rebuild.vcxproj` файл `HostCheck.targets`, собирает `out/x64/Release/checks/<имя>.exe` и запускает его.
После проверки обычная сборка игры заново выполнит линковку.

| Проверка | Аргументы | Прошла под Wine |
|---|---|---|
| `E1DeviceCheck`, `E1SceneCheck`, `E1TextLifetimeCheck`, `E1WorldCheck` | нет | да |
| `E2Check`, `E2LoadRevealCheck`, `E3InputCheck`, `E4CampCheck` | нет | да |
| `HostPathsCheck` | пустая папка | да |
| `E1TerrainCheck` | файл карты | нет, нужны ресурсы игры |
| `E1FigureSourcesCheck`, `E1SkeletonSourcesCheck` | архив моделей | нет, нужны ресурсы игры |
| `NeighbourTerrainCheck` | карта `.mpr`, затем архивы текстур | нет, нужны ресурсы игры |

Остальные проверки не зависят от игры и собираются своими проектами:

```powershell
MSBuild tests/render-adapter/E2FrameTimingCheck.vcxproj /p:Configuration=Release /p:Platform=x64
```

| Проверка | Аргументы | Прошла под Wine |
|---|---|---|
| `StartupPathsCheck`, `E2TerrainAnimationCheck` | нет | да |
| `E2FrameTimingCheck` | `--diagnostics`, иначе замеры отключены | да |
| `E1NoticesCheck` | папка для журнала | да |
| `ResourceMappingCheck` | путь нового файла | нет, Wine иначе выдаёт путь отображённого файла |

## Известные ограничения

Таблицы выше описывают прогоны под Wine. На Windows x64 в [этапе B](../docs/specs/007-b-windows-result.md)
прошли восемь проверок без игровых входов, HostPathsCheck, NeighbourTerrainCheck с обоими архивами
и пять самостоятельных проектов. Три проверки с ресурсами завершились ошибкой.

| Проверка               | Расхождение с реализацией                                                               |
|------------------------|-----------------------------------------------------------------------------------------|
| E1TerrainCheck         | Ожидается LOD 2, но при нулевой дистанции скрытия выбирается LOD 0.                     |
| E1FigureSourcesCheck   | Ожидаются разные ключи контейнеров, хотя одинаковые имя и байты допускают общий ресурс. |
| E1SkeletonSourcesCheck | Ожидается отказ для NaN, хотя декодер BON заменяет значение нулём.                      |

Эти условия существовали до чистки. Контрольного прогона на старой ревизии нет.
[Решение ревью и следующие проверки](../docs/specs/007-b-windows-result.md#решение-ревью).
