"""Summarize RC07 logs from the standalone probes. Frame numbers are one-based."""
from collections import defaultdict
from math import hypot
from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parents[1]
LOG = ROOT / "artifacts/rc07"
SECTIONS = ("bridge", "joint", "lookup", "start", "pair", "crossed", "project", "stop", "face_miss", "fallback")


def velocity():
    states = {}
    events = defaultdict(list)
    first_horizontal = {}
    for line in (LOG / "velocity.log").read_text(encoding="utf-8-sig").splitlines():
        fields = line.split()
        if not fields or fields[0] not in ("RC00", "RC07") or fields[1] == "columns":
            continue
        motor, step = map(int, fields[1:3])
        if fields[0] == "RC00":
            stage, bone = fields[3:5]
            states[motor, step, bone, stage] = tuple(map(float, fields[8:11]))
        else:
            iteration, stage, bone, peer, axis = fields[3:8]
            event = (int(iteration), stage, peer, int(axis), float(fields[8]), tuple(map(float, fields[9:12])))
            events[motor, step, bone].append(event)
            if hypot(event[-1][0], event[-1][2]) > 1e-5:
                first_horizontal.setdefault(motor, (step + 1, bone, event))
    for motor in (0, 1):
        bodies = [(step, bone) for mode, step, bone, stage in states if mode == motor and stage == "synced"]
        assert len(bodies) == 1800 * 7
        step, bone = next((i, b) for i, b in bodies if hypot(*states[motor, i, b, "synced"]) > 2)
        print("motor", motor, "first synced speed > 2", step + 1, bone)
        current = states[motor, step, bone, "world"]
        print("world", current)
        changes = defaultdict(lambda: [0.0] * 3)
        first = None
        for iteration, stage, peer, axis, impulse, velocity in events[motor, step, bone]:
            for j in range(3):
                changes[stage][j] += velocity[j] - current[j]
            if first is None and hypot(*current) <= 2 < hypot(*velocity):
                first = (iteration, stage, peer, axis, impulse, velocity)
            current = velocity
        assert current == states[motor, step, bone, "synced"]
        print("first crossing", first, "net changes", dict(changes), "synced", current)
        print("first horizontal event", first_horizontal[motor])
        for i, b in bodies:
            if i < 100:
                end = events[motor, i, b][-1][-1] if events[motor, i, b] else states[motor, i, b, "world"]
                assert end == states[motor, i, b, "synced"]


def timing():
    runs = defaultdict(list)
    for repeat in range(1, 6):
        samples = defaultdict(list)
        for line in (LOG / f"timing-{repeat}.log").read_text(encoding="utf-8-sig").splitlines():
            if line.startswith("TIME "):
                _, motor, step, count, *values = line.split()
                samples[int(motor)].append((int(step), int(count), list(map(float, values))))
        for motor in (0, 1):
            rows = samples[motor]
            assert [row[0] for row in rows] == list(range(1800))
            passes = sum(row[1] for row in rows)
            totals = [sum(row[2][i] for row in rows) for i in range(len(SECTIONS))]
            print("run", repeat, "motor", motor, "box and fallback queries",
                  [int(sum(row[2][i] for row in rows)) for i in (-2, -1)])
            runs[motor].append([passes] + [total / 1800 for total in totals])
    for motor, rows in runs.items():
        passes, *means = [median(column) for column in zip(*rows)]
        print("motor", motor, "passes", passes, "mean us per step", dict(zip(SECTIONS, means)))
        print("outside loop", means[0] - sum(means[1:]), "us per pass", sum(means[1:]) * 1800 / passes)


if __name__ == "__main__":
    velocity()
    timing()
