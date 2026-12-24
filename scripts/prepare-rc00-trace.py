"""Generate standalone RC00 sources in the ignored artifacts directory."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
output = root / "artifacts/rc00"
output.mkdir(parents=True, exist_ok=True)


def insert_after(source, statement, hook):
    if source.count(statement) != 1:
        raise ValueError(f"Expected one occurrence of {statement}")
    return source.replace(statement, statement + "\n" + hook)


world = (root / "Root/Root/Raven/Physics/PhysicsWorld.cpp").read_text(encoding="utf-8-sig")
world = "extern void RC00Trace(const char*);\n" + world
for statement, stage in (
    ("ApplyForces(scene, dt);", "forces"),
    ("IntegrateVelocities(scene, dt);", "damping"),
    ("DetectCollisions(scene);", "detect"),
    ("SolveCollisions(scene, dt);", "contact"),
    ("IntegratePositions(scene, dt);", "integrate"),
):
    world = insert_after(world, "    " + statement, f'    ::RC00Trace("{stage}");')
(output / "PhysicsWorldTrace.cpp").write_text(world, encoding="utf-8")

test = (root / "Root/Tests/EngineIntegrationAssetContactTests.cpp").read_text(encoding="utf-8-sig")
test = """#include <functional>
static std::function<void(const char*)> hook;
void RC00Trace(const char* stage)
{
    if (hook)
    {
        hook(stage);
    }
}
""" + test
step = "        scene.GetPhysicsWorld().Step(scene, dt);"
test = insert_after(test, step, "        hook = {};")
test = test.replace(step, "        hook = [&](const char* stage) { trace(step, stage); };\n" + step)
test += """
int main()
{
    return RunRealAssetContactCompletionTests(true, 60, false) ? 0 : 1;
}
"""
(output / "Trace.cpp").write_text(test, encoding="utf-8")
