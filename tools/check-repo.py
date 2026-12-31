#!/usr/bin/env python3
"""Проверяет то, что не ловит компилятор: ссылки в документах, кодировку, списки файлов в проектах, личные пути.

    python3 tools/check-repo.py            весь репозиторий, несколько секунд
    python3 tools/check-repo.py --changed  только файлы, изменённые относительно main, и незакоммиченные

Ничего не меняет. Код возврата 1, если есть ошибки. Список инструментов: tools/README.md.
"""
import argparse
import os
import re
import subprocess
import sys
import unicodedata
from pathlib import Path
from urllib.parse import unquote

REPO = Path(__file__).resolve().parent.parent
SOURCE = {'.cpp', '.h', '.inl', '.cs', '.py', '.hlsl', '.hlsli'}
# Чужой код и нетронутые снимки: их кодировку и ссылки не правим.
FOREIGN = ('external/', 'third_party/', 'SDKs/', 'Assets/_author/', 'docs/archive/', 'tests/unit/doctest/')
CYRILLIC = re.compile('[а-яёА-ЯЁ]')
# Сначала комментарии и сырые строки, чтобы кавычка внутри них не считалась началом литерала.
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|\w*R"(\w*)\(.*?\)\1"|\'(?:[^\'\\\n]|\\.)*\'|(\w*)"((?:[^"\\\n]|\\.)*)"', re.S)
PRIVATE = re.compile(r'/Users/(?!<)[\w.-]+|/home/(?!user\b)[\w.-]+/|[A-Za-z]:\\+Users\\+(?!<|%|Public)[\w.-]+')
LINK = re.compile(r'\[(?:[^\[\]]|\[[^\]]*\])*\]\(<?([^()\s<>]+(?:\([^()]*\))?)>?(?:\s+"[^"]*")?\)')


def git(*arguments):
    run = subprocess.run(['git', '-C', str(REPO), '-c', 'core.quotepath=false', *arguments], capture_output=True)
    if run.returncode:
        sys.exit(f'git {arguments[0]}: {run.stderr.decode(errors="replace").strip()}')
    return run.stdout.decode('utf-8').split('\0')


def changed():
    base = subprocess.run(['git', '-C', str(REPO), 'merge-base', 'main', 'HEAD'], capture_output=True, text=True)
    if base.returncode:
        sys.exit('Нет ветки main, сравнить не с чем. Запустите без --changed.')
    names = git('diff', '--name-only', '--diff-filter=d', '-z', base.stdout.strip())
    return {name for name in names + git('ls-files', '--others', '--exclude-standard', '-z') if name}


def anchors(text):
    """Якоря заголовков так, как их делает GitHub."""
    found, counts, fenced = set(), {}, False
    for line in text.splitlines():
        if line.lstrip().startswith(('```', '~~~')):
            fenced = not fenced
        head = None if fenced else re.match(r' {0,3}#{1,6}\s+(.*?)\s*#*$', line)
        if not head:
            continue
        title = re.sub(r'!?\[([^\]]*)\]\([^)]*\)', r'\1', head[1]).replace('`', '').replace('*', '')
        slug = ''.join(c for c in title.lower() if c in ' -_' or unicodedata.category(c)[0] in 'LNM').replace(' ', '-')
        number = counts.get(slug, 0)
        counts[slug] = number + 1
        found.add(f'{slug}-{number}' if number else slug)
    return found | set(re.findall(r'<a (?:id|name)="([^"]+)"', text))


def prose(text):
    """Текст без кода: примеры ссылок внутри него не проверяются. Число строк сохраняется."""
    blank = lambda match: '\n' * match[0].count('\n')
    text = re.sub(r'^ {0,3}(```|~~~).*?^ {0,3}\1[^\n]*$', blank, text, flags=re.S | re.M)
    return re.sub(r'(`+)(?!`).+?(?<!`)\1(?!`)', blank, text)


