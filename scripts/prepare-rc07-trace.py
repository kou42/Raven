"""Generate standalone velocity and timing probes without changing the runtime sources."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "artifacts/rc07"
PHYSICS = ROOT / "Root/Root/Raven/Physics"
OUT.mkdir(parents=True, exist_ok=True)


def read(path):
    return path.read_text(encoding="utf-8-sig")


def replace(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Expected one match for {old}")
    return source.replace(old, new)


def before(source, line, hook):
    return replace(source, line, hook + "\n" + line)


def after(source, line, hook):
    return replace(source, line, line + "\n" + hook)


header = """#pragma once
#include <chrono>
#include <cstdio>
#include "Raven/Physics/Ragdoll/RagdollRuntime.h"

namespace RC07
{
inline int motor = -1;
inline int step = -1;
inline int pass = 0;
inline const Raven::Skeleton* skeleton = nullptr;
inline const char* Name(const Raven::RagdollBodyState& state)
{
    return skeleton == nullptr ? "fixture" : skeleton->GetBone(state.Bone).Name.c_str();
}

#ifdef RC07_TIMING
using Clock = std::chrono::steady_clock;
inline Clock::time_point start;
inline double elapsed[9]{};
inline int boxQueries = 0;
inline int fallbackQueries = 0;
inline void Begin()
{
    for (auto& value : elapsed)
    {
        value = 0;
    }
    boxQueries = 0;
    fallbackQueries = 0;
    start = Clock::now();
}
inline void Mark(int section)
{
    const auto now = Clock::now();
    elapsed[section] += std::chrono::duration<double, std::micro>(now - start).count();
    start = now;
}
inline void Event(const char*, const Raven::RagdollBodyState&, const char*, int, float) {}
#else
inline void Begin() {}
inline void Mark(int) {}
inline void Event(const char* stage, const Raven::RagdollBodyState& body, const char* peer, int axis, float impulse)
{
    if (step < 0 || step >= 100)
    {
        return;
    }
    const auto& v = body.LinearVelocity;
    const auto& w = body.AngularVelocity;
    std::printf("RC07 %d %d %d %s %s %s %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g\\n",
        motor, step, pass, stage, Name(body), peer, axis, impulse, v.x, v.y, v.z, w.x, w.y, w.z);
}
#endif
}
"""
(OUT / "Probe.h").write_text(header, encoding="utf-8")

solver = read(PHYSICS / "Ragdoll/RagdollConstraintSolver.cpp")
solver = after(solver, "            child->AngularVelocity -= responseB * impulse;", """
            RC07::Event("anchor", *parent, RC07::Name(*child), axis, impulse);
            RC07::Event("anchor", *child, RC07::Name(*parent), axis, -impulse);""")
solver = after(solver, "                child->AngularVelocity -= responseB * (speed / effective);", """
                RC07::Event("limit", *parent, RC07::Name(*child), -1, speed / effective);
                RC07::Event("limit", *child, RC07::Name(*parent), -1, -speed / effective);""")
(OUT / "Solver.cpp").write_text('#include "Probe.h"\n' + solver, encoding="utf-8")

bridge = read(PHYSICS / "Ragdoll/RagdollPhysicsBridge.cpp")
bridge = after(bridge, "        state.AngularVelocity += response * impulse;",
               '        RC07::Event("normal", state, "floor", -1, impulse);')
bridge = after(bridge, "            state.AngularVelocity -= angular * amount;",
               '            RC07::Event("friction", state, "floor", -1, amount);')
bridge = after(bridge, "        statistics.Iterations = pass + 1;",
               "        RC07::pass = static_cast<int>(pass + 1);")
bridge = before(bridge, "    for (std::size_t pass = 0; pass < passes; ++pass)", "    RC07::Begin();")
bridge = before(bridge, "        for (const auto& old : previous)", "        RC07::Mark(0);")
bridge = before(bridge, "            TransformComponent pose{};", "            RC07::Mark(1);")
bridge = before(bridge, "            for (auto other : obstacles)", "            RC07::Mark(2);")
bridge = before(bridge, "                if (collider.Type == ColliderType::Box)", "                RC07::Mark(3);")
bridge = after(bridge, "                if (collider.Type == ColliderType::Box)\n                {",
               """#ifdef RC07_TIMING
                    ++RC07::boxQueries;
#endif""")
bridge = before(bridge, "                    if (ph::GenerateCapsuleBoxManifold(entity, pose, shape, other, transform, collider, contact) == false)",
                """                    RC07::Mark(7);
#ifdef RC07_TIMING
                    ++RC07::fallbackQueries;
#endif""")
for indent, call in (
    ("                        ", "ProjectContact(*pState, current, normal, depth, friction);"),
    ("                ", "ProjectContact(*pState, current, -contact.Normal, contact.Points[0].Penetration, friction);"),
):
    bridge = replace(bridge, indent + call, indent + "RC07::Mark(4);\n" + indent + call
                     + "\n" + indent + "RC07::Mark(5);")
bridge = before(bridge, "                        continue;\n                    }\n                }\n                else if (ph::GenerateCapsulePlaneManifold",
                "                        RC07::Mark(8);")
bridge = before(bridge, "                statistics.LastCorrection = std::max(statistics.LastCorrection, contact.Points[0].Penetration);",
                "                if (collider.Type == ColliderType::Box) { RC07::Mark(8); }")
bridge = after(bridge, "                else if (ph::GenerateCapsulePlaneManifold(entity, pose, shape, other, transform, collider, contact) == false)\n                {",
               "                    RC07::Mark(4);")
bridge = before(bridge, "        statistics.MaxCorrection = std::max(statistics.MaxCorrection, statistics.LastCorrection);",
                "        RC07::Mark(6);")
bridge = after(bridge, "        if (statistics.Iterations < settings.Iterations)\n        {", "            RC07::Mark(6);")
bridge = before(bridge, "        if (converged)\n        {", "        RC07::Mark(6);")
(OUT / "Bridge.cpp").write_text('#include "Probe.h"\n' + bridge, encoding="utf-8")

test = read(ROOT / "Root/Tests/EngineIntegrationAssetContactTests.cpp")
test = before(test, "        if (bridge.SolveAfterPhysics(scene, ragdoll, solver, settings, &error, &statistics) == false)",
              """        RC07::motor = isMotorEnabled;
        RC07::step = step;
        RC07::skeleton = &skeleton;
        const auto bridgeStart = std::chrono::steady_clock::now();""")
test = after(test, "        const auto end = std::chrono::steady_clock::now();", """
#ifdef RC07_TIMING
        std::printf("TIME %d %d %zu %.3f", isMotorEnabled, step, statistics.Iterations,
            std::chrono::duration<double, std::micro>(end - bridgeStart).count());
        for (double value : RC07::elapsed)
        {
            std::printf(" %.3f", value);
        }
        std::printf(" %d %d\\n", RC07::boxQueries, RC07::fallbackQueries);
#endif
        RC07::step = -1;""")
test += """
int main()
{
#ifdef RC07_TIMING
    return RunRealAssetContactCompletionTests(true, 60, true) ? 0 : 1;
#else
    return RunRealAssetContactCompletionTests(true, 60, false) ? 0 : 1;
#endif
}
"""
(OUT / "Trace.cpp").write_text('#include "Probe.h"\n' + test, encoding="utf-8")
