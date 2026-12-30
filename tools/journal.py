"""Разбор журнала игры: что было не так и где.

    python tools/journal.py <журнал или папка Logs64>
    python tools/journal.py <журнал> 17:42 17:45        только вокруг этих минут
    python tools/journal.py <журнал> 17:42 --unit 252   и все записи об одном бойце

Из папки берётся самый свежий журнал. Журнал только читается.
Каждый раздел это счёт строк, а не вывод: причину всё равно искать по строкам рядом.
"""
import argparse
import math
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

LINE = re.compile(r"(\d\d):(\d\d):(\d\d)\.(\d{3}) g=(\d+) (\S+) (\S+) ?(.*)")
FIELD = re.compile(r'(\w+)=("(?:[^"\\]|\\.)*"|\([^)]*\)|\S*)')
DAY = 24 * 3600
STILL = 0.4      # метров: ближе этого боец считается не сдвинувшимся
STILL_TIME = 5   # секунд на месте, чтобы попасть в отчёт
FRAME = 200      # мс: такую паузу видно на экране
JUMP = 500       # МБ: такой скачок видеопамяти стоит объяснить
ROWS = 12


class Row:
    __slots__ = ("time", "tick", "kind", "text", "_fields")

    def __init__(self, time, tick, kind, text):
        self.time, self.tick, self.kind, self.text, self._fields = time, tick, kind, text, None

    def __getitem__(self, name):
        if self._fields is None:
            self._fields = {key: value.strip('"') for key, value in FIELD.findall(self.text)}
        return self._fields.get(name, "")

    def number(self, name):
        try:
            return float(self[name])
        except ValueError:
            return 0.0

    def point(self, *names):
        for name in names:
            parts = self[name].strip("()").split(",")
            try:
                return float(parts[0]), float(parts[1])
            except (ValueError, IndexError):
                continue
        return None


def read(path):
    rows, start, previous = [], None, None
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            match = LINE.match(line)
            if not match:
                continue
            hours, minutes, seconds, ms, tick, category, event, text = match.groups()
            time = int(hours) * 3600 + int(minutes) * 60 + int(seconds) + int(ms) / 1000
            # Играли через полночь: часы пошли сначала, время в отчёте продолжается.
            if previous is not None and time < previous % DAY - DAY / 2:
                time += DAY
            if previous is not None and previous >= DAY and time < DAY / 2:
                time += DAY
            previous = max(previous or 0, time)
            rows.append(Row(time, int(tick), f"{category} {event}", text))
    return rows


def clock(time):
    time = int(time) % DAY
    return f"{time // 3600:02}:{time // 60 % 60:02}:{time % 60:02}"


def where(point):
    return f"({point[0]:.0f}, {point[1]:.0f})" if point else "место неизвестно"


def section(title, lines, empty="нет"):
    print(f"\n{title}")
    for line in lines[:ROWS] or [empty]:
        print("  " + line)
    if len(lines) > ROWS:
        print(f"  и ещё {len(lines) - ROWS}")


def names(rows):
    found = {}
    for row in rows:
        if row.kind.startswith("COMBAT "):
            for who in ("attacker", "target"):
                if row[who + "_prototype"]:
                    found[row[who]] = row[who + "_prototype"]
            if row["id"] and row["prototype"]:
                found[row["id"]] = row["prototype"]
    return found


def frames(rows):
    slow = [row for row in rows if row.kind == "CORE frame_spike" and row.number("frame_ms") >= FRAME]
    host = [row for row in rows if row.kind == "RENDER bridge" and "slow host frame" in row.text]
    inner = [row for row in rows if row.kind == "RENDER bridge" and "d3d12: slow pass" in row.text]
    lines = []
    for row in sorted(slow, key=lambda row: -row.number("frame_ms")):
        top = ", ".join(f"{row[f'top{i}']} {row.number(f'top{i}_ms'):.0f}" for i in (1, 2) if row[f"top{i}"])
        line = f"{clock(row.time)}  {row.number('frame_ms'):.0f} мс: {top}"
        beside = [other for other in host if abs(other.time - row.time) < 3]
        if beside:
            busy = lambda other: float((re.search(r"busy ([\d.]+)", other.text) or [0, 0])[1])
            worst = max(beside, key=busy)
            passes = re.search(r"top passes \(cpu\): ([^|]*)", worst.text)
            line += f"; рисование {busy(worst):.0f} мс" + (f": {passes[1].strip()}" if passes else "")
            number = re.search(r"slow host frame (\d+)", worst.text)
            inside = next((row.text for row in inner if number and f"in host frame {number[1]}:" in row.text), None)
            if inside:
                line += "\n    внутри " + inside.split("slow pass ", 1)[1]
        lines.append(line)
    section(f"Кадры дольше {FRAME} мс (пишется худший за секунду; паузы при загрузке тоже здесь)", lines)


def memory(rows):
    shots = [row for row in rows if row.kind == "MEMORY snapshot" and row["private_mb"]]
    section("Память процесса", [f"{clock(row.time)}  {row.number('private_mb') / 1024:.1f} ГБ, {row['reason']}" for row in shots])


