# Входы локальной сборки

Сценарий [build-local.ps1](../../tools/build-local.ps1) ожидает каталог deps рядом с клоном. Точные имена и состав файлов
проверяет [prepare-worktree.ps1](../../tools/prepare-worktree.ps1). Исходники и лицензии перечислены в [THIRD_PARTY.md](../../THIRD_PARTY.md).

| Назначение                                    | Путь относительно deps                                             |
|-----------------------------------------------|--------------------------------------------------------------------|
| Готовый PhysX со списком SHA256SUMS           | physx/5.13.0/sdk                                                   |
| FFmpeg, DLL, заголовки и импортные библиотеки | ffmpeg/9.0.2/x64                                                   |
| DLSS                                          | dlss-sdk/v310.9.16                                                 |
| FidelityFX                                    | fidelityfx-sdk/2.4.0                                               |
| DirectX 12 Agility и DXC                      | agility-sdk/1.620.2 и dxc/1.9.2609                                 |
| NVAPI и RTXDI                                 | nvapi/70d337db и rtxdi/3.2.0 с подкаталогами закреплённых коммитов |
| glTF и сжатие                                 | cgltf/v1.15 и zstd/v1.5.7                                          |

Для пересборки PhysX используются CUDA 13.5.0, CMake 4.5.0 и Ninja 1.13.2 из [описания SDK](../../tools/physx/sdk-lock.json). NVCC должен сохранить среду MSVC 14.44 через
--use-local-env. [Рецепт FFmpeg](../../tools/ffmpeg/README.md) описывает подготовку видеобиблиотек. LuaJIT, DirectXTex, DirectXTK и Recast входят в дерево исходников.

Состояние старых зависимостей и план избавления от ручной подготовки: [старые зависимости](../research/old-dependencies.md).

Для анализа в CLion выбери локально сгенерированный compile_commands.json и выполни **Load Compilation Database Project**. Локальные абсолютные пути в этой базе зависят
от машины. Для сборки используй [команду проекта](../../BUILD.md).

Диагностическая утилита [resolve-pdb.cpp](../../tools/resolve-pdb.cpp) пока привязана к DLL DIA SDK от VS 2022 Build Tools. Она не входит в локальную сборку движка.
