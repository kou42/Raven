#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Raven/Core/Base.h"
#include "Raven/Physics/Debug/PhysicsDebugRenderer.h"

namespace Raven
{
class Material;

namespace ph
{
// ============================================================================
// DebugTextOverlay
// ============================================================================
// 検証用Sceneの数値を画面の左上へ重ねて表示します。
//
// PhysicsDebugRendererは生成するとB、T、Pなどの表示切り替えキーを監視するため、
// 独自のキー操作を持つSceneでは文字の線分生成だけを共有します。
// 使える文字はPhysicsDebugOverlayFont.hにあるものだけです。
class DebugTextOverlay
{
public:
    using Vertex = PhysicsDebugRenderer::DebugVertex;

    // 描画領域の画素数から、文字の線分をNDCで作ります。
    // 文字は画素単位で固定の大きさになり、ウィンドウサイズを変えても伸縮しません。
    static void Build(const std::vector<std::string>& lines, uint32_t viewportWidth, uint32_t viewportHeight,
        std::vector<Vertex>& vertices, std::vector<uint32_t>& indices);

    // SceneのEndRenderScene()より後に呼び出します。
    void Draw(const std::vector<std::string>& lines);

private:
    // Explicit Backendでは使わないため、初回のLegacy描画時に生成します。
    Ref<Material> m_Material;
};
}
}