def video_memory(rows):
    used = []
    for row in rows:
        amount = re.search(r"video memory (\d+)/(\d+) MiB", row.text) if row["event"] == "memory_status" else None
        if amount:
            used.append((row.time, int(amount[1]), int(amount[2])))
    jumps = [f"{clock(after[0])}  {before[1]} -> {after[1]} МБ из {after[2]}"
             for before, after in zip(used, used[1:]) if after[1] - before[1] >= JUMP]
    section(f"Видеопамять выросла за полминуты на {JUMP} МБ и больше", jumps)
    created = [(row, re.search(r"memory created: (.*?) ([\d.]+) MiB in ([\d.]+) ms(.*)", row.text))
               for row in rows if row.kind == "RENDER bridge" and "memory created:" in row.text and "slow pass" not in row.text]
    created = [(row, found) for row, found in created if found]
    created.sort(key=lambda pair: -float(pair[1][2]))
    section("Крупные и долгие запросы видеопамяти, самые большие сверху",
            [f"{clock(row.time)}  {found[1]}: {float(found[2]):.0f} МБ за {float(found[3]):.1f} мс{found[4]}" for row, found in created])
    section("Общий буфер вершин: удвоился (grown) и забрал место давно не нарисованного (reclaimed)",
            [f"{clock(row.time)}  {row['event'].rsplit('_', 1)[1]}: {row.text.split('detail=', 1)[-1]}"
             for row in rows if row["event"] in ("world_vertices_grown", "world_vertices_reclaimed")])
    owners(rows)


def owners(rows):
    """Замеры движка: 10 секунд после показа карты, перед уходом с неё и по Shift+F11."""
    shots, held = [], {}
    for row in rows:
        text = row.text.split("detail=", 1)[-1]
        if row["event"] == "vram_owners_at":
            shots.append(f"{clock(row.time)} {text}")
        elif row["event"] == "vram_owners" and shots:
            owner = re.match(r"([\d.]+) MiB live, .*? objects, (\w+), pass ([\w -]+?)(?:,|$)", text)
            total = re.match(r"tracked local (\d+) MiB of process (\d+)", text)
            for name, amount in ([(f"{owner[2]}, {owner[3]}", owner[1])] if owner else
                                 [("ВСЕГО", total[2]), ("не учтено движком", int(total[2]) - int(total[1]))] if total else []):
                column = held.setdefault(name, {})
                column[len(shots) - 1] = column.get(len(shots) - 1, 0) + float(amount)
    lines = sorted(held.items(), key=lambda item: -max(item[1].values()))
    section("Кто держит видеопамять, МБ. Столбцы по порядку: " + "; ".join(shots),
            ["".join(f"{column.get(shot, 0):>7.0f}" for shot in range(len(shots))) + f"  {name}" for name, column in lines])


STANDING = {"NAV route_ready", "NAV step_rejected", "NAV blocked", "NAV blocked_stop", "NAV detour", "NAV path_failed", "NAV no_headway"}


def still(rows, who):
    """Бойцу раз за разом ищут дорогу, а он на том же месте."""
    runs, spans = {}, []
    for row in rows:
        if row.kind not in STANDING:
            continue
        unit, at = row["unit"], row.point("from", "at")
        if not at:
            continue
        run = runs.get(unit)
        if run and math.dist(run["at"], at) <= STILL and row.time - run["end"] < 30:
            run["end"] = row.time
            run["kinds"][row.kind.split()[1]] += 1
            if row["blocker"]:
                run["blockers"][row["blocker"]] += 1
            continue
        run = {"unit": unit, "at": at, "start": row.time, "end": row.time, "kinds": Counter([row.kind.split()[1]]),
               "blockers": Counter([row["blocker"]] if row["blocker"] else [])}
        runs[unit] = run
        spans.append(run)
    spans = [run for run in spans if run["end"] - run["start"] >= STILL_TIME and sum(run["kinds"].values()) >= 3]
    spans.sort(key=lambda run: run["start"] - run["end"])
    lines = []
    for run in spans:
        kinds = ", ".join(f"{kind} {count}" for kind, count in run["kinds"].most_common(4))
        line = f"{clock(run['start'])}–{clock(run['end'])}  {who(run['unit'])} у {where(run['at'])}: {kinds}"
        if run["blockers"]:
            line += "; мешал " + ", ".join(who(unit) for unit, _ in run["blockers"].most_common(2))
        lines.append(line)
    section(f"Дорогу искали, а боец не сдвинулся ({STILL_TIME} с и дольше)", lines)


REFUSED = {"NAV step_rejected": "reason", "NAV refusal": "cause", "NAV blocked_stop": "", "NAV path_failed": "reason",
           "NAV attack_failed": "reason", "NAV place_short": "", "NAV body_jump": "", "NAV no_headway": ""}


