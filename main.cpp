#include "ChannelAssets.hpp"
#include "ImageRenderer.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <TextEditor.h>

#include <algorithm>
#include <array>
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
constexpr auto defaultBuffer = R"(void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
    fragColor = vec4(fragCoord / iResolution.xy, 0.0, 1.0);
}
)";
constexpr float codeFontSize = 14.0f * 96.0f / 72.0f;

struct ChannelSelection {
    int asset = -1;
    int buffer = -1;
    int filter = 1;
    bool repeat = true;
    bool flip = true;
};

// Thumbnails have independent GL ownership and survive every ImGui draw submission.
class ChannelThumbnails {
public:
    explicit ChannelThumbnails(const std::vector<ChannelAsset>& assets) : textures_(assets.size())
    {
        for (std::size_t i = 0; i < assets.size(); ++i) {
            try {
                const auto image = decodeChannel(assets[i], false);
                const int width = std::min(image.width, 128);
                const int height = std::min(image.height, 128);
                std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        const auto src = (static_cast<std::size_t>(y * image.height / height) * image.width +
                                          x * image.width / width) * 4;
                        const auto dst = (static_cast<std::size_t>(y) * width + x) * 4;
                        std::copy_n(image.pixels[0].data() + src, 4, pixels.data() + dst);
                    }
                }
                glGenTextures(1, &textures_[i]);
                glBindTexture(GL_TEXTURE_2D, textures_[i]);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            } catch (const std::exception& error) {
                std::cerr << "Thumbnail: " << error.what() << '\n';
            }
        }
    }
    ~ChannelThumbnails() { glDeleteTextures(static_cast<GLsizei>(textures_.size()), textures_.data()); }
    ChannelThumbnails(const ChannelThumbnails&) = delete;
    ChannelThumbnails& operator=(const ChannelThumbnails&) = delete;
    unsigned operator[](std::size_t index) const { return textures_[index]; }

private:
    std::vector<unsigned> textures_;
};

void drawChannelCards(std::array<ChannelSelection, 4>& channels,
                      const std::vector<ChannelAsset>& assets, const ChannelThumbnails& thumbnails,
                      const std::array<bool, 4>& enabledBuffers, const ImageRenderer& renderer,
                      ImVec2 size, bool& compilePending)
{
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        ImGui::BeginGroup();
        auto& channel = channels[i];
        unsigned texture = 0;
        bool flipPreview = false;
        if (channel.buffer >= 0) {
            texture = renderer.bufferTexture(channel.buffer);
            flipPreview = true;
        } else if (channel.asset >= 0) {
            texture = thumbnails[static_cast<std::size_t>(channel.asset)];
            flipPreview = !channel.flip && !assets[channel.asset].cube;
        }
        const auto start = ImGui::GetCursorScreenPos();
        const ImVec2 end(start.x + size.x, start.y + size.y);
        if (ImGui::InvisibleButton("channel", size)) ImGui::OpenPopup("Channel settings");
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(start, end, IM_COL32(8, 12, 18, 255), 4.0f);
        if (texture) {
            const ImVec2 uv0 = flipPreview ? ImVec2(0, 1) : ImVec2(0, 0);
            const ImVec2 uv1 = flipPreview ? ImVec2(1, 0) : ImVec2(1, 1);
            draw->AddImage(static_cast<ImTextureID>(texture), start, end, uv0, uv1);
        }
        draw->AddRect(start, end, IM_COL32(88, 103, 122, 255), 4.0f);
        ImGui::Text("iChannel%d", i);
        if (ImGui::BeginPopup("Channel settings")) {
            ImGui::Text("iChannel%d", i);
            if (ImGui::Selectable("None", channel.asset < 0 && channel.buffer < 0)) {
                channel.asset = channel.buffer = -1;
                compilePending = true;
            }
            for (int buffer = 0; buffer < 4; ++buffer) {
                if (!enabledBuffers[buffer]) continue;
                const auto label = std::string("Buffer ") + static_cast<char>('A' + buffer);
                if (ImGui::Selectable(label.c_str(), channel.buffer == buffer)) {
                    channel.asset = -1;
                    channel.buffer = buffer;
                    compilePending = true;
                }
            }
            ImGui::BeginDisabled(channel.asset < 0 && channel.buffer < 0);
            ImGui::SetNextItemWidth(100);
            if (ImGui::Combo("Filter", &channel.filter, "Nearest\0Linear\0Mipmap\0")) compilePending = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("Repeat", &channel.repeat)) compilePending = true;
            ImGui::SameLine();
            ImGui::BeginDisabled(channel.asset < 0 || assets[channel.asset].cube);
            if (ImGui::Checkbox("Flip Y", &channel.flip)) compilePending = true;
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            ImGui::SeparatorText("Textures and cubemaps");
            ImGui::BeginChild("assets", {370, 220}, ImGuiChildFlags_None);
            for (int asset = 0; asset < static_cast<int>(assets.size()); ++asset) {
                ImGui::PushID(asset);
                if (asset % 4 != 0) ImGui::SameLine();
                if (thumbnails[asset]) {
                    if (ImGui::ImageButton("asset", static_cast<ImTextureID>(thumbnails[asset]), {76, 56})) {
                        channel.asset = asset;
                        channel.buffer = -1;
                        compilePending = true;
                    }
                } else if (ImGui::Button("Unavailable", {76, 56})) {
                    channel.asset = asset;
                    channel.buffer = -1;
                    compilePending = true;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s%s", assets[asset].cube ? "Cubemap: " : "Texture: ",
                                                             assets[asset].path.filename().string().c_str());
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }
}

