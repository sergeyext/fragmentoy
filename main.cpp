#include "ChannelAssets.hpp"
#include "ImageRenderer.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <TextEditor.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {

constexpr auto defaultShader = R"(void mainImage( out vec4 fragColor, in vec2 fragCoord )
{
    // Normalized pixel coordinates (from 0 to 1)
    vec2 uv = fragCoord/iResolution.xy;

    // Time varying pixel color
    vec3 col = 0.5 + 0.5*cos(iTime+uv.xyx+vec3(0,2,4));

    // Output to screen
    fragColor = vec4(col,1.0);
}
)";

constexpr float codeFontSize = 14.0f * 96.0f / 72.0f;

struct ChannelSelection {
    int asset = -1;
    int filter = 1;
    bool repeat = true;
    bool flip = true;
};

void drawChannels(std::array<ChannelSelection, 4>& channels, const std::vector<ChannelAsset>& assets)
{
    if (!ImGui::CollapsingHeader("Channels", ImGuiTreeNodeFlags_DefaultOpen))
        return;
    for (int i = 0; i < static_cast<int>(channels.size()); ++i) {
        ImGui::PushID(i);
        auto& channel = channels[i];
        const auto label = "iChannel" + std::to_string(i);
        const auto selected = channel.asset < 0 ? "None" : assets[channel.asset].path.filename().string();
        ImGui::SetNextItemWidth(-65);
        if (ImGui::BeginCombo(label.c_str(), selected.c_str())) {
            if (ImGui::Selectable("None", channel.asset < 0))
                channel.asset = -1;
            for (int index = 0; index < static_cast<int>(assets.size()); ++index) {
                const auto& asset = assets[index];
                const auto name = (asset.cube ? "Cubemap / " : "Texture / ") + asset.path.filename().string();
                if (ImGui::Selectable(name.c_str(), channel.asset == index))
                    channel.asset = index;
            }
            ImGui::EndCombo();
        }
        if (channel.asset >= 0) {
            ImGui::SetNextItemWidth(95);
            ImGui::Combo("##filter", &channel.filter, "Nearest\0Linear\0Mipmap\0");
            ImGui::SameLine();
            ImGui::Checkbox("Repeat", &channel.repeat);
            if (!assets[channel.asset].cube) {
                ImGui::SameLine();
                ImGui::Checkbox("Flip Y", &channel.flip);
            }
        }
        ImGui::PopID();
    }
}