def refusals(rows, who):
    groups = defaultdict(list)
    for row in rows:
        if row.kind in REFUSED:
            at = row.point("at", "from", "place")
            cell = (round(at[0] / 3), round(at[1] / 3)) if at else None
            groups[row.kind.split()[1], row[REFUSED[row.kind]] if REFUSED[row.kind] else "", cell].append((row, at))
    lines = []
    for (kind, reason, _), found in sorted(groups.items(), key=lambda item: -len(item[1])):
        units = Counter(row["unit"] for row, _ in found)
        lines.append(f"{len(found):4}  {kind} {reason} у {where(found[0][1])}, {clock(found[0][0].time)}–{clock(found[-1][0].time)}: "
                     + ", ".join(who(unit) for unit, _ in units.most_common(3)))
    section("Отказы движения по местам", lines)


def repeats(rows, who):
    """Одно и то же решение много раз подряд: обычно сразу отменяется."""
    groups = defaultdict(list)
    for row in rows:
        if row.kind in ("NAV overtake", "NAV crowd_fallback", "NAV detour", "AI cornered", "AI surrounded"):
            groups[row.kind, row["unit"], row["target"]].append(row)
    lines = []
    for (kind, unit, target), found in sorted(groups.items(), key=lambda item: -len(item[1])):
        if len(found) < 5:
            continue
        steps = Counter(b.tick - a.tick for a, b in zip(found, found[1:]))
        step, times = steps.most_common(1)[0]
        line = f"{len(found):4}  {kind} {who(unit)}" + (f" за {who(target)}" if target else "") + f", {clock(found[0].time)}–{clock(found[-1].time)}"
        if times >= 4 and times * 2 >= len(found) - 1:
            line += f"; ровно через {step} шагов игры {times} раз"
        lines.append(line)
    section("Повторы решений (от 5 раз)", lines)


def fights(rows, who):
    hits, deaths = defaultdict(Counter), []
    for row in rows:
        if row.kind == "COMBAT strike":
            hits[row["attacker"], row["target"]][row["outcome"]] += 1
        elif row.kind == "COMBAT death":
            deaths.append(f"{clock(row.time)}  {who(row['id'])}")
    section("Удары", [f"{sum(count.values()):4}  {who(a)} по {who(b)}: " + ", ".join(f"{outcome} {n}" for outcome, n in count.most_common())
                      for (a, b), count in sorted(hits.items(), key=lambda item: -sum(item[1].values()))])
    section("Погибли", deaths)
    if any(row.kind == "MODE god" and row.number("level") > 0 for row in rows):
        print("  Включалось бессмертие: ударов по герою в журнале может не быть.")


def errors(rows):
    found = Counter()
    first = {}
    for row in rows:
        if row.kind.startswith("ERROR "):
            text = re.sub(r"\d+", "N", row["text"] or row.text).replace("\\n", " ").strip()[:150]
            found[text] += max(1, int(row.number("count")))
            first.setdefault(text, row.time)
    section("Ошибки (числа заменены на N)", [f"{count:4}  {clock(first[text])}  {text}" for text, count in found.most_common()])


def seconds(text):
    match = re.fullmatch(r"(\d\d?):(\d\d)(?::(\d\d))?", text)
    if not match:
        raise argparse.ArgumentTypeError(f"время пишется как 17:42 или 17:42:30, а не «{text}»")
    # Минута без секунд: её середина.
    return int(match[1]) * 3600 + int(match[2]) * 60 + (int(match[3]) if match[3] else 30)


def report(rows, title, known):
    print(f"\n=== {title} ===")

    def who(unit):
        return f"{known[unit]} {unit}" if unit in known else unit

    frames(rows)
    memory(rows)
    video_memory(rows)
    still(rows, who)
    refusals(rows, who)
    repeats(rows, who)
    fights(rows, who)
    errors(rows)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("journal", type=Path, help="файл журнала или папка с журналами")
    parser.add_argument("times", nargs="*", type=seconds, help="время из игры: 17:42 или 17:42:30")
    parser.add_argument("--around", type=int, default=60, help="сколько секунд брать до и после, по умолчанию 60")
    parser.add_argument("--unit", help="показать все строки об этом бойце")
    options = parser.parse_args()
    path = options.journal
    if path.is_dir():
        files = sorted(path.glob("*journal*.log"), key=lambda file: file.stat().st_mtime)
        if not files:
            parser.error(f"в папке {path} нет журналов")
        path = files[-1]
    if not path.is_file():
        parser.error(f"нет файла {path}")
    rows = read(path)
    if not rows:
        parser.error(f"в {path} нет строк журнала")
    print(f"{path.name}: {clock(rows[0].time)}–{clock(rows[-1].time)}, строк {len(rows)}")
    parts = [(f"около {clock(time)}", [row for row in rows if abs(row.time % DAY - time) <= options.around]) for time in options.times]
    known = names(rows)
    for title, part in parts or [("весь журнал", rows)]:
        if not part:
            print(f"\n=== {title} ===\n  в журнале нет этого времени")
            continue
        report(part, title, known)
        if options.unit:
            word = re.compile(rf"\b(?:unit|attacker|target|blocker|id)={re.escape(options.unit)}\b")
            print(f"\nСтроки о бойце {options.unit}")
            for row in part:
                if word.search(row.text):
                    print(f"  {clock(row.time)} g={row.tick} {row.kind} {row.text[:260]}")


if __name__ == "__main__":
    main()