void runEditor(GLFWwindow* window, ImFont* codeFont)
{
    ImageRenderer renderer;
    std::array<TextEditor, 6> editors;
    for (auto& editor : editors) {
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetPalette(TextEditor::GetDarkPalette());
        editor.SetShowWhitespacesEnabled(false);
    }
    editors[0].SetText(defaultShader);
    const auto assets = channelAssets(FRAGMENTOY_RESOURCES);
    const ChannelThumbnails thumbnails(assets);
    std::array<std::array<ChannelSelection, 4>, 5> selections;
    std::array<bool, 4> enabledBuffers{};
    bool commonEnabled = false;
    int selected = 0;
    int requestedTab = -1;
    bool compilePending = true;
    std::string diagnostic;
    auto compile = [&] {
        try {
            ImageProject project;
            if (commonEnabled) project.common = editors[5].GetText();
            auto populate = [&](ImagePass& pass, int index) {
                pass.source = editors[index].GetText();
                for (std::size_t i = 0; i < selections[index].size(); ++i) {
                    const auto& selection = selections[index][i];
                    auto& channel = pass.channels[i];
                    if (selection.asset >= 0) channel = decodeChannel(assets[selection.asset], selection.flip);
                    channel.buffer = selection.buffer;
                    channel.filter = static_cast<ImageChannel::Filter>(selection.filter);
                    channel.repeat = selection.repeat;
                }
            };
            populate(project.image, 0);
            for (int i = 0; i < 4; ++i) {
                if (enabledBuffers[i]) {
                    project.buffers[i].emplace();
                    populate(*project.buffers[i], i + 1);
                }
            }
            renderer.compile(project, diagnostic);
        } catch (const std::exception& error) {
            diagnostic = error.what();
        }
    };

    ImageFrame frame;
    ImageFrame renderedFrame;
    bool haveRenderedFrame = false;
    double previous = glfwGetTime();
    bool dragging = false;
    bool paused = false;
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (compilePending) {
            compilePending = false;
            compile();
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        const float horizontalMargin = std::clamp(viewport->WorkSize.x * 0.014f, 16.0f, 26.0f);
        const float verticalMargin = std::clamp(viewport->WorkSize.y * 0.018f, 16.0f, 26.0f);
        const float columnGap = std::clamp(viewport->WorkSize.x * 0.017f, 20.0f, 32.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(horizontalMargin, verticalMargin));
        ImGui::Begin("Fragmentoy", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar();
        const auto available = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("Preview column", {std::floor((available.x - columnGap) * 0.5f), 0});
        const auto content = ImGui::GetContentRegionAvail();
        const float previewWidth = std::max(0.0f, std::min(content.x, (content.y - 35.0f) * 16.0f / 9.0f));
        const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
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
                if (!dragging) frame.mouse[2] = -std::abs(frame.mouse[2]);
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
            const auto& displayFrame = paused && haveRenderedFrame ? renderedFrame : frame;
            const bool advanced = renderer.render(width, height, displayFrame, !paused);
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, 255));
            if (renderer.texture())
                draw->AddImage(static_cast<ImTextureID>(renderer.texture()), origin,
                               {origin.x + size.x, origin.y + size.y}, {0, 1}, {1, 0});
            if (advanced) {
                renderedFrame = frame;
                haveRenderedFrame = true;
                ++frame.frame;
            }
        } else {
            previous = glfwGetTime();
        }
        if (ImGui::Button("Restart")) {
            frame = {};
            haveRenderedFrame = false;
            renderer.restart();
            dragging = false;
            previous = glfwGetTime();
        }
        ImGui::SameLine();
        if (ImGui::Button(paused ? "Play" : "Pause")) {
            paused = !paused;
            previous = glfwGetTime();
        }
        ImGui::SameLine();
        ImGui::Text("%.2f s   %.1f fps   %d x %d", frame.time, frame.rate, width, height);
        ImGui::EndChild();
        ImGui::SameLine(0, columnGap);

        ImGui::BeginChild("Editor column", {0, 0});
        if (ImGui::BeginTabBar("Passes")) {
            if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Leading)) ImGui::OpenPopup("Add pass");
            if (ImGui::BeginPopup("Add pass")) {
                if (!commonEnabled && ImGui::MenuItem("Common")) { commonEnabled = true; requestedTab = 5; }
                for (int i = 0; i < 4; ++i) {
                    const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                    if (!enabledBuffers[i] && ImGui::MenuItem(label.c_str())) {
                        enabledBuffers[i] = true;
                        editors[i + 1].SetText(defaultBuffer);
                        requestedTab = i + 1;
                        compilePending = true;
                    }
                }
                ImGui::EndPopup();
            }
            if (ImGui::BeginTabItem("Image", nullptr, requestedTab == 0 ? ImGuiTabItemFlags_SetSelected : 0)) {
                selected = 0;
                ImGui::EndTabItem();
            }
            for (int i = 0; i < 4; ++i) {
                if (!enabledBuffers[i]) continue;
                const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                if (ImGui::BeginTabItem(label.c_str(), &enabledBuffers[i], requestedTab == i + 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
                    selected = i + 1;
                    ImGui::EndTabItem();
                }
                if (!enabledBuffers[i]) {
                    for (auto& pass : selections)
                        for (auto& channel : pass)
                            if (channel.buffer == i) channel.buffer = -1;
                    if (selected == i + 1) { selected = 0; requestedTab = 0; }
                    compilePending = true;
                }
            }
            if (commonEnabled) {
                if (ImGui::BeginTabItem("Common", &commonEnabled, requestedTab == 5 ? ImGuiTabItemFlags_SetSelected : 0)) {
                    selected = 5;
                    ImGui::EndTabItem();
                }
                if (!commonEnabled) {
                    if (selected == 5) { selected = 0; requestedTab = 0; }
                    compilePending = true;
                }
            }
            ImGui::EndTabBar();
            if (requestedTab == selected) requestedTab = -1;
        }
        if (ImGui::CollapsingHeader("Shader Inputs"))
            ImGui::TextWrapped("iResolution  iTime  iTimeDelta  iFrame  iFrameRate  iMouse  iDate  "
                               "iSampleRate  iChannelTime  iChannelResolution  iChannel0-3");
        const auto& style = ImGui::GetStyle();
        const float cardWidth = std::max(24.0f, (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x * 3.0f) / 4.0f);
        const ImVec2 cardSize(cardWidth, std::clamp(cardWidth * 0.56f, 50.0f, 110.0f));
        const float cardHeight = selected == 5 ? 0.0f : cardSize.y + ImGui::GetTextLineHeight() + style.ItemSpacing.y;
        const float footerHeight = cardHeight + ImGui::GetFrameHeight() + style.ItemSpacing.y * 2.0f;
        const float editorHeight = std::max(60.0f, ImGui::GetContentRegionAvail().y - footerHeight);
        ImGui::PushFont(codeFont, codeFontSize);
        ImGui::PushID(selected);
        editors[selected].Render("Shader editor", {0, editorHeight}, ImGuiChildFlags_Borders);
        ImGui::PopID();
        ImGui::PopFont();
        if (ImGui::Button("Compile")) compilePending = true;
        ImGui::SameLine();
        if (diagnostic.empty()) ImGui::TextUnformatted("Compiled");
        else if (ImGui::Button("Compilation errors")) ImGui::OpenPopup("Diagnostics");
        ImGui::SameLine();
        ImGui::Text("%zu chars", editors[selected].GetText().size());
        const float diagnosticWidth = std::max(1.0f, std::min(720.0f, viewport->WorkSize.x - 2.0f * horizontalMargin));
        const float diagnosticHeight = std::max(1.0f, viewport->WorkSize.y * 0.65f);
        ImGui::SetNextWindowSizeConstraints({diagnosticWidth, 0.0f}, {diagnosticWidth, diagnosticHeight});
        if (ImGui::BeginPopup("Diagnostics")) {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(diagnostic.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndPopup();
        }
        if (selected != 5)
            drawChannelCards(selections[selected], assets, thumbnails, enabledBuffers, renderer, cardSize, compilePending);
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();

        int framebufferWidth = 0, framebufferHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, framebufferWidth, framebufferHeight);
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