class Check:
    def __init__(self, names):
        self.names = {name.replace('\\', '/') for name in names}
        self.lower = {name.lower() for name in self.names}
        self.folders = {str(parent) for name in self.names for parent in Path(name).parents}
        self.heads, self.errors = {}, []

    def error(self, name, line, text):
        self.errors.append(f'{name}:{line}: {text}')

    def text(self, name):
        raw = (REPO / name).read_bytes()
        try:
            return raw, raw.decode('utf-8-sig')
        except UnicodeDecodeError as failure:
            self.error(name, raw[:failure.start].count(b'\n') + 1, 'не UTF-8')
            return raw, None

    def links(self, name, text):
        for match in LINK.finditer(prose(text)):
            target = unquote(match[1])
            if re.match(r'[a-zA-Z][\w+.-]*:|//', target):
                continue
            line = prose(text)[:match.start()].count('\n') + 1
            path, _, anchor = target.partition('#')
            try:
                full = ((REPO / name).parent / path).resolve().relative_to(REPO).as_posix() if path else name
            except ValueError:
                self.error(name, line, f'ссылка ведёт за пределы репозитория: {target}')
                continue
            if full not in self.names and full not in self.folders:
                self.error(name, line, f'нет файла: {target}')
            elif anchor and not re.fullmatch(r'L\d+(-L?\d+)?', anchor) and full.endswith('.md') and full in self.names:
                if full not in self.heads:
                    self.heads[full] = anchors((REPO / full).read_bytes().decode('utf-8-sig', 'replace'))
                if anchor.lower() not in self.heads[full]:
                    self.error(name, line, f'нет заголовка: {target}')

    def literals(self, name, text):
        """Русская строка в игре: байтами CP1251, u8 или L. Обычный литерал попадёт на экран байтами UTF-8."""
        for match in TOKEN.finditer(text):
            if match[3] and match[2] == '' and CYRILLIC.search(match[3]):
                self.error(name, text[:match.start()].count('\n') + 1, f'русский текст в обычной строке: "{match[3][:40]}"')

    def endings(self, name, raw):
        windows = raw.count(b'\r\n')
        if windows and windows != raw.count(b'\n'):
            self.error(name, 1, f'разные концы строк: CRLF {windows}, LF {raw.count(bytes([10])) - windows}')

    def project(self, name, text):
        """Файлы проекта на месте. На Windows регистр не важен, но на Mac и Linux сломается проверка clang."""
        text = re.sub(r'<!--.*?-->', '', text, flags=re.S)
        for match in re.finditer(r'<(?:ClCompile|ClInclude|None|ResourceCompile|ProjectReference)\s+Include="([^"$*%;]+)"', text):
            path = match[1].replace('\\', '/')
            try:
                full = (REPO / name).parent.joinpath(path).resolve().relative_to(REPO).as_posix()
            except ValueError:
                continue
            if full.lower() not in self.lower and not full.startswith(('out/', 'dependencies/')):
                self.error(name, text[:match.start()].count('\n') + 1, f'в проекте файл, которого нет: {match[1]}')

    def orphans(self):
        """Новый .cpp в Game, который забыли добавить в проект, даёт ошибку только при линковке на Windows."""
        listed = set()
        for name in self.names:
            if name.endswith('.vcxproj') and not name.startswith(FOREIGN):
                for path in re.findall(r'<ClCompile\s+Include="([^"]+)"', self.text(name)[1] or ''):
                    path = path.replace('$(MSBuildThisFileDirectory)', '').replace('\\', '/')
                    full = os.path.normpath(os.path.join(os.path.dirname(name), path))
                    listed.add(full.replace('\\', '/').lower())
        for path in sorted(self.names):
            if path.startswith('Game/') and path.endswith('.cpp') and path.lower() not in listed:
                self.error(path, 1, 'файла нет ни в одном проекте, сборка его не увидит')

    def run(self, only):
        for name in sorted(self.names if only is None else self.names & only):
            path = Path(name)
            if name.startswith(FOREIGN) or not (REPO / name).is_file():
                continue
            kind = path.suffix.lower()
            if kind not in SOURCE | {'.md', '.ps1', '.vcxproj', '.csproj', '.filters', '.json', '.cmd', '.sh', '.props', '.targets'}:
                continue
            raw, text = self.text(name)
            if text is None:
                continue
            self.endings(name, raw)
            bom = raw.startswith(b'\xef\xbb\xbf')
            if kind in SOURCE and bom:
                self.error(name, 1, 'лишний BOM')
            if kind == '.ps1' and not bom and not text.isascii():
                self.error(name, 1, 'нужен BOM: без него Windows PowerShell 5.1 испортит русский текст')
            for match in PRIVATE.finditer(text):
                self.error(name, text[:match.start()].count('\n') + 1, f'личный путь: {match[0]}')
            if kind == '.md':
                self.links(name, text)
            elif kind in {'.vcxproj', '.csproj'}:
                self.project(name, text)
            elif name.startswith('Game/') and kind in {'.cpp', '.h', '.inl'}:
                self.literals(name, text)
        if only is None or any(name.startswith('Game/') or name.endswith('.vcxproj') for name in only):
            self.orphans()
        return self.errors


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--changed', action='store_true', help='только изменённое относительно main')
    only = changed() if parser.parse_args().changed else None
    names = {name for name in git('ls-files', '--cached', '--others', '--exclude-standard', '-z') if name and (REPO / name).exists()}
    errors = Check(names).run(only)
    for error in errors:
        print(error)
    print(f'Ошибок: {len(errors)}' if errors else 'Ошибок нет.')
    return 1 if errors else 0


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    sys.exit(main())
