# Инструменты

Всё запускается из корня репозитория. Новый инструмент сначала запиши сюда: зачем он и как его запустить.
Разовый скрипт под одну задачу в репозиторий не клади.

## Каждый день

| Инструмент | Зачем | Запуск |
|---|---|---|
| `test-game.cmd` | Собрать, поставить в игру и запустить. [Ключи](../docs/testing/test-game.md) | `tools\test-game.cmd` |
| `build-local.cmd` | Только собрать. [Сборка](../BUILD.md) | `tools\build-local.cmd` |
| `test-unit` | Модульные тесты игры. [Описание](../docs/testing/unit-tests.md) | `tools\test-unit.cmd`, на Mac `tools/test-unit.sh` |
| `AssetToolbox` | Собрать и проверить данные `Assets/`, карточка врага, посмотреть карту или архив мода. [Описание](AssetToolbox/docs/README.md) | `dotnet run --project tools/AssetToolbox -- команда` |

## Проверить без Windows

| Инструмент | Что ловит | Запуск |
|---|---|---|
| `check-repo.py` | Битые ссылки в документах, кодировку, смешанные концы строк, русский текст в обычных строках игры, файлы, забытые в проекте, личные пути. Несколько секунд | `python3 tools/check-repo.py`, с `--changed` только изменённое |
| `check-clang.py` | Ошибки C++ с настоящими заголовками Windows. [Описание](../docs/testing/clang-check.md) | `python3 tools/check-clang.py --changed` |

## Разобрать сыгранное

| Инструмент | Зачем | Запуск |
|---|---|---|
| `journal.py` | Журнал игры: что было не так, где и у кого. [Навигация в журнале](../docs/engine/navigation-journal.md) | `python3 tools/journal.py <журнал или папка Logs64>` |
| `f11-summary.ps1` | Сводка по кадру F11 и сравнение двух кадров. [Захват F11](../docs/testing/f11-capture.md) | `tools\f11-summary.ps1 <кадр> [второй кадр]` |

## Модели и текстуры

| Инструмент | Зачем |
|---|---|
| `character-export` | Экспорт персонажа из Blender. [Описание](../docs/assets/character-export.md) |
| `fig-to-skn.cpp`, `skn-tool-support.cpp` | Старая модель FIG/BON в SKN. [Формат](../docs/formats/skn-format.md) |
| `skn_texpack` | Упаковка текстур для SKN. [Описание](skn_texpack/README.md) |
| `model-check.cpp` | Проверка GLB тем же кодом, что в игре, проект `EIRebuild64ModelCheck` |

## Части сборки, отдельно не запускаются

| Файл | Зачем |
|---|---|
| `prepare-worktree.ps1`, `build-io.ps1`, `sdk-files.ps1` | Раскладывают зависимости из `deps` |
| `build-renderer-resources.ps1`, `build-dxil.ps1`, `shader-build.ps1` | Шейдеры и ресурсы рендера |
| `stale-objects.ps1` | Удаляет устаревшие `.obj`, если менялись заголовки |
| `ASan.props`, `Tracy.props`, `DirectXStatic.props` | Ключи сборки `-ASan` и `-Tracy`, статический DirectX |
| `TaskCache.targets` | Остаток удалённого `build-task.ps1`, ничего не делает. Подключён в четырёх проектах, убрать при следующей правке их файлов: сама правка вызовет долгую пересборку шейдеров |
| `luajit`, `physx`, `ffmpeg` | Рецепты сборки библиотек |
