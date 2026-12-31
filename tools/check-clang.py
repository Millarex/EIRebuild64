#!/usr/bin/env python3
"""Проверяет код игры компилятором clang без Windows: синтаксис, типы и подключения заголовков.

Ничего не собирает и не заменяет сборку MSVC. Как пользоваться: docs/testing/clang-check.md.
"""
import argparse
import concurrent.futures
import html
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.join(REPO, 'dependencies', 'clang-check')
SDK = '10.0.22621.0'
NUGET = 'https://api.nuget.org/v3-flatcontainer/'
PHYSX = '7d6f6ac8b83e1610bdf715f1f2f1d6b718aee586'

# Пакеты NuGet читаются по частям: из 850 МБ нужны только заголовки.
PACKAGES = (
    (NUGET + 'visualcpptools.community.vs2017layout/14.11.25547/visualcpptools.community.vs2017layout.14.11.25547.nupkg',
     (('lib/native/include/', 'vc'), ('lib/native/atlmfc/include/', 'mfc'))),
    (NUGET + 'microsoft.windows.sdk.cpp/10.0.22621.3233/microsoft.windows.sdk.cpp.10.0.22621.3233.nupkg',
     tuple(('c/Include/%s/%s/' % (SDK, part), 'sdk/' + part) for part in ('ucrt', 'um', 'shared', 'winrt'))),
)
ARCHIVES = (
    ('https://codeload.github.com/microsoft/STL/tar.gz/refs/tags/vs-2022-17.8', (('stl/inc/', 'stl'),)),
    ('https://codeload.github.com/NVIDIA-Omniverse/PhysX/tar.gz/' + PHYSX, (('physx/include/', 'physx'),)),
    ('https://codeload.github.com/FFmpeg/FFmpeg/tar.gz/refs/tags/n9.0.2',
     tuple(('lib%s/' % part, 'ffmpeg/lib' + part) for part in ('avcodec', 'avformat', 'avutil', 'swscale', 'swresample'))),
)
# Рендер подключает cgltf по пути от корня репозитория, на Windows его кладёт prepare-worktree.ps1.
CGLTF = ('https://raw.githubusercontent.com/jkuhlmann/cgltf/v1.15/cgltf.h', os.path.join(REPO, 'dependencies', 'cgltf', 'v1.15', 'cgltf.h'))

# Заголовки MSVC и MFC взяты из 2017 года, а STL из 2022. Здесь объявлено то, чего не хватает старой части.
COMPAT = '''#pragma once
#define _CRT_SATELLITE_1
#define _CRT_SATELLITE_2
#define _CRT_SATELLITE_USE_ONLY
#define _CRT_SATELLITE_CODECVT_IDS
#define _CRT_SATELLITE_CODECVT_IDS_NOIMPORT
#define _NOEXCEPT noexcept
#define _EMPTY_ARGUMENT
#define _HAS_NODISCARD 1
#define _NODISCARD [[nodiscard]]
#define _HAS_CXX17 (_MSVC_LANG>=201703L)
#define _HAS_CXX20 0
#define _HAS_CXX23 0
#define _MSVC_CONSTEXPR
#define _VCRT_EXPORT_STD
#if defined(__cplusplus) && _HAS_CXX17
#undef __STDCPP_DEFAULT_NEW_ALIGNMENT__
#define __STDCPP_DEFAULT_NEW_ALIGNMENT__ 16ull
namespace std{enum class align_val_t:decltype(sizeof(0)){};}
void* __cdecl operator new(decltype(sizeof(0)),std::align_val_t);
void __cdecl operator delete(void*,std::align_val_t) noexcept;
void __cdecl operator delete(void*,decltype(sizeof(0)),std::align_val_t) noexcept;
#endif
'''

WARNINGS = ('shorten-64-to-32', 'pointer-to-int-cast', 'int-to-pointer-cast', 'format', 'uninitialized',
            'sometimes-uninitialized', 'return-type', 'delete-non-abstract-non-virtual-dtor', 'self-assign',
            'self-assign-field', 'array-bounds', 'mismatched-new-delete', 'return-stack-address', 'literal-conversion',
            'constant-conversion', 'non-pod-varargs', 'tautological-compare', 'dangling-else')


# Заголовки SDK, которые скрипт не скачивает. Файлы с ними проверяет только сборка на Windows.
MISSING_SDK = re.compile(r"'(zstd|nvapi|nvsdk_ngx\w*|ffx_\w+)\.h' file not found")


