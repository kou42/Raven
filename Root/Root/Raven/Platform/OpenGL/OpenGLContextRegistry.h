#pragma once

#include "Raven/Renderer/RHI/RHIResource.h"

struct GLFWwindow;

namespace Raven
{

// OpenGLのContextと、その中で作ったResourceの所属を対応付けます。
// WindowやRendererを使わず、OpenGLのComputeだけを使う場合にも必要なため、OpenGLContextから分けています。
// すべてContextを使うThreadから呼び出してください。Threadごとに別の登録を持ちます。
//
// 登録していないGLFW Contextも使えます。その場合のResourceは所属を持たず、生成したContextが
// Currentの間に利用側が解放します。
void RegisterOpenGLContext(GLFWwindow* pWindow, const RHIContextIdentity& identity);
void UnregisterOpenGLContext(GLFWwindow* pWindow);

// 未登録の場合は、IsLive()がfalseになる空の値を返します。
RHIContextIdentity FindOpenGLContextIdentity(GLFWwindow* pWindow);
RHIContextIdentity GetCurrentOpenGLContextIdentity();
GLFWwindow* FindOpenGLContextWindow(const RHIContextIdentity& identity);
bool CanUseOpenGLResource(const RHIResource& resource);

// Destruction時だけ互換Contextを一時的に選び、通常の描画/更新ではContextを切り替えません。
class OpenGLResourceReleaseContext final
{
public:
    explicit OpenGLResourceReleaseContext(const RHIResource& resource);
    ~OpenGLResourceReleaseContext();
    OpenGLResourceReleaseContext(const OpenGLResourceReleaseContext&) = delete;
    OpenGLResourceReleaseContext& operator=(const OpenGLResourceReleaseContext&) = delete;

    bool IsUsable() const { return m_IsUsable; }

private:
    GLFWwindow* m_pPrevious = nullptr;
    bool m_Switched = false;
    bool m_IsUsable = false;
};

} // namespace Raven
