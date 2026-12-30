# Локальная сборка форка (Release x64)

## Новый компьютер

Нужны 64-разрядная Windows 10 или 11, Visual Studio 2026, клон репозитория и папка `deps` рядом с ним.

### 1. Visual Studio

Поставь [Visual Studio 2026](https://visualstudio.microsoft.com/) с рабочей нагрузкой «Разработка классических приложений на C++»
(Desktop development with C++). В ней должен быть отмечен Windows 11 SDK 10.0.26100.

Проект собирается компилятором 14.44 из набора 2022 года. Он ставится внутрь Visual Studio 2026, отдельная Visual Studio 2022
не нужна. В Visual Studio Installer нажми «Изменить», открой «Отдельные компоненты», введи в поиске `14.44` и отметь:

- `MSVC v143 - VS 2022 C++ x64/x86 build tools (v14.44-17.14)`;
- `C++ v14.44 (17.14) ATL for v143 build tools (x86 & x64)`;
- `C++ v14.44 (17.14) MFC for v143 build tools (x86 & x64)`.

В русском установщике названия могут быть переведены, ищи по номеру. MFC по умолчанию не отмечен. Компоненты «Latest» вместо
14.44 не подойдут. PowerShell ставить не надо: сборка берёт установленный PowerShell 7, а без него встроенный в Windows 5.1.

[Данные игры](docs/architecture/game-data.md) собирает .NET SDK 10. Если его нет, `tools\test-game.cmd` сам скачает его в `dependencies/dotnet`.

### 2. Папки

```text
C:\GameDev\
  EIRebuild64\   клон репозитория
  deps\          библиотеки, в Git не хранятся
```

Общая папка может быть любой, важно, чтобы `deps` лежала рядом с клоном.

### 3. Библиотеки

**Самый простой путь — скопировать всю папку `deps` с компьютера, где проект уже собирается.** Держи её копию в надёжном месте.
Тогда остаток этого раздела не нужен.

Если копии нет, собери `deps` заново. Версии менять нельзя: скрипты ищут именно эти папки. Архивы распаковывай так, чтобы
указанный файл оказался по указанному пути.

| Папка в `deps` | Откуда | Файл для проверки | Как положить |
|---|---|---|---|
| `dlss-sdk/v310.9.16` | [NVIDIA DLSS v310.9.16](https://github.com/NVIDIA/DLSS/tree/v310.9.16) | `include/nvsdk_ngx.h` | Содержимое репозитория без внешней папки |
| `nvapi/70d337db` | [NVAPI, коммит 70d337db](https://codeload.github.com/NVIDIA/nvapi/zip/70d337db9186e968eab622f7e786de7e437faf3d) | `nvapi-70d337db9186e968eab622f7e786de7e437faf3d/nvapi.h` | Как в архиве, вместе с папкой |
| `rtxdi/3.2.0` | [RTXDI, коммит b67f61cd](https://codeload.github.com/NVIDIA-RTX/RTXDI-Library/zip/b67f61cd0bfa6792acbf5429bb29a68ee5cdd808) | `RTXDI-Library-b67f61cd0bfa6792acbf5429bb29a68ee5cdd808/Include/Rtxdi/RtxdiParameters.h` | Как в архиве, вместе с папкой |
| `agility-sdk/1.620.2` | [DirectX 12 Agility SDK 1.620.2](https://www.nuget.org/packages/Microsoft.Direct3D.D3D12/1.620.2) | `build/native/bin/x64/D3D12Core.dll` | Переименуй `.nupkg` в `.zip` и распакуй |
| `dxc/1.9.2609` | [DXC 1.9.2609, `dxc_2026_09_29.zip`](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2609) | `bin/x64/dxc.exe` | Как в архиве |
| `cgltf/v1.15` | [cgltf 1.15](https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.zip) | `cgltf.h` | Содержимое без внешней папки |
| `zstd/v1.5.7` | [zstd 1.5.7](https://github.com/facebook/zstd/releases/tag/v1.5.7), `zstd-1.5.7.tar.gz` | `lib/zstd.h` | Содержимое без внешней папки |
| `fidelityfx-sdk/2.4.0` | Скачает команда ниже | `signedbin/amd_fidelityfx_loader_dx12.dll` | Само |
| `physx/5.13.0/sdk` | Соберут команды ниже | `SHA256SUMS` | Само |
| `ffmpeg/9.0.2/x64` | [Рецепт FFmpeg](tools/ffmpeg/README.md) | `bin/avcodec-63.dll` | Скопируй результат рецепта |

**PhysX и FidelityFX.** Только для этого шага нужен PowerShell не старше 7.6.10: `winget install Microsoft.PowerShell`.
Из корня клона:

```powershell
New-Item ..\RULES.md -ItemType File
pwsh -ExecutionPolicy Bypass -File tools\physx\fetch-dependencies.ps1 -ProjectRoot ..
pwsh -ExecutionPolicy Bypass -File tools\physx\build.ps1 -ProjectRoot ..
```

Пустой `RULES.md` рядом с клоном — метка, по которой скрипт узнаёт общую папку. Если файл уже есть, первую команду пропусти.
Вторая команда скачивает FidelityFX, PhysX, части CUDA 13.5.0, CMake и Ninja в `deps` и сверяет контрольные суммы. В систему
она ничего не ставит. Третья собирает PhysX.

**FFmpeg.** Поставь [MSYS2](https://www.msys2.org/) с `make`, `diffutils` и `nasm` и выполни [рецепт](tools/ffmpeg/README.md).
Готовую папку `dependencies/ffmpeg/9.0.2/x64` скопируй из клона в `deps/ffmpeg/9.0.2/x64`.

### 4. Проверка и сборка

```powershell
.\tools\build-local.cmd -Check
.\tools\build-local.cmd
```

Первая команда ничего не собирает: она проверяет компилятор и `deps` и называет первый недостающий файл. Вторая собирает игру.
Чтобы сразу поставить сборку в тестовую копию игры и запустить, используй [test-game.cmd](docs/testing/test-game.md). Сама игра
с модом в репозиторий не входит.

Инструкция составлена по скриптам сборки, на чистом компьютере целиком ещё не пройдена.

## Диагностический режим Tracy

Из корня форка выполните `.\tools\build-local.cmd -Tracy -Check` для проверки уже установленных зависимостей или `.\tools\build-local.cmd -Tracy` для сборки. При первом
запуске сборка загружает клиент Tracy 0.15.0 в dependencies и проверяет SHA256 архива. Профилировщик подключается вручную к 127.0.0.1, стандартный порт 8086.
Автообнаружение отключено. См. [протокол проверки](docs/testing/strategy.md#диагностика-кадра).

Обычная команда без -Tracy исключает клиент. Оба режима используют один каталог Release. Сохраняйте пары EXE и PDB для прежних трасс до переключения режима. Сборка не
обновляет установку в Tests автоматически.

## Обычная сборка

Из корня EIRebuild64 в терминале CLion или PowerShell

```powershell
.\tools\build-local.cmd
```

Для проверки без компиляции используй `.\tools\build-local.cmd -Check`. Проверка читает настройки основного проекта и
прямых ссылок MSBuild, проверяет локальные входы и SHA-256 подготовленного PhysX. Она не проверяет компиляцию, линковку
или запуск.

Ключ `-NavBake` после игры собирает ещё и NavBake, который пересчитывает карты проходимости. `test-game.cmd` добавляет его сам, когда карты
устарели. Ключи можно сочетать, список хранится только в `build-local.ps1`, неизвестный ключ останавливает сборку с ошибкой.

Ключ `-ASan` собирает игру с AddressSanitizer в отдельные папки `out/x64/ASan` и `out/obj/x64/ASan`. Ставит и запускает её
[test-game.cmd -ASan](docs/testing/test-game.md#проверка-памяти). С `-Tracy` и `-NavBake` он не сочетается.

Что поставить и что положить в `deps`, описано в разделе [«Новый компьютер»](#новый-компьютер).

Сборка берёт установленный PowerShell 7, а если его нет, встроенный в Windows 5.1. Свой путь можно указать
в EI_POWERSHELL. PowerShell из приложения Codex сборка не использует. Какой PowerShell и какой компилятор выбраны,
видно в начале вывода. Системные настройки не меняются.

Состав `deps` проверяет [prepare-worktree.ps1](tools/prepare-worktree.ps1). Локальная команда копирует зависимости в игнорируемые
каталоги, собирает EI_Rebuild.vcxproj с проектными ссылками и не пересобирает PhysX.

Цель — `out/x64/Release/EI_Rebuild/EIRebuild64.exe`. После проверки входов журналы пишутся в `out/logs/`. Повторный
запуск пересобирает только изменившееся. Что изменилось, решает MSBuild по своим журналам, а перед ним
[stale-objects.ps1](tools/stale-objects.ps1) удаляет объектные файлы старше их исходников и заголовков. Без этого 28.12.2026 игра
собралась без ошибок и упала в главном меню: журналы MSBuild не знали о заголовках трёх файлов, и один из них искал ИИ врага по старому
месту в памяти. Запуск MSBuild или сборка из среды в обход команды такой защиты не имеют. Упаковка игры, отдельный NavBake и запуск не входят в команду.
Сборку с установкой в тестовую копию и запуском выполняет [test-game.cmd](docs/testing/test-game.md).

См. [сведения о зависимостях](docs/build/dependencies.md)
и [исходный процесс сборки задания](docs/archive/task-build.md). Для локальной сборки инфраструктура заданий не нужна.
