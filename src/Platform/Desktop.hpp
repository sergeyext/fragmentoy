#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include <GLFW/glfw3.h>
#include <imgui.h>

#include "Keyboard.hpp"
#include "Render/ImageRenderer.hpp"


namespace Ftoy::Platform
{
class Desktop
{
public:
    Desktop(float codeFontSize, const std::filesystem::path& resources, bool headless = false);
    Desktop(const Desktop&) = delete;
    Desktop& operator=(const Desktop&) = delete;

    void pollEvents() const;
    [[nodiscard]] const Keyboard& getKeyboard() const { return keyboard; }
    void clearPressedKeys() { keyboard.clearPressed(); }
    [[nodiscard]] bool focused() const;
    [[nodiscard]] bool shouldClose() const;
    void clearCloseRequest() const;
    void requestAttention() const;
    [[nodiscard]] bool isFullscreen() const;
    void toggleFullscreen();
    void setProjectTitle(const std::filesystem::path& path, bool dirty);

    [[nodiscard]] ImFont* getCodeFont() const;
    [[nodiscard]] ImFont* getTitleFont() const;
    [[nodiscard]] std::filesystem::path chooseProjectPath(bool save, const std::filesystem::path& currentPath) const;
    void beginFrame() const;
    void present(const std::function<void()>& afterRender = {}) const;
    bool captureFramebuffer(Render::CapturedImage& result, std::string& error) const;
    [[nodiscard]] double getTime() const;
    void clearGraphicsErrors() const;
    void requireNoGraphicsError() const;

private:
    struct Lifetime
    {
        struct WindowDeleter
        {
            void operator()(GLFWwindow* handle) const;
        };

        bool glfw = false;
        std::unique_ptr<GLFWwindow, WindowDeleter> window;
        bool dialogs = false;
        bool imgui = false;
        bool imguiPlatform = false;
        bool imguiRenderer = false;

        ~Lifetime();
    };

    Keyboard keyboard;
    Lifetime lifetime;
    ImFont* codeFont = nullptr;
    ImFont* titleFont = nullptr;
    std::string windowTitle;
    int windowX = 0;
    int windowY = 0;
    int windowWidth = 0;
    int windowHeight = 0;
};
} // namespace Ftoy::Platform