void runEditor(GLFWwindow* window, ImFont* codeFont)
{
    ImageRenderer renderer;
    TextEditor editor;
    editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
    editor.SetText(defaultShader);
    const auto assets = channelAssets(FRAGMENTOY_RESOURCES);
    std::array<ChannelSelection, 4> selections;
    std::string diagnostic;
    auto compile = [&] {
        try {
            std::array<ImageChannel, 4> channels;
            for (std::size_t i = 0; i < selections.size(); ++i) {
                const auto& selection = selections[i];
                if (selection.asset < 0)
                    continue;
                channels[i] = decodeChannel(assets[selection.asset], selection.flip);
                channels[i].filter = static_cast<ImageChannel::Filter>(selection.filter);
                channels[i].repeat = selection.repeat;
            }
            diagnostic.clear();
            renderer.compile(editor.GetText(), channels, diagnostic);
        } catch (const std::exception& error) {
            diagnostic = error.what();
        }
    };
    compile();

    ImageFrame frame;
    double previous = 0;
    bool dragging = false;
    bool paused = false;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::Begin("Fragmentoy", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);

        const auto available = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("Image controls", {std::floor(available.x * 0.48f), 0}, ImGuiChildFlags_Borders);
        if (ImGui::Button("Compile"))
            compile();
        ImGui::SameLine();
        if (ImGui::Button(paused ? "Play" : "Pause"))
            paused = !paused;
        ImGui::SameLine();
        if (ImGui::Button("Restart")) {
            frame = {};
            dragging = false;
        }
        drawChannels(selections, assets);
        if (!diagnostic.empty()) {
            ImGui::BeginChild("Diagnostics", {0, 90}, ImGuiChildFlags_Borders);
            ImGui::TextUnformatted(diagnostic.c_str());
            ImGui::EndChild();
        }
        ImGui::PushFont(codeFont, codeFontSize);
        editor.Render("Image");
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::SameLine();

        if (ImGui::BeginChild("Preview", {0, 0}, ImGuiChildFlags_Borders)) {
            const auto size = ImGui::GetContentRegionAvail();
            const auto origin = ImGui::GetCursorScreenPos();
            const auto& io = ImGui::GetIO();
            const auto scale = io.DisplayFramebufferScale;
            const int width = static_cast<int>(size.x * scale.x);
            const int height = static_cast<int>(size.y * scale.y);
            if (width > 0 && height > 0) {
                ImGui::InvisibleButton("Image preview", size);
                const bool clicked = ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                dragging = clicked || (dragging && ImGui::IsMouseDown(ImGuiMouseButton_Left));
                if (dragging) {
                    frame.mouse[0] = std::clamp((io.MousePos.x - origin.x) * scale.x, 0.0f, static_cast<float>(width));
                    frame.mouse[1] = std::clamp((origin.y + size.y - io.MousePos.y) * scale.y, 0.0f, static_cast<float>(height));
                }
                if (clicked) {
                    frame.mouse[2] = frame.mouse[0];
                    frame.mouse[3] = frame.mouse[1];
                } else {
                    frame.mouse[3] = -std::abs(frame.mouse[3]);
                    if (!dragging)
                        frame.mouse[2] = -std::abs(frame.mouse[2]);
                }

                const double now = glfwGetTime();
                if (!paused && frame.frame != 0) {
                    frame.delta = static_cast<float>(now - previous);
                    frame.time += frame.delta;
                    frame.rate = frame.delta > 0 ? 1 / frame.delta : 0;
                }
                previous = now;
                const auto wallTime = std::chrono::system_clock::now();
                const auto seconds = std::chrono::floor<std::chrono::seconds>(wallTime);
                const auto stamp = std::chrono::system_clock::to_time_t(seconds);
                if (const auto* local = std::localtime(&stamp)) {
                    frame.date = {static_cast<float>(local->tm_year + 1900), static_cast<float>(local->tm_mon + 1),
                                  static_cast<float>(local->tm_mday),
                                  local->tm_hour * 3600.0f + local->tm_min * 60.0f + local->tm_sec +
                                      std::chrono::duration<float>(wallTime - seconds).count()};
                }
                renderer.render(width, height, frame);
                if (renderer.texture()) {
                    ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(renderer.texture()), origin,
                        {origin.x + size.x, origin.y + size.y}, {0, 1}, {1, 0});
                    if (!paused)
                        ++frame.frame;
                }
            } else {
                previous = glfwGetTime();
            }
        } else {
            previous = glfwGetTime();
        }
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();

        int width = 0, height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, width, height);
        glClearColor(0.07f, 0.07f, 0.07f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }
}

void run()
{
    glfwSetErrorCallback([](int, const char* description) { std::cerr << description << '\n'; });
    if (!glfwInit())
        throw std::runtime_error("Cannot initialize GLFW");
    struct GlfwState { ~GlfwState() { glfwTerminate(); } } glfw;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
        glfwCreateWindow(1200, 720, "Fragmentoy", nullptr, nullptr), glfwDestroyWindow);
    if (!window)
        throw std::runtime_error("Cannot create an OpenGL 4.3 Core window");
    glfwMakeContextCurrent(window.get());
    glfwSwapInterval(1);
    glewExperimental = GL_TRUE;
    const auto glewStatus = glewInit();
    bool glewReady = glewStatus == GLEW_OK;
#ifdef __linux__
    // Wayland uses EGL, so GLEW can load OpenGL successfully without a GLX display.
    glewReady = glewReady || glewStatus == GLEW_ERROR_NO_GLX_DISPLAY;
#endif
    if (!glewReady || !GLEW_VERSION_4_3)
        throw std::runtime_error("Cannot initialize OpenGL 4.3 through GLEW");

    ImGui::CreateContext();
    struct UiState {
        bool platform = false, renderer = false;
        ~UiState()
        {
            if (renderer)
                ImGui_ImplOpenGL3_Shutdown();
            if (platform)
                ImGui_ImplGlfw_Shutdown();
            ImGui::DestroyContext();
        }
    } ui;
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().Fonts->AddFontDefault();
    auto* codeFont = ImGui::GetIO().Fonts->AddFontFromFileTTF(
        FRAGMENTOY_RESOURCES "/fonts/JetBrainsMono-Regular.ttf", codeFontSize);
    if (!codeFont)
        throw std::runtime_error("Cannot load JetBrains Mono Regular");
    ui.platform = ImGui_ImplGlfw_InitForOpenGL(window.get(), true);
    if (!ui.platform)
        throw std::runtime_error("Cannot initialize ImGui GLFW backend");
    ui.renderer = ImGui_ImplOpenGL3_Init("#version 430 core");
    if (!ui.renderer)
        throw std::runtime_error("Cannot initialize ImGui OpenGL backend");
    runEditor(window.get(), codeFont);
}

} // namespace

int main()
{
    try {
        run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
