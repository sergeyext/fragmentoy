#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <GL/glew.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <nfd.h>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <nfd_glfw3.h>
#ifdef None
#undef None
#endif

#include "Project/ProjectPaths.hpp"
#include "Platform/FramebufferCapture.hpp"

#include "Desktop.hpp"


namespace Ftoy::Platform
{
static GLFWmonitor* findPreviewMonitor
(
    const int windowX,
    const int windowY,
    const int windowWidth,
    const int windowHeight
)
{
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
    {
        int count = 0;
        auto* const* monitors = glfwGetMonitors(&count);
        const auto centerX = windowX + windowWidth / 2;
        const auto centerY = windowY + windowHeight / 2;
        if (monitors != nullptr)
        {
            for (int i = 0; i < count; ++i)
            {
                int x = 0;
                int y = 0;
                glfwGetMonitorPos(monitors[i], &x, &y);
                const auto* mode = glfwGetVideoMode(monitors[i]);
                if (mode != nullptr && centerX >= x && centerX < x + mode->width &&
                    centerY >= y && centerY < y + mode->height)
                    return monitors[i];
            }
        }
    }
    return glfwGetPrimaryMonitor();
}

void Desktop::Lifetime::WindowDeleter::operator()(GLFWwindow* const handle) const
{
    glfwDestroyWindow(handle);
}

Desktop::Lifetime::~Lifetime()
{
    if (imguiRenderer)
        ImGui_ImplOpenGL3_Shutdown();
    if (imguiPlatform)
        ImGui_ImplGlfw_Shutdown();
    if (imgui)
        ImGui::DestroyContext();
    if (dialogs)
        NFD_Quit();
    window.reset();
    if (glfw)
        glfwTerminate();
}

Desktop::Desktop(const float codeFontSize, const std::filesystem::path& resources, const bool headless)
{
    glfwSetErrorCallback([](const int, const char* const description) { std::cerr << description << '\n'; });
#ifdef __linux__
    glfwInitHint(GLFW_PLATFORM, headless ? GLFW_PLATFORM_NULL : GLFW_ANY_PLATFORM);
#endif
    lifetime.glfw = glfwInit();
    if (!lifetime.glfw)
        throw std::runtime_error("Cannot initialize GLFW");

    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    if (headless)
    {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
#ifdef __linux__
        glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
#endif
    }
    lifetime.window.reset(glfwCreateWindow(1200, 720, "Fragmentoy", nullptr, nullptr));
    if (!lifetime.window)
        throw std::runtime_error("Cannot create an OpenGL 4.3 Core window");
    glfwMakeContextCurrent(lifetime.window.get());
    if (!headless)
        lifetime.dialogs = NFD_Init() == NFD_OKAY;
    if (!headless && !lifetime.dialogs)
        std::cerr << "Cannot initialize file dialogs: " << NFD_GetError() << '\n';
    if (lifetime.dialogs && !NFD_SetDisplayPropertiesFromGLFW())
        std::cerr << "Cannot set native dialog display properties\n";

    glfwSwapInterval(1);
    glewExperimental = GL_TRUE;
    const auto glewStatus = glewInit();
    bool glewReady = glewStatus == GLEW_OK;
#ifdef __linux__
    // GLEW can load OpenGL through Wayland/EGL without a GLX display.
    glewReady = glewReady || glewStatus == GLEW_ERROR_NO_GLX_DISPLAY;
#endif
    if (!glewReady || !GLEW_VERSION_4_3)
        throw std::runtime_error("Cannot initialize OpenGL 4.3 through GLEW");

    if (headless)
        return;

    ImGui::CreateContext();
    lifetime.imgui = true;
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefault();
    const auto fontPath = resources / "fonts" / "JetBrainsMono-Regular.ttf";
    auto file = std::ifstream(fontPath, std::ios::binary);
    const auto bytes = std::vector<char>(std::istreambuf_iterator<char>(file), {});
    if (!file.eof() && file.fail())
        throw std::runtime_error("Cannot read font: " + Project::pathUtf8(fontPath));
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::runtime_error("Cannot load font: " + Project::pathUtf8(fontPath));
    const auto addFont = [&](const float size, const ImFontConfig* config)
    {
        auto* data = IM_ALLOC(bytes.size());
        if (data == nullptr)
            throw std::bad_alloc();
        std::memcpy(data, bytes.data(), bytes.size());
        auto* font = io.Fonts->AddFontFromMemoryTTF(data, static_cast<int>(bytes.size()), size, config);
        if (font == nullptr)
            throw std::runtime_error("Cannot load font: " + Project::pathUtf8(fontPath));
        return font;
    };
    ImFontConfig uiGlyphFallback;
    uiGlyphFallback.MergeMode = true;
    addFont(0.0f, &uiGlyphFallback);
    codeFont = addFont(codeFontSize, nullptr);
    titleFont = io.Fonts->AddFontDefaultVector();
    addFont(0.0f, &uiGlyphFallback);
    glfwSetWindowUserPointer(lifetime.window.get(), this);
    glfwSetKeyCallback(lifetime.window.get(), [](GLFWwindow* window, int key, int, int action, int)
    {
        static_cast<Desktop*>(glfwGetWindowUserPointer(window))->keyboard.key(key, action);
    });
    glfwSetWindowFocusCallback(lifetime.window.get(), [](GLFWwindow* window, int focused)
    {
        if (!focused)
            static_cast<Desktop*>(glfwGetWindowUserPointer(window))->keyboard.clearHeld();
    });
    lifetime.imguiPlatform = ImGui_ImplGlfw_InitForOpenGL(lifetime.window.get(), true);
    if (!lifetime.imguiPlatform)
        throw std::runtime_error("Cannot initialize ImGui GLFW backend");
    lifetime.imguiRenderer = ImGui_ImplOpenGL3_Init("#version 430 core");
    if (!lifetime.imguiRenderer)
        throw std::runtime_error("Cannot initialize ImGui OpenGL backend");
}

void Desktop::pollEvents() const
{
    glfwPollEvents();
}

bool Desktop::focused() const
{
    return glfwGetWindowAttrib(lifetime.window.get(), GLFW_FOCUSED) == GLFW_TRUE;
}

bool Desktop::shouldClose() const
{
    return glfwWindowShouldClose(lifetime.window.get());
}

void Desktop::requestAttention() const
{
    // Window activation is advisory and may be denied by the OS or compositor, especially on Wayland.
    glfwRestoreWindow(lifetime.window.get());
    glfwFocusWindow(lifetime.window.get());
    glfwRequestWindowAttention(lifetime.window.get());
}

void Desktop::clearCloseRequest() const
{
    glfwSetWindowShouldClose(lifetime.window.get(), GLFW_FALSE);
}

bool Desktop::isFullscreen() const
{
    return glfwGetWindowMonitor(lifetime.window.get()) != nullptr;
}

void Desktop::toggleFullscreen()
{
    auto* const window = lifetime.window.get();
    if (isFullscreen())
    {
        glfwSetWindowMonitor(window, nullptr, windowX, windowY, windowWidth, windowHeight, GLFW_DONT_CARE);
        return;
    }
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
        glfwGetWindowPos(window, &windowX, &windowY);
    glfwGetWindowSize(window, &windowWidth, &windowHeight);
    auto* const monitor = findPreviewMonitor(windowX, windowY, windowWidth, windowHeight);
    if (monitor != nullptr)
    {
        if (const auto* mode = glfwGetVideoMode(monitor); mode != nullptr)
            glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
    }
}

void Desktop::setProjectTitle(const std::filesystem::path& path, const bool dirty)
{
    const auto name = path.empty() ? std::string("Untitled") : Project::pathUtf8(path.filename());
    const auto title = name + (dirty ? " *" : "") + " - Fragmentoy";
    if (title != windowTitle)
    {
        glfwSetWindowTitle(lifetime.window.get(), title.c_str());
        windowTitle = title;
    }
}

ImFont* Desktop::getCodeFont() const
{
    return codeFont;
}

ImFont* Desktop::getTitleFont() const
{
    return titleFont;
}

std::filesystem::path Desktop::chooseProjectPath(const bool save, const std::filesystem::path& currentPath) const
{
    if (!lifetime.dialogs)
        throw std::runtime_error("Native file dialogs are unavailable");
    nfdu8char_t* raw = nullptr;
    constexpr nfdu8filteritem_t filter[] = {
        {"Fragmentoy project", "json"}
    };
    nfdwindowhandle_t parent {};
    NFD_GetNativeWindowFromGLFWWindow(lifetime.window.get(), &parent);
    const auto directory = Project::pathUtf8(currentPath.parent_path());
    nfdresult_t result;
    if (save)
    {
        const auto defaultName = currentPath.empty() ? std::string("project.fragmentoy.json")
                                                : Project::pathUtf8(currentPath.filename());

        nfdsavedialogu8args_t args {};
        args.filterList = filter;
        args.filterCount = 1;
        args.parentWindow = parent;
        args.defaultPath = directory.empty() ? nullptr : directory.c_str();
        args.defaultName = defaultName.c_str();
        result = NFD_SaveDialogU8_With(&raw, &args);
    }
    else
    {
        nfdopendialogu8args_t args {};
        args.filterList = filter;
        args.filterCount = 1;
        args.parentWindow = parent;
        args.defaultPath = directory.empty() ? nullptr : directory.c_str();
        result = NFD_OpenDialogU8_With(&raw, &args);
    }
    if (result == NFD_CANCEL)
        return {};
    if (result != NFD_OKAY)
        throw std::runtime_error(std::string("File dialog: ") + NFD_GetError());

    const std::unique_ptr<nfdu8char_t, decltype(&NFD_FreePathU8)> path(raw, NFD_FreePathU8);
    return std::filesystem::absolute(Project::utf8Path(path.get()));
}

void Desktop::beginFrame() const
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

double Desktop::getTime() const
{
    return glfwGetTime();
}

void Desktop::clearGraphicsErrors() const
{
    for (int i = 0; i < 32; ++i)
        if (glGetError() == GL_NO_ERROR)
            return;
    throw std::runtime_error("Cannot clear OpenGL initialization errors");
}

void Desktop::requireNoGraphicsError() const
{
    if (const auto error = glGetError(); error != GL_NO_ERROR)
    {
        std::ostringstream message;
        message << "OpenGL operation failed with error 0x" << std::hex << error;
        throw std::runtime_error(message.str());
    }
}

void Desktop::present(const std::function<void()>& afterRender) const
{
    ImGui::Render();

    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(lifetime.window.get(), &framebufferWidth, &framebufferHeight);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, framebufferWidth, framebufferHeight);
    glClearColor(0.07f, 0.07f, 0.07f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (afterRender)
        afterRender();
    glfwSwapBuffers(lifetime.window.get());
}

bool Desktop::captureFramebuffer(Render::CapturedImage& result, std::string& error) const
{
    if (glfwGetWindowAttrib(lifetime.window.get(), GLFW_ICONIFIED))
    {
        error = "Cannot capture a minimized window";
        return false;
    }
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(lifetime.window.get(), &width, &height);
    return Platform::captureFramebuffer(width, height, result, error);
}
} // namespace Ftoy::Platform