class RemoteFile(io.RawIOBase):
    """Файл по HTTP с чтением кусками. Нужен, чтобы не скачивать пакет целиком."""
    BLOCK = 1 << 20

    def __init__(self, url):
        self.url, self.at, self.blocks, self.received = url, 0, {}, 0
        with urllib.request.urlopen(urllib.request.Request(url, method='HEAD')) as reply:
            self.size = int(reply.headers['Content-Length'])

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.at

    def seek(self, offset, whence=0):
        self.at = offset + (0, self.at, self.size)[whence]
        return self.at

    def block(self, index):
        if index not in self.blocks:
            first = index * self.BLOCK
            last = min(first + self.BLOCK, self.size) - 1
            request = urllib.request.Request(self.url, headers={'Range': 'bytes=%d-%d' % (first, last)})
            with urllib.request.urlopen(request) as reply:
                if reply.status != 206:
                    raise OSError('Сервер не отдаёт файл по частям: ' + self.url)
                data = reply.read()
            if len(data) != last - first + 1:
                raise OSError('Загрузка оборвалась: ' + self.url)
            self.received += len(data)
            if len(self.blocks) > 16:
                self.blocks.pop(next(iter(self.blocks)))
            self.blocks[index] = data
        return self.blocks[index]

    def readinto(self, buffer):
        count = min(len(buffer), self.size - self.at)
        if count <= 0:
            return 0
        index, skip = divmod(self.at, self.BLOCK)
        part = self.block(index)[skip:skip + count]
        buffer[:len(part)] = part
        self.at += len(part)
        return len(part)


def target(name, rules, root):
    """Путь, куда распаковать файл, или None, если он не нужен."""
    for prefix, folder in rules:
        if name.startswith(prefix) and not name.endswith('/'):
            relative = name[len(prefix):]
            if '..' in relative.split('/') or relative.startswith('/'):
                raise ValueError('Недопустимый путь в архиве: ' + name)
            return os.path.join(root, folder, *relative.split('/'))
    return None


