// 既存の自己テストのうち、Sceneを使わないものを製品archiveへリンクして実行する。
#include "Raven/Physics/Tests/AstroConservationSelfTests.h"
#include "Raven/Physics/Tests/ConservationLedgerSelfTests.h"
#include "Raven/Physics/Tests/ElectricPotentialFieldSelfTests.h"
#include "Raven/Physics/Tests/ElectromagneticConservationSelfTests.h"
#include "Raven/Physics/Tests/FluidConservationSelfTests.h"
#include "Raven/Physics/Tests/SoftBodyConservationSelfTests.h"
#include "Raven/Physics/Tests/SoftBodyIntegratedStepSelfTests.h"
#include "Raven/Physics/Tests/ThermalConservationSelfTests.h"

#include <cstdio>
#include <cstdlib>

namespace Raven::ph::tests
{
// ヘッダーを持たない既存の自己テスト。
void RunSoftBodyJellySelfTests();
void RunSoftBodyParticleTriangleSelfCollisionSelfTests();
void RunSoftBodySelfCollisionSelfTests();
void RunSoftBodySpatialHashSelfTests();
void RunSoftBodyVolumeConstraintSelfTests();
}

namespace Tests = Raven::ph::tests;

int main()
{
    struct SelfTest
    {
        bool (*m_pRun)();
        const char* m_pName;
    };
    constexpr SelfTest SelfTests[]{
        { Tests::RunConservationLedgerSelfTests, "ConservationLedger" },
        { Tests::RunThermalConservationSelfTests, "ThermalConservation" },
        { Tests::RunElectromagneticConservationSelfTests, "ElectromagneticConservation" },
        { Tests::RunAstroConservationSelfTests, "AstroConservation" },
        { Tests::RunFluidConservationSelfTests, "FluidConservation" },
        { Tests::RunSoftBodyConservationSelfTests, "SoftBodyConservation" },
    };
    for (const SelfTest& test : SelfTests)
    {
        if (test.m_pRun() == false)
        {
            std::fprintf(stderr, "FAIL: %s\n", test.m_pName);
            return EXIT_FAILURE;
        }
    }

    // 以下はassertで検査する。Releaseでも検査が残るよう、CMakeでNDEBUGを外している。
    Tests::RunElectricPotentialFieldSelfTests();
    Tests::RunSoftBodySpatialHashSelfTests();
    Tests::RunSoftBodySelfCollisionSelfTests();
    Tests::RunSoftBodyParticleTriangleSelfCollisionSelfTests();
    Tests::RunSoftBodyVolumeConstraintSelfTests();
    Tests::RunSoftBodyIntegratedStepSelfTests();
    Tests::RunSoftBodyJellySelfTests();
    std::puts("PHS06 existing self-tests PASS");
    return EXIT_SUCCESS;
}
