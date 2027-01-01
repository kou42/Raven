#include "Raven/Platform/OpenGL/OpenGLContextRegistry.h"

#include <unordered_map>

#include <GLFW/glfw3.h>

namespace Raven
{
namespace
{
// GLFW Contextの生成・破棄・描画は既存Window Thread上で行われます。
// 外部GLFW Contextを使うStandalone GPU Testには登録を要求しません。
thread_local std::unordered_map<GLFWwindow*, RHIContextIdentity> s_Contexts;
} // namespace

void RegisterOpenGLContext(GLFWwindow* pWindow, const RHIContextIdentity& identity)
{
    s_Contexts.insert_or_assign(pWindow, identity);
}

void UnregisterOpenGLContext(GLFWwindow* pWindow)
{
    s_Contexts.erase(pWindow);
}

RHIContextIdentity FindOpenGLContextIdentity(GLFWwindow* pWindow)
{
    const auto found = s_Contexts.find(pWindow);
    return found != s_Contexts.end() ? found->second : RHIContextIdentity{};
}

RHIContextIdentity GetCurrentOpenGLContextIdentity()
{
    return FindOpenGLContextIdentity(glfwGetCurrentContext());
}

GLFWwindow* FindOpenGLContextWindow(const RHIContextIdentity& identity)
{
    const auto context = identity.Context.lock();
    if (context != nullptr)
    {
        for (const auto& [pWindow, registered] : s_Contexts)
        {
            if (registered.Context.lock() == context)
            {
                return pWindow;
            }
        }
    }
    return nullptr;
}

bool CanUseOpenGLResource(const RHIResource& resource)
{
    GLFWwindow* pCurrent = glfwGetCurrentContext();
    return pCurrent != nullptr &&
        (resource.HasLifetime() == false || resource.IsCompatibleWith(FindOpenGLContextIdentity(pCurrent)));
}

OpenGLResourceReleaseContext::OpenGLResourceReleaseContext(const RHIResource& resource)
    : m_pPrevious(glfwGetCurrentContext()), m_IsUsable(CanUseOpenGLResource(resource))
{
    if (m_IsUsable == true || resource.HasLifetime() == false)
    {
        return;
    }
    for (const auto& [pWindow, identity] : s_Contexts)
    {
        if (resource.IsCompatibleWith(identity) == true)
        {
            glfwMakeContextCurrent(pWindow);
            m_Switched = true;
            m_IsUsable = glfwGetCurrentContext() == pWindow;
            return;
        }
    }
    // 共有Contextがすべて破棄済みの場合はGL側がObjectを回収済みです。
}

OpenGLResourceReleaseContext::~OpenGLResourceReleaseContext()
{
    if (m_Switched == true)
    {
        glfwMakeContextCurrent(m_pPrevious);
    }
}

} // namespace Raven