def save(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as file:
        file.write(data)


def patch(path, *changes):
    with open(path, encoding='latin-1', newline='') as file:
        text = file.read()
    for pattern, replacement in changes:
        text = re.sub(pattern, replacement, text)
    with open(path, 'w', encoding='latin-1', newline='') as file:
        file.write(text)


def overlay(folder):
    """Заголовки Windows подключаются в разном регистре. Clang ищет их через эту таблицу."""
    entries = []
    for entry in sorted(os.scandir(folder), key=lambda item: item.name):
        if entry.is_dir():
            entries.append({'name': entry.name, 'type': 'directory', 'contents': overlay(entry.path)})
        else:
            entries.append({'name': entry.name, 'type': 'file', 'external-contents': entry.path})
    return entries


def setup():
    temporary = ROOT + '.part'
    shutil.rmtree(temporary, ignore_errors=True)
    received = 0
    for url, rules in PACKAGES:
        print('Загружаю заголовки из', url.rsplit('/', 1)[1], flush=True)
        remote = RemoteFile(url)
        with zipfile.ZipFile(remote) as package:
            for item in sorted(package.infolist(), key=lambda entry: entry.header_offset):
                path = target(item.filename, rules, temporary)
                if path:
                    save(path, package.read(item))
        received += remote.received
    for url, rules in ARCHIVES:
        print('Загружаю заголовки из', url.split('/', 3)[3], flush=True)
        with urllib.request.urlopen(url) as reply:
            data = reply.read()
        received += len(data)
        with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as archive:
            for item in archive:
                path = target(item.name.partition('/')[2], rules, temporary)
                # Из FFmpeg нужны только .h, у заголовков STL нет расширения.
                if path and item.isfile() and (path.endswith('.h') or '/FFmpeg/' not in url):
                    save(path, archive.extractfile(item).read())
    if not os.path.exists(CGLTF[1]):
        with urllib.request.urlopen(CGLTF[0]) as reply:
            save(CGLTF[1], reply.read())
    save(os.path.join(temporary, 'ffmpeg/libavutil/avconfig.h'),
         b'#define AV_HAVE_BIGENDIAN 0\n#define AV_HAVE_FAST_UNALIGNED 1\n')
    save(os.path.join(temporary, 'compat.h'), COMPAT.encode())
    # Старые заголовки PPL написаны до C++17.
    for name in os.listdir(os.path.join(temporary, 'vc')):
        if name.startswith('ppl') or name.startswith('concrt'):
            patch(os.path.join(temporary, 'vc', name), (r'_THROW\(([\w:]+), ?([^)]*)\)', r'throw \1(\2)'), ('_EMPTY_ARGUMENT', ''))
    shutil.rmtree(ROOT, ignore_errors=True)
    os.rename(temporary, ROOT)
    size = sum(os.path.getsize(os.path.join(base, name)) for base, _, names in os.walk(ROOT) for name in names)
    print('Готово. Загружено %d МБ, на диске %d МБ: %s' % (received >> 20, size >> 20, ROOT))


def prepare():
    """Файлы, которые зависят от пути к репозиторию. Папку можно переносить."""
    # Сборка LuaJIT создаёт luajit.h из шаблона, для проверки достаточно самого шаблона.
    source = os.path.join(REPO, 'third_party', 'luajit', 'src')
    local = os.path.join(ROOT, 'local')
    with open(os.path.join(source, 'luajit_rolling.h'), encoding='utf-8') as file:
        text = '\n'.join(line for line in file.read().split('\n') if not line.startswith('#error'))
    save(os.path.join(local, 'luajit.h'), text.encode())
    # На Linux регистр имени важен, поэтому StdAfx.h указывает на stdafx.h.
    save(os.path.join(local, 'StdAfx.h'), ('#include "%s"\n' % os.path.join(REPO, 'stdafx.h').replace('\\', '/')).encode())
    # Сборка кладёт библиотеку JSON в папку nlohmann.
    shutil.copytree(os.path.join(REPO, 'SDKs', 'JSON'), os.path.join(local, 'nlohmann'), dirs_exist_ok=True)
    folders = [os.path.join(ROOT, name) for name in ('stl', 'vc', 'mfc', 'sdk/ucrt', 'sdk/um', 'sdk/shared', 'sdk/winrt')]
    table = {'version': 0, 'case-sensitive': 'false',
             'roots': [{'name': folder, 'type': 'directory', 'contents': overlay(folder)} for folder in folders]}
    save(os.path.join(ROOT, 'case.yaml'), json.dumps(table).encode())
    return folders


def compiler(name):
    names = [name] if name else [os.environ.get('CLANG'), '/opt/homebrew/opt/llvm/bin/clang', '/usr/local/opt/llvm/bin/clang',
                                 'clang', 'clang-20', 'clang-19', 'clang-18']
    for candidate in names:
        path = candidate and shutil.which(candidate)
        if path:
            return path
    raise SystemExit('Не найден clang. На Mac: brew install llvm. Другой путь можно задать через --clang.')


def project():
    with open(os.path.join(REPO, 'EI_Rebuild.vcxproj'), encoding='utf-8-sig') as file:
        text = file.read()
    sources = [name.replace('\\', '/') for name in re.findall(r'<ClCompile Include="([^"]+)"', text)]
    defines = re.search(r'<PreprocessorDefinitions>([^<]*)', text).group(1).split(';')
    return ([name for name in sources if '$(' not in name and os.path.exists(os.path.join(REPO, name))],
            [name for name in defines if not name.startswith('%(')])


def renderer():
    """Рендер собирается отдельным проектом, со своими определениями. Возвращает {файл: принудительные заголовки}."""
    with open(os.path.join(REPO, 'OwnedRenderer', 'OwnedRenderer.vcxproj'), encoding='utf-8-sig') as file:
        text = file.read()
    with open(os.path.join(REPO, 'OwnedRenderer', 'Renderer.props'), encoding='utf-8-sig') as file:
        defines = html.unescape(re.search(r'<PreprocessorDefinitions>([^<]*)', file.read()).group(1)).split(';')
    sources = {}
    for name, rest in re.findall(r'<ClCompile Include="([^"]+)"(.*)', text):
        name = name.replace('$(OwnedRendererRoot)', 'external/owned-renderer/').replace('\\', '/').replace('../', '')
        forced = re.search(r'<ForcedIncludeFiles>\$\(MSBuildThisFileDirectory\)([\w.]+)', rest)
        if os.path.exists(os.path.join(REPO, name)):
            sources[name] = [os.path.join(REPO, 'OwnedRenderer', forced.group(1))] if forced else []
    return sources, ['EID3D11_EMBEDDED'] + [name for name in defines if not name.startswith('%(')]


def changed(sources):
    """Файлы .cpp, которые изменены в Git или подключают изменённый заголовок."""
    def git(*arguments):
        return subprocess.run(['git', '-C', REPO, '-c', 'core.quotepath=off', *arguments], capture_output=True, text=True,
                              encoding='utf-8', check=True).stdout.splitlines()
    touched = set(git('diff', '--name-only', 'HEAD')) | set(git('ls-files', '--others', '--exclude-standard'))
    known = {}
    for base, folders, names in os.walk(REPO):
        folders[:] = [name for name in folders if name not in ('.git', 'dependencies', 'out')]
        for name in names:
            path = os.path.relpath(os.path.join(base, name), REPO).replace(os.sep, '/')
            known[path.lower()] = path
    users = {}
    for path in known.values():
        if not path.lower().endswith(('.cpp', '.c', '.h', '.hpp', '.inl')):
            continue
        with open(os.path.join(REPO, path), encoding='utf-8', errors='replace') as file:
            includes = re.findall(r'^\s*#\s*include\s*["<]([^">]+)', file.read(), re.M)
        for include in includes:
            for base in (os.path.dirname(path), '', 'external/owned-renderer/Source'):
                found = known.get(os.path.normpath(os.path.join(base, include.replace('\\', '/'))).replace(os.sep, '/').lower())
                if found:
                    users.setdefault(found, set()).add(path)
                    break
    affected, queue = set(), list(touched)
    while queue:
        path = queue.pop()
        if path not in affected:
            affected.add(path)
            queue += users.get(path, ())
    return [name for name in sources if name in affected]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('files', nargs='*', help='файлы .cpp, без них проверяется весь проект')
    parser.add_argument('--setup', action='store_true', help='скачать заголовки в dependencies/clang-check')
    parser.add_argument('--changed', action='store_true', help='только то, что затронуто незакоммиченными правками')
    parser.add_argument('--warnings', action='store_true', help='показать подозрительные места, а не только ошибки')
    parser.add_argument('--clang', help='путь к clang')
    parser.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 1))
    options = parser.parse_args()
    if options.setup:
        setup()
    if not os.path.exists(os.path.join(ROOT, 'compat.h')):
        raise SystemExit('Нет заголовков Windows. Сначала запусти: python3 tools/check-clang.py --setup')
    if options.setup and not options.files and not options.changed:
        return 0

    sources, defines = project()
    rendering, rendering_defines = renderer()
    sources += [name for name in rendering if name not in sources]
    if options.files:
        sources = [os.path.relpath(os.path.abspath(name), REPO).replace(os.sep, '/') for name in options.files]
    elif options.changed:
        sources = changed(sources)
    system = prepare()
    includes = [os.path.join(ROOT, name) for name in ('local', 'physx', 'ffmpeg')] + [
        os.path.join(REPO, name) for name in (
            'external/recastnavigation/Recast/Include', 'external/recastnavigation/Detour/Include', '',
            'third_party/luajit/src', 'external/owned-renderer/Source', 'external/DirectXTex', 'external/DirectXTK/Inc')]
    # MSVC различает class и struct в именах функций, поэтому расхождение ломает линковку.
    warnings = ['-Wno-everything', '-Werror=mismatched-tags'] + (['-W' + name for name in WARNINGS] if options.warnings else [])
    base = [compiler(options.clang), '--driver-mode=cl', '--target=x86_64-pc-windows-msvc', '-fmsc-version=1938', '/nologo', '/X',
            '-Xclang', '-ivfsoverlay', '-Xclang', os.path.join(ROOT, 'case.yaml'),
            *('/imsvc' + folder for folder in system), '/FI' + os.path.join(ROOT, 'compat.h'),
            '/EHsc', '/MT', '/Zs', '-ferror-limit=20', *warnings,
            *('/I' + folder for folder in includes)]
    game = ['/D' + name for name in [*defines, 'PX_PHYSX_STATIC_LIB']]
    owned = ['/D' + name for name in rendering_defines] + [
        '/I' + os.path.join(REPO, 'external/owned-renderer/ThirdParty/imgui', name) for name in ('', 'backends')]

    def check(name):
        standard = [] if name.endswith('.c') else ['/std:c++17']
        # E1*.cpp лежат в папке игры, но собираются вместе с рендером.
        extra = [*owned, *('/FI' + path for path in rendering[name])] if name in rendering else game
        result = subprocess.run([*base, *extra, *standard, '--', os.path.join(REPO, name)], cwd=REPO, capture_output=True, text=True,
                                encoding='utf-8', errors='replace')
        return name, result.returncode, result.stdout + result.stderr

    failed, skipped, seen = 0, [], set()
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        for number, (name, code, output) in enumerate(pool.map(check, sources), 1):
            if MISSING_SDK.search(output):
                skipped.append(name)
                continue
            failed += bool(code)
            for line in output.splitlines():
                # Сообщение из заголовка приходит из каждого файла и с разными путями, показываем его один раз.
                line = re.sub(r'^[^(]+', lambda path: os.path.normpath(path.group()), line)
                if re.search(r'(error|warning):', line) and line not in seen:
                    seen.add(line)
                    if 'error:' in line or ROOT not in line:
                        print(line.replace(REPO + os.sep, ''), flush=True)
            if number % 50 == 0 and sys.stderr.isatty():
                print('%d из %d' % (number, len(sources)), file=sys.stderr)
    if skipped:
        print('Не проверены, нужны SDK с Windows:', ', '.join(os.path.basename(name) for name in skipped))
    print('Проверено файлов: %d, с ошибками: %d' % (len(sources) - len(skipped), failed))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
