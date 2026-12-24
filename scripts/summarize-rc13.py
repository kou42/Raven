"""Summarize RC13 stage deltas and validate the six free-gravity runs."""
from collections import defaultdict
from math import hypot, isfinite
from pathlib import Path

LOG = Path(__file__).resolve().parents[1] / "artifacts/rc13/trace.log"
MASS = {"pelvis": 8, "thigh": 4, "calf": 3, "foot": 1}
STAGES = ("before", "forces", "damping", "detect", "contact", "integrate", "synced")


def read_log():
    frames = defaultdict(dict)
    last = {}
    changes = defaultdict(lambda: [0.0] * 6)
    floor_impulses = defaultdict(lambda: [0.0] * 3)
    crossings = {}
    rate = 0
    verified = 0
    expected = {}
    for line in LOG.open(encoding="utf-8-sig"):
        if line.startswith("RATE "):
            rate = int(line.split()[1])
        if line.startswith(("RC00 0 ", "RC00 1 ")):
            fields = line.split()
            key = (rate, int(fields[1]), int(fields[2]) + 1)
            stage = "integrate" if fields[3] == "world" else fields[3]
            sample = tuple(map(float, fields[5:11]))
            # worldはRC13のintegrateより後、beforeとsyncedは対応する行より前に出力される。
            if stage == "integrate":
                if frames[key][stage, fields[4]][:6] != sample:
                    raise ValueError(f"Boundary mismatch {key} {stage} {fields[4]}")
                verified += 1
            else:
                expected[key, stage, fields[4]] = sample
            continue
        if not line.startswith(("RC13 ", "RC13I ")):
            continue
        fields = line.split()
        hz, motor, step = map(int, fields[1:4])
        key = (hz, motor, step + 1)
        if fields[0] == "RC13I":
            for axis, value in enumerate(fields[5:8]):
                floor_impulses[key][axis] += float(value)
            continue
        stage, bone = fields[5:7]
        values = tuple(map(float, fields[7:]))
        if len(values) != 12 or not all(map(isfinite, values)):
            raise ValueError(f"Invalid sample {key} {stage} {bone}")
        if stage in STAGES:
            frames[key][stage, bone] = values
        if stage in ("before", "synced"):
            if expected.pop((key, stage, bone)) != values[:6]:
                raise ValueError(f"Boundary mismatch {key} {stage} {bone}")
            verified += 1
        if hypot(*values[3:6]) > 2:
            crossings.setdefault((key, bone), (stage, int(fields[4])))
        if stage != "before":
            prev = last[key, bone]
            result = changes[key, stage, bone]
            for axis, index in enumerate((3, 4, 5, 9, 10, 11)):
                result[axis] += values[index] - prev[index]
        last[key, bone] = values
    if expected or verified != 2 * 30 * (30 + 60 + 120) * 7 * 3:
        raise ValueError("Incomplete boundary verification")
    print("verified boundary rows", verified)
    return frames, changes, floor_impulses, crossings


def summarize(frames, changes, impulses, crossings):
    for hz in (30, 60, 120):
        for motor in (0, 1):
            keys = [(hz, motor, i) for i in range(1, hz * 30 + 1)]
            speed = []
            distance = []
            displacement = [[0.0, 0.0] for _ in range(2)]
            momentum_error = 0.0
            mean_velocity = defaultdict(lambda: [0.0, 0.0])
            energy = defaultdict(lambda: [0.0, 0.0, 0.0])
            for key in keys:
                frame = frames[key]
                if len(frame) != 7 * len(STAGES):
                    raise ValueError(f"Incomplete frame {key}")
                bones = [b for stage, b in frame if stage == "synced"]
                for bone in bones:
                    state = frame["synced", bone]
                    speed.append((hypot(*state[3:6]), key[2], bone))
                    distance.append((hypot(*state[:3]), key[2], bone))
                    mass = MASS[bone.split("_")[0]]
                    if key[2] > 2 * hz:
                        for stage in ("before", "contact", "synced"):
                            for j, axis in enumerate((3, 5)):
                                mean_velocity[stage][j] += frame[stage, bone][axis] * mass / (24 * 28 * hz)
                    if key[2] <= hz:
                        for start, end in zip(STAGES, STAGES[1:]):
                            for j, index in enumerate((9, 10, 11)):
                                energy[end][j] += frame[end, bone][index] - frame[start, bone][index]
                    for i, (start, end) in enumerate((("before", "integrate"), ("integrate", "synced"))):
                        for j, axis in enumerate((0, 2)):
                            displacement[i][j] += (frame[end, bone][axis] - frame[start, bone][axis]) * mass / 24
                for axis in (0, 2):
                    change = sum((frame["contact", b][3 + axis] - frame["detect", b][3 + axis])
                                 * MASS[b.split("_")[0]] for b in bones)
                    momentum_error = max(momentum_error, abs(change - impulses[key][axis]))
            first_speed = next(item for item in speed if item[0] > 2)
            first_distance = next((item for item in distance if item[0] > 2), None)
            print(hz, motor, "speed", first_speed, max(speed), "distance", first_distance, max(distance))
            print("first crossing", crossings[(hz, motor, first_speed[1]), first_speed[2]])
            if first_distance:
                _, step, bone = first_distance
                frame = frames[hz, motor, step]
                print("distance by stage", [(s, round(hypot(*frame[s, bone][:3]), 6)) for s in STAGES])
            print("horizontal displacement", displacement, "max contact momentum error", momentum_error)
            print("mean horizontal velocity after 2 s", dict(mean_velocity))
            print("first second energy deltas", dict(energy))
            if momentum_error > 1e-4:
                raise ValueError("Floor impulse and horizontal momentum disagree")
            for _, step, bone in (first_speed, max(speed)):
                key = (hz, motor, step)
                frame = frames[key]
                print("frame", step, bone, "speed by stage",
                      [(s, round(hypot(*frame[s, bone][3:6]), 4)) for s in STAGES])
                print("projection deltas", {s: [round(v, 5) for v in changes[key, s, bone]]
                      for s in ("anchor", "limit", "jointRotation", "jointPosition", "floorNormal",
                                "floorFriction", "floorPosition") if (key, s, bone) in changes})


if __name__ == "__main__":
    summarize(*read_log())
