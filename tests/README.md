# Проверки

Все команды запускай из корня репозитория. Выходную папку указывай вне каталога сборки.

| Папка | Что проверяет | Как запускать |
|---|---|---|
| `engine` | Ресурсы, владение предметами, геймпад, физика, диагностика, таймеры | `check-*.ps1 -OutputDirectory <папка>` |
| `renderer` | Функции рендера из `external/owned-renderer` | `check-*.ps1 -OutputDirectory <папка>` |
| `render-adapter` | Связь игры с рендером, код из `Game/OwnedRender` | Проекты `*Check.vcxproj` через MSBuild |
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

## Известные ограничения

В `render-adapter` 14 из 15 проектов настроены на Win32, а рендер собирается только в x64.

- `E1DeviceCheck`, `E1TerrainCheck`, `HostPathsCheck`, `NeighbourTerrainCheck` и `ResourceMappingCheck` остановит проверка
  платформы в `OwnedRenderer/Renderer.props`.
- `E1FigureSourcesCheck`, `E1SceneCheck` и `E1SkeletonSourcesCheck` требуют 32-битную `OwnedRenderer.lib`.
- `E2Check.cpp`, `E3InputCheck.cpp` и `E4CampCheck.cpp` не входят ни в один проект.
