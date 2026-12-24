"""Build isolated RC13 instrumentation sources from the checked-out runtime."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "artifacts/rc13"
PHYSICS = ROOT / "Root/Root/Raven/Physics"
OUT.mkdir(parents=True, exist_ok=True)


def read(path):
    return path.read_text(encoding="utf-8-sig")


def insert(source, line, hook):
    if source.count(line) != 1:
        raise ValueError(f"Expected one match for {line}")
    return source.replace(line, line + "\n" + hook)


def write(name, source):
    (OUT / name).write_text('#include "Probe.h"\n' + source, encoding="utf-8")


# The diagnostic is single-threaded. No callback or storage is added to the engine.
header = """#pragma once
#include <cstdio>
#include <functional>
#include "Raven/Physics/Ragdoll/RagdollPhysicsBridge.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Scene/Scene.h"

namespace RC13
{
using State = Raven::RagdollBodyState;
inline std::function<void(const char*)> boundary;
inline std::function<void(const char*, const State&)> event;
inline int pass = 0;
inline void Observe(const char* stage, const State& state)
{
    if (event)
    {
        event(stage, state);
    }
}
inline void Stage(const char* stage)
{
    if (boundary)
    {
        boundary(stage);
    }
}
}
"""
(OUT / "Probe.h").write_text(header, encoding="utf-8")

world = read(PHYSICS / "PhysicsWorld.cpp")
for line, stage in (
    ("ApplyForces(scene, dt);", "forces"),
    ("IntegrateVelocities(scene, dt);", "damping"),
    ("DetectCollisions(scene);", "detect"),
    ("SolveCollisions(scene, dt);", "contact"),
    ("IntegratePositions(scene, dt);", "integrate"),
):
    world = insert(world, "    " + line, f'    RC13::Stage("{stage}");')
write("World.cpp", world)

solver = read(PHYSICS / "Ragdoll/RagdollConstraintSolver.cpp")
for line, stage in (
    ("            child->AngularVelocity -= responseB * impulse;", "anchor"),
    ("                child->AngularVelocity -= responseB * (speed / effective);", "limit"),
    ("    child->Position -= correction * (childMass / inverseMassSum);", "jointPosition"),
):
    indent = line[:len(line) - len(line.lstrip())]
    solver = insert(solver, line, f'{indent}RC13::Observe("{stage}", *parent);\n'
                    f'{indent}RC13::Observe("{stage}", *child);')
solver = insert(solver, "    body.Rotation = rotation;", '    RC13::Observe("jointRotation", body);')
write("Solver.cpp", solver)

bridge = read(PHYSICS / "Ragdoll/RagdollPhysicsBridge.cpp")
bridge = insert(bridge, "        statistics.Iterations = pass + 1;", "        RC13::pass = static_cast<int>(pass + 1);")
for line, stage in (
    ("    state.Position += normal * correction;", "floorPosition"),
    ("    state.AngularVelocity += response * impulse;", "floorNormal"),
    ("            state.AngularVelocity += deltaAngular;", "floorFriction"),
):
    bridge = insert(bridge, line, '    RC13::Observe("' + stage + '", state);')
write("Bridge.cpp", bridge)

test = read(ROOT / "Root/Tests/EngineIntegrationAssetContactTests.cpp")
test = insert(test, "                ++applied;", """
                const auto& torque = motor.Control.AppliedTorqueWorld;
                std::printf("RC13J %d %d %d %s %s %d %.9g %.9g %.9g\\n", hz, isMotorEnabled, step,
                    skeleton.GetBone(joint.ParentBone).Name.c_str(), skeleton.GetBone(joint.ChildBone).Name.c_str(),
                    motor.Control.IsSaturated, torque.x, torque.y, torque.z);
""")
test = insert(test, '        trace(step, "before");', """
        RC13::pass = 0;
        const auto emit = [&](const char* stage, const R::RagdollBodyState& state)
        {
            auto entity = bridge.FindEntity(state.Bone);
            const auto& body = entity.GetComponent<R::RigidBodyComponent>();
            const auto& shape = entity.GetComponent<R::ColliderComponent>();
            const auto inverse = R::ph::ComputeLocalInverseInertia(&body, &shape);
            const auto local = state.Rotation.Inversed().Rotate(state.AngularVelocity);
            const auto& v = state.LinearVelocity;
            const auto& p = state.Position;
            const auto& w = state.AngularVelocity;
            const double linear = 0.5 * body.Mass * v.LengthSq();
            const double angular = 0.5 * (local.x * local.x / inverse[0][0]
                + local.y * local.y / inverse[1][1] + local.z * local.z / inverse[2][2]);
            const double potential = body.Mass * 9.81 * p.y;
            std::printf("RC13 %d %d %d %d %s %s %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\\n",
                hz, isMotorEnabled, step, RC13::pass, stage, skeleton.GetBone(state.Bone).Name.c_str(),
                p.x, p.y, p.z, v.x, v.y, v.z, w.x, w.y, w.z, linear, angular, potential);
        };
        // 全区間の処理境界と、初期落下・30 Hzの異常付近の個別インパルスを分ける。
        const bool detailed = step < 2 * hz || (hz == 30 && ((step >= 239 && step <= 245)
            || (step >= 434 && step <= 442)));
        if (detailed)
        {
            RC13::event = emit;
        }
        RC13::boundary = [&](const char* stage)
        {
            for (const auto& binding : bridge.GetBindings())
            {
                auto entity = binding.BodyEntity;
                const auto& body = entity.GetComponent<R::RigidBodyComponent>();
                R::RagdollBodyState state{};
                state.Bone = binding.Bone;
                state.Position = entity.GetComponent<R::TransformComponent>().Position;
                state.Rotation = body.Orientation;
                state.LinearVelocity = body.LinearVelocity;
                state.AngularVelocity = body.AngularVelocity;
                emit(stage, state);
            }
        };
        RC13::Stage("before");
""")
test = insert(test, '        trace(step, "world");', """
        for (const auto& contact : scene.GetPhysicsWorld().GetContactManifolds())
        {
            if (contact.IsTrigger || (contact.A != floor && contact.B != floor))
            {
                continue;
            }
            const bool isA = contact.A != floor;
            for (const auto& binding : bridge.GetBindings())
            {
                if (binding.BodyEntity != (isA ? contact.A : contact.B))
                {
                    continue;
                }
                for (std::size_t i = 0; i < contact.PointCount; ++i)
                {
                    const auto& point = contact.Points[i];
                    const auto impulse = (contact.Normal * point.AccumulatedNormalImpulse
                        + point.CachedTangent * point.AccumulatedTangentImpulse) * (isA ? -1.0f : 1.0f);
                    std::printf("RC13I %d %d %d %s %.9g %.9g %.9g %.9g %.9g\\n", hz, isMotorEnabled, step,
                        skeleton.GetBone(binding.Bone).Name.c_str(), impulse.x, impulse.y, impulse.z,
                        point.AccumulatedNormalImpulse, point.AccumulatedTangentImpulse);
                }
            }
        }
""")
test = insert(test, '        trace(step, "synced");', """
        RC13::Stage("synced");
        RC13::event = {};
        RC13::boundary = {};
        std::printf("RC13S %d %d %d %zu %d\\n", hz, isMotorEnabled, step,
            statistics.Iterations, statistics.IsExhausted);
""")
test += """
int main()
{
    for (int hz : {30, 60, 120})
    {
        std::printf("RATE %d\\n", hz);
        RunRealAssetContactCompletionTests(true, hz, false);
    }
    return 0;
}
"""
write("Trace.cpp", test)
