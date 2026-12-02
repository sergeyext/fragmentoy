#include "ChannelAssets.hpp"
#include "ImageRenderer.hpp"
#include "project/ProjectFile.hpp"

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <TextEditor.h>
#include <nfd.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <nfd_glfw3.h>
#ifdef None
#undef None
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>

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

enum class PlaybackIcon { Restart, Play, Pause, Record, Sound, Fullscreen };

bool playbackButton(const char* label, PlaybackIcon icon, float size)
{
    ImGui::PushID(label);
    const bool pressed = ImGui::Button("##icon", {size, size});
    ImGui::SetItemTooltip("%s", label);
    const auto min = ImGui::GetItemRectMin();
    const auto max = ImGui::GetItemRectMax();
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float unit = size / 24.0f;
    const auto point = [&](float x, float y) { return ImVec2(center.x + x * unit, center.y + y * unit); };
    auto* draw = ImGui::GetWindowDrawList();
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    switch (icon) {
    case PlaybackIcon::Restart:
        draw->AddRectFilled(point(-6, -6), point(-4, 6), color);
        draw->AddTriangleFilled(point(-3, 0), point(4, -6), point(4, 6), color);
        break;
    case PlaybackIcon::Play:
        draw->AddTriangleFilled(point(-4, -6), point(6, 0), point(-4, 6), color);
        break;
    case PlaybackIcon::Pause:
        draw->AddRectFilled(point(-5, -6), point(-2, 6), color);
        draw->AddRectFilled(point(2, -6), point(5, 6), color);
        break;
    case PlaybackIcon::Record: {
        draw->AddCircleFilled(point(0, -4), 3.5f * unit, color);
        constexpr char labelText[] = "REC";
        const float textSize = 8.0f * unit;
        const float textWidth = ImGui::GetFont()->CalcTextSizeA(textSize, 100.0f, 0, labelText).x;
        draw->AddText(ImGui::GetFont(), textSize, {center.x - textWidth * 0.5f, point(0, 1).y}, color, labelText);
        break;
    }
    case PlaybackIcon::Sound: {
        draw->AddRectFilled(point(-8, -2), point(-5, 2), color);
        draw->AddQuadFilled(point(-5, -2), point(0, -6), point(0, 6), point(-5, 2), color);
        for (const float offset : {0.0f, 3.0f}) {
            const ImVec2 wave[] = {point(2 + offset, -3 - offset), point(4 + offset, 0), point(2 + offset, 3 + offset)};
            draw->AddPolyline(wave, 3, color, 1.4f * unit, ImDrawFlags_None);
        }
        break;
    }
    case PlaybackIcon::Fullscreen:
        for (const float x : {-1.0f, 1.0f})
            for (const float y : {-1.0f, 1.0f}) {
                const ImVec2 corner[] = {point(x * 6, y * 2), point(x * 6, y * 6), point(x * 2, y * 6)};
                draw->AddPolyline(corner, 3, color, 1.8f * unit, ImDrawFlags_None);
            }
        break;
    }
    ImGui::PopID();
    return pressed;
}

struct WindowedPlacement {
    int x = 0, y = 0, width = 0, height = 0;
};

GLFWmonitor* previewMonitor(const WindowedPlacement& window)
{
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
        int count = 0;
        auto** monitors = glfwGetMonitors(&count);
        const int centerX = window.x + window.width / 2;
        const int centerY = window.y + window.height / 2;
        for (int i = 0; i < count; ++i) {
            int x = 0, y = 0;
            glfwGetMonitorPos(monitors[i], &x, &y);
            const auto* mode = glfwGetVideoMode(monitors[i]);
            if (mode && centerX >= x && centerX < x + mode->width && centerY >= y && centerY < y + mode->height)
                return monitors[i];
        }
    }
    return glfwGetPrimaryMonitor();
}

std::string currentLocalDate()
{
    const auto now = std::time(nullptr);
    const auto* local = std::localtime(&now);
    char date[11]{};
    if (!local || std::strftime(date, sizeof(date), "%Y-%m-%d", local) == 0)
        throw std::runtime_error("Cannot determine the project creation date");
    return date;
}

void editMetadataField(const char* label, const char* placeholder, std::string& value, bool multiline)
{
    ImGui::PushID(label);
    ImGui::BeginGroup();
    ImGui::TextDisabled("%s", label);
    ImGui::SameLine();
    if (value.empty()) ImGui::TextDisabled("%s", placeholder);
    else if (multiline) ImGui::TextWrapped("%s", value.c_str());
    else ImGui::TextUnformatted(value.c_str());
    ImGui::EndGroup();
    if (ImGui::IsItemClicked()) ImGui::OpenPopup("Edit");
    if (ImGui::BeginPopup("Edit")) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(350.0f);
        const bool accept = multiline
            ? ImGui::InputTextMultiline("##value", &value, {350.0f, 110.0f}, ImGuiInputTextFlags_EnterReturnsTrue)
            : ImGui::InputTextWithHint("##value", placeholder, &value, ImGuiInputTextFlags_EnterReturnsTrue);
        if (accept) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopID();
}

namespace fs = std::filesystem;

fs::path utf8Path(const std::string& value)
{
    const auto* first = reinterpret_cast<const char8_t*>(value.data());
    return fs::path(std::u8string(first, first + value.size()));
}

std::string pathUtf8(const fs::path& path)
{
    const auto bytes = path.generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

void rebasePaths(Project& project, const fs::path& oldPath, const fs::path& newPath)
{
    auto rebase = [&](ProjectPass& pass) {
        for (auto& channel : pass.channels) {
            if (channel.assetPath.empty()) continue;
            if (oldPath.empty()) throw std::runtime_error("Relative asset has no project directory");
            const auto absolute = fs::absolute(oldPath.parent_path() / utf8Path(channel.assetPath));
            const auto relative = fs::relative(absolute, fs::absolute(newPath.parent_path()));
            if (relative.empty())
                throw std::runtime_error("Cannot express asset path relative to the new project location");
            channel.assetPath = pathUtf8(relative);
        }
    };
    rebase(project.image);
    for (auto& pass : project.buffers)
        if (pass) rebase(*pass);
}

// Thumbnails have independent GL ownership and survive every ImGui draw submission.
class ChannelThumbnails {
public:
    explicit ChannelThumbnails(const std::vector<ChannelAsset>& assets)
    {
        for (const auto& asset : assets) add(asset);
    }
    unsigned add(const ChannelAsset& asset)
    {
        unsigned texture = 0;
        try {
            const auto image = decodeChannel(asset, false);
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
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } catch (const std::exception& error) {
            std::cerr << "Thumbnail: " << error.what() << '\n';
        }
        textures_.push_back(texture);
        return texture;
    }
    ~ChannelThumbnails() { truncate(0); }
    ChannelThumbnails(const ChannelThumbnails&) = delete;
    ChannelThumbnails& operator=(const ChannelThumbnails&) = delete;
    unsigned operator[](std::size_t index) const { return textures_[index]; }
    void truncate(std::size_t count)
    {
        if (count < textures_.size()) {
            glDeleteTextures(static_cast<GLsizei>(textures_.size() - count), textures_.data() + count);
            textures_.resize(count);
        }
    }

private:
    std::vector<unsigned> textures_;
};

void drawChannelAssets(ProjectChannel& channel, ChannelSource source, std::span<const ChannelAsset> assets,
                       const ChannelThumbnails& thumbnails, bool& compilePending)
{
    const bool cube = source == ChannelSource::Cubemap;
    const ImVec2 previewSize(76, 56);
    const auto& style = ImGui::GetStyle();
    const float spacing = style.ItemSpacing.x;
    const float cellWidth = previewSize.x + style.FramePadding.x * 2.0f + spacing;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / cellWidth));
    int visible = 0;
    for (std::size_t i = 0; i < assets.size(); ++i) {
        const auto& asset = assets[i];
        if (asset.cube != cube)
            continue;
        ImGui::PushID(static_cast<int>(i));
        if (visible++ % columns != 0)
            ImGui::SameLine();
        const bool selected = thumbnails[i]
            ? ImGui::ImageButton("asset", static_cast<ImTextureID>(thumbnails[i]), previewSize)
            : ImGui::Button("Unavailable", previewSize);
        if (selected) {
            channel.source = source;
            channel.assetId = pathUtf8(asset.path.stem());
            channel.assetPath.clear();
            channel.buffer = -1;
            compilePending = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", pathUtf8(asset.path.filename()).c_str());
        ImGui::PopID();
    }
}

void drawChannelSourceTabs(ProjectChannel& channel, const Project& project, std::span<const ChannelAsset> assets,
                           const ChannelThumbnails& thumbnails, bool& compilePending)
{
    if (!ImGui::BeginTabBar("Sources", ImGuiTabBarFlags_FittingPolicyScroll))
        return;

    const bool opening = ImGui::IsWindowAppearing();
    const auto selectOnOpen = [opening](bool matches) -> ImGuiTabItemFlags {
        return opening && matches ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    };
    const auto source = channel.source;
    const auto viewportSize = ImGui::GetMainViewport()->WorkSize;
    const ImVec2 bodySize(std::clamp(viewportSize.x - 32.0f, 120.0f, 370.0f),
                          std::clamp(viewportSize.y - 130.0f, 72.0f, 220.0f));

    const bool misc = source == ChannelSource::None || source == ChannelSource::Buffer ||
                      source == ChannelSource::Keyboard;
    if (ImGui::BeginTabItem("Misc", nullptr, selectOnOpen(misc))) {
        if (ImGui::BeginChild("source list", bodySize)) {
            if (ImGui::Selectable("None", source == ChannelSource::None)) {
                channel.source = ChannelSource::None;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
            for (int buffer = 0; buffer < 4; ++buffer) {
                if (!project.buffers[buffer])
                    continue;
                const auto label = std::string("Buffer ") + static_cast<char>('A' + buffer);
                if (ImGui::Selectable(label.c_str(), source == ChannelSource::Buffer && channel.buffer == buffer)) {
                    channel.source = ChannelSource::Buffer;
                    channel.assetId.clear();
                    channel.assetPath.clear();
                    channel.buffer = buffer;
                    compilePending = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            if (source == ChannelSource::Keyboard)
                ImGui::TextDisabled("Keyboard input is unavailable.");
        }
        ImGui::EndChild();
        ImGui::EndTabItem();
    }
    for (const auto media : {ChannelSource::Texture2D, ChannelSource::Cubemap}) {
        const char* label = media == ChannelSource::Texture2D ? "Textures" : "Cubemaps";
        if (ImGui::BeginTabItem(label, nullptr, selectOnOpen(source == media))) {
            if (ImGui::BeginChild("source list", bodySize))
                drawChannelAssets(channel, media, assets, thumbnails, compilePending);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
    }
    const auto unavailableTab = [&](const char* label, const char* message, bool matches = false) {
        if (ImGui::BeginTabItem(label, nullptr, selectOnOpen(matches))) {
            if (ImGui::BeginChild("source list", bodySize))
                ImGui::TextWrapped("%s", message);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
    };
    unavailableTab("Volumes", "Volume textures are unavailable.", source == ChannelSource::Volume);
    unavailableTab("Videos", "Video inputs are unavailable.");
    unavailableTab("Music", "Music inputs are unavailable.");
    ImGui::EndTabBar();
}

void drawChannelCards(std::array<ProjectChannel, 4>& channels,
                      const std::vector<ChannelAsset>& assets, const ChannelThumbnails& thumbnails,
                      const Project& project, const fs::path& projectPath, const ImageRenderer& renderer,
                      std::size_t catalogSize, ImVec2 size, bool& compilePending)
{
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        ImGui::BeginGroup();
        auto& channel = channels[i];
        unsigned texture = 0;
        bool flipPreview = false;
        if (channel.source == ChannelSource::Buffer) {
            texture = renderer.bufferTexture(channel.buffer);
            flipPreview = true;
        } else if (channel.source == ChannelSource::Texture2D || channel.source == ChannelSource::Cubemap) {
            try {
                const auto resolved = resolveChannelAsset(channel, std::span(assets).first(catalogSize), projectPath);
                const auto found = std::find_if(assets.begin(), assets.end(), [&](const ChannelAsset& asset) {
                    return asset.path == resolved.path && asset.cube == resolved.cube;
                });
                if (found != assets.end()) texture = thumbnails[static_cast<std::size_t>(found - assets.begin())];
            } catch (const std::exception&) {
                // Open validates bindings before the project is published.
            }
            flipPreview = !channel.sampler.flipY && channel.source == ChannelSource::Texture2D;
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
        if (channel.source == ChannelSource::Keyboard || channel.source == ChannelSource::Volume)
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Unsupported %s channel",
                channel.source == ChannelSource::Keyboard ? "keyboard" : "volume");
        if (ImGui::BeginPopup("Channel settings")) {
            ImGui::Text("iChannel%d", i);
            ImGui::BeginDisabled(channel.source == ChannelSource::None);
            ImGui::SetNextItemWidth(100);
            int filter = static_cast<int>(channel.sampler.filter);
            if (ImGui::Combo("Filter", &filter, "Nearest\0Linear\0Mipmap\0")) {
                channel.sampler.filter = static_cast<ProjectSampler::Filter>(filter);
                compilePending = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Repeat", &channel.sampler.repeat)) compilePending = true;
            ImGui::SameLine();
            ImGui::BeginDisabled(channel.source != ChannelSource::Texture2D);
            if (ImGui::Checkbox("Flip Y", &channel.sampler.flipY)) compilePending = true;
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            drawChannelSourceTabs(channel, project, std::span(assets).first(catalogSize), thumbnails, compilePending);
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }
}

void runEditor(GLFWwindow* window, ImFont* codeFont, bool dialogsAvailable)
{
    auto renderer = std::make_unique<ImageRenderer>();
    std::array<TextEditor, 6> editors;
    for (auto& editor : editors) {
        editor.SetLanguage(TextEditor::LookupLanguage("GLSL"));
        editor.SetPalette(TextEditor::GetDarkPalette());
        editor.SetShowWhitespacesEnabled(false);
    }
    Project project;
    project.image.source = defaultShader;
    editors[0].SetText(project.image.source);
    auto assets = channelAssets(FRAGMENTOY_RESOURCES);
    for (auto& asset : assets) asset.path = fs::weakly_canonical(asset.path);
    const auto catalogSize = assets.size();
    ChannelThumbnails thumbnails(assets);
    fs::path projectPath;
    Project savedProject = project;
    int selected = 0;
    int requestedTab = -1;
    bool compilePending = true;
    bool shortcutCompilePending = false;
    double compileFlashUntil = 0;
    bool compileFlashSuccess = false;
    double saveFlashUntil = 0;
    bool resetRenderer = false;
    std::string diagnostic;
    std::string projectError;
    enum class Action { None, New, Open, Close };
    Action pendingAction = Action::None;
    Action confirmedAction = Action::None;
    bool showConfirm = false;
    Action confirmAction = Action::None;
    bool showError = false;
    bool projectErrorOpen = false;

    for (int i = 0; i < 6; ++i) {
        editors[i].SetTransactionCallback([&, i](const auto&) {
            if (i == 0) project.image.source = editors[i].GetText();
            else if (i == 5 && project.common) *project.common = editors[i].GetText();
            else if (i >= 1 && i <= 4 && project.buffers[i - 1])
                project.buffers[i - 1]->source = editors[i].GetText();
        });
    }
    auto publish = [&](Project loaded, const fs::path& path) {
        project = std::move(loaded);
        projectPath = path;
        editors[0].SetText(project.image.source);
        for (int i = 0; i < 4; ++i)
            editors[i + 1].SetText(project.buffers[i] ? project.buffers[i]->source : "");
        editors[5].SetText(project.common ? *project.common : "");
        savedProject = project;
        selected = 0;
        requestedTab = 0;
        compilePending = true;
        resetRenderer = true;
        diagnostic.clear();
    };
    auto fail = [&](const std::string& message) {
        projectError = message;
        std::cerr << message << '\n';
        showError = true;
        projectErrorOpen = true;
    };
    auto choosePath = [&](bool save) -> fs::path {
        if (!dialogsAvailable) throw std::runtime_error("Native file dialogs are unavailable");
        nfdu8char_t* raw = nullptr;
        const nfdu8filteritem_t filter[] = {{"Fragmentoy project", "json"}};
        nfdwindowhandle_t parent{};
        NFD_GetNativeWindowFromGLFWWindow(window, &parent);
        const auto directory = pathUtf8(projectPath.parent_path());
        const auto defaultName = projectPath.empty() ? std::string("project.fragmentoy.json")
                                                     : pathUtf8(projectPath.filename());
        nfdresult_t result;
        if (save) {
            nfdsavedialogu8args_t args{};
            args.filterList = filter; args.filterCount = 1; args.parentWindow = parent;
            args.defaultPath = directory.empty() ? nullptr : directory.c_str();
            args.defaultName = defaultName.c_str();
            result = NFD_SaveDialogU8_With(&raw, &args);
        } else {
            nfdopendialogu8args_t args{};
            args.filterList = filter; args.filterCount = 1; args.parentWindow = parent;
            args.defaultPath = directory.empty() ? nullptr : directory.c_str();
            result = NFD_OpenDialogU8_With(&raw, &args);
        }
        if (result == NFD_CANCEL) return {};
        if (result != NFD_OKAY) throw std::runtime_error(std::string("File dialog: ") + NFD_GetError());
        const std::unique_ptr<nfdu8char_t, decltype(&NFD_FreePathU8)> path(raw, NFD_FreePathU8);
        return fs::absolute(utf8Path(path.get()));
    };
    auto save = [&](bool saveAs) -> bool {
        try {
            fs::path path = saveAs || projectPath.empty() ? choosePath(true) : projectPath;
            if (path.empty()) return false;
            Project candidate = project;
            if (candidate.metadata.createdDate.empty()) candidate.metadata.createdDate = currentLocalDate();
            if (!projectPath.empty() && path != projectPath) rebasePaths(candidate, projectPath, path);
            saveProject(path, candidate);
            project = std::move(candidate);
            projectPath = path;
            savedProject = project;
            return true;
        } catch (const std::exception& error) {
            fail(error.what());
            return false;
        }
    };
    auto open = [&] {
        try {
            const auto path = choosePath(false);
            if (path.empty()) return;
            std::vector<std::string> warnings;
            Project candidate = loadProject(path, warnings);
            for (const auto& warning : warnings) std::cerr << warning << '\n';
            auto validate = [&](const ProjectPass& pass) {
                for (const auto& channel : pass.channels) {
                    if (channel.source != ChannelSource::Texture2D && channel.source != ChannelSource::Cubemap) continue;
                    const auto asset = resolveChannelAsset(channel, std::span(assets).first(catalogSize), path);
                    decodeChannel(asset, channel.sampler.flipY);
                }
            };
            validate(candidate.image);
            for (const auto& pass : candidate.buffers) if (pass) validate(*pass);
            assets.resize(catalogSize);
            thumbnails.truncate(catalogSize);
            auto addThumbnails = [&](const ProjectPass& pass) {
                for (const auto& channel : pass.channels) {
                    if (channel.assetPath.empty() ||
                        (channel.source != ChannelSource::Texture2D && channel.source != ChannelSource::Cubemap)) continue;
                    const auto asset = resolveChannelAsset(channel, std::span(assets).first(catalogSize), path);
                    const auto found = std::find_if(assets.begin(), assets.end(), [&](const ChannelAsset& item) {
                        return item.path == asset.path && item.cube == asset.cube;
                    });
                    if (found == assets.end()) { assets.push_back(asset); thumbnails.add(asset); }
                }
            };
            addThumbnails(candidate.image);
            for (const auto& pass : candidate.buffers) if (pass) addThumbnails(*pass);
            publish(std::move(candidate), path);
        } catch (const std::exception& error) {
            fail(error.what());
        }
    };
    auto compile = [&] {
        try {
            ImageProject rendered;
            if (project.common) rendered.common = *project.common;
            auto populate = [&](ImagePass& pass, const ProjectPass& authored) {
                pass.source = authored.source;
                for (std::size_t i = 0; i < authored.channels.size(); ++i) {
                    const auto& selection = authored.channels[i];
                    auto& channel = pass.channels[i];
                    if (selection.source == ChannelSource::Texture2D || selection.source == ChannelSource::Cubemap)
                        channel = decodeChannel(resolveChannelAsset(selection, std::span(assets).first(catalogSize), projectPath), selection.sampler.flipY);
                    if (selection.source == ChannelSource::Buffer) channel.buffer = selection.buffer;
                    channel.filter = static_cast<ImageChannel::Filter>(selection.sampler.filter);
                    channel.repeat = selection.sampler.repeat;
                }
            };
            populate(rendered.image, project.image);
            for (int i = 0; i < 4; ++i) {
                if (project.buffers[i]) {
                    rendered.buffers[i].emplace();
                    populate(*rendered.buffers[i], *project.buffers[i]);
                }
            }
            return renderer->compile(rendered, diagnostic);
        } catch (const std::exception& error) {
            diagnostic = error.what();
            std::cerr << diagnostic << '\n';
            return false;
        }
    };

    ImageFrame frame;
    ImageFrame renderedFrame;
    bool haveRenderedFrame = false;
    double previous = glfwGetTime();
    bool dragging = false;
    bool paused = false;
    auto drawPreview = [&](ImVec2 size) {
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
            const bool advanced = renderer->render(width, height, displayFrame, !paused);
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(origin, {origin.x + size.x, origin.y + size.y}, IM_COL32(0, 0, 0, 255));
            if (renderer->texture())
                draw->AddImage(static_cast<ImTextureID>(renderer->texture()), origin,
                               {origin.x + size.x, origin.y + size.y}, {0, 1}, {1, 0});
            if (advanced) {
                renderedFrame = frame;
                haveRenderedFrame = true;
                ++frame.frame;
            }
        } else {
            previous = glfwGetTime();
        }
        return std::array{width, height};
    };

    const auto present = [&](const ImGuiViewport* viewport) {
        if (const double remaining = saveFlashUntil - glfwGetTime(); remaining > 0) {
            const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
            ImGui::GetForegroundDrawList()->AddRect(viewport->Pos,
                {viewport->Pos.x + viewport->Size.x, viewport->Pos.y + viewport->Size.y},
                IM_COL32(50, 135, 255, alpha), 0.0f, 5.0f);
        }
        ImGui::Render();

        int framebufferWidth = 0, framebufferHeight = 0;
        glfwGetFramebufferSize(window, &framebufferWidth, &framebufferHeight);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, framebufferWidth, framebufferHeight);
        glClearColor(0.07f, 0.07f, 0.07f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    };

    WindowedPlacement windowed;
    bool toggleFullscreen = false;
    while (true) {
        glfwPollEvents();
        if (std::exchange(toggleFullscreen, false)) {
            if (glfwGetWindowMonitor(window)) {
                glfwSetWindowMonitor(window, nullptr, windowed.x, windowed.y,
                                     windowed.width, windowed.height, GLFW_DONT_CARE);
            } else {
                if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
                    glfwGetWindowPos(window, &windowed.x, &windowed.y);
                glfwGetWindowSize(window, &windowed.width, &windowed.height);
                auto* monitor = previewMonitor(windowed);
                if (const auto* mode = monitor ? glfwGetVideoMode(monitor) : nullptr)
                    glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
            }
            dragging = false;
        }
        const bool fullscreen = glfwGetWindowMonitor(window) != nullptr;
        if (glfwWindowShouldClose(window)) {
            glfwSetWindowShouldClose(window, GLFW_FALSE);
            pendingAction = Action::Close;
        }
        if (pendingAction != Action::None) {
            if (project != savedProject) {
                showConfirm = true;
                confirmAction = pendingAction;
                pendingAction = Action::None;
            } else {
                confirmedAction = pendingAction;
                pendingAction = Action::None;
            }
        }
        if (confirmedAction != Action::None) {
            const auto action = std::exchange(confirmedAction, Action::None);
            if (action == Action::Close) break;
            if (action == Action::Open) open();
            if (action == Action::New) {
                Project fresh;
                fresh.image.source = defaultShader;
                assets.resize(catalogSize);
                thumbnails.truncate(catalogSize);
                publish(std::move(fresh), {});
            }
        }
        if (resetRenderer) {
            renderer = std::make_unique<ImageRenderer>();
            resetRenderer = false;
            frame = {};
            haveRenderedFrame = false;
            previous = glfwGetTime();
            dragging = false;
            paused = false;
        }
        if (compilePending) {
            compilePending = false;
            const bool success = compile();
            if (shortcutCompilePending) {
                compileFlashSuccess = success;
                compileFlashUntil = glfwGetTime() + 1.0;
                shortcutCompilePending = false;
            }
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (fullscreen && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            toggleFullscreen = true;
        const bool modalOpen = confirmAction != Action::None || showConfirm || projectErrorOpen;
        if (!modalOpen) {
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) pendingAction = Action::Open;
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && save(false))
                saveFlashUntil = glfwGetTime() + 1.0;
            if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_Enter) ||
                ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_KeypadEnter)) {
                compilePending = true;
                shortcutCompilePending = true;
            }
        }

        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        const float horizontalMargin = std::clamp(viewport->WorkSize.x * 0.014f, 16.0f, 26.0f);
        const float verticalMargin = std::clamp(viewport->WorkSize.y * 0.018f, 16.0f, 26.0f);
        const float columnGap = std::clamp(viewport->WorkSize.x * 0.017f, 20.0f, 32.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                            fullscreen ? ImVec2(0, 0) : ImVec2(horizontalMargin, verticalMargin));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, fullscreen ? 0.0f : ImGui::GetStyle().WindowBorderSize);
        if (fullscreen)
            ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
        const auto windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
        ImGui::Begin("Fragmentoy", nullptr, windowFlags | (fullscreen ? 0 : ImGuiWindowFlags_MenuBar));
        if (fullscreen)
            ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if (ImGui::BeginMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::MenuItem("New")) pendingAction = Action::New;
                if (ImGui::MenuItem("Open...", "Ctrl+O")) pendingAction = Action::Open;
                if (ImGui::MenuItem("Save", "Ctrl+S")) save(false);
                if (ImGui::MenuItem("Save As...")) save(true);
                ImGui::EndMenu();
            }
            const auto name = projectPath.empty() ? std::string("Untitled") : pathUtf8(projectPath.filename());
            ImGui::Text("%s%s", name.c_str(), project == savedProject ? "" : " *");
            ImGui::EndMenuBar();
        }
        if (showConfirm) { ImGui::OpenPopup("Unsaved changes"); showConfirm = false; }
        if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Save changes to the current project?");
            if (ImGui::Button("Save")) {
                if (save(false)) { confirmedAction = confirmAction; confirmAction = Action::None; ImGui::CloseCurrentPopup(); }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) { confirmedAction = confirmAction; confirmAction = Action::None; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) { confirmAction = Action::None; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
        if (showError) { ImGui::OpenPopup("Project error"); showError = false; }
        const float projectErrorWidth = std::max(1.0f, std::min(540.0f, viewport->WorkSize.x - horizontalMargin * 2));
        ImGui::SetNextWindowSizeConstraints({projectErrorWidth, 0}, {projectErrorWidth, viewport->WorkSize.y * 0.65f});
        ImGui::SetNextWindowPos(viewport->GetWorkCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Project error", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s", projectError.c_str());
            if (ImGui::Button("OK")) { projectErrorOpen = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
        const auto available = ImGui::GetContentRegionAvail();
        if (fullscreen) {
            const float previewWidth = std::max(0.0f, std::min(available.x, available.y * 16.0f / 9.0f));
            const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
            const auto origin = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({origin.x + (available.x - size.x) * 0.5f,
                                      origin.y + (available.y - size.y) * 0.5f});
            drawPreview(size);
            ImGui::End();
            present(viewport);
            continue;
        }
        ImGui::BeginChild("Preview column", {std::floor((available.x - columnGap) * 0.5f), 0});
        const auto content = ImGui::GetContentRegionAvail();
        const float metadataHeight = ImGui::GetTextLineHeightWithSpacing() * 5.0f + 35.0f;
        const float previewWidth = std::max(0.0f, std::min(content.x, (content.y - metadataHeight) * 16.0f / 9.0f));
        const ImVec2 size(previewWidth, previewWidth * 9.0f / 16.0f);
        const auto [width, height] = drawPreview(size);
        const float buttonSize = std::max(24.0f, ImGui::GetFrameHeight());
        if (playbackButton("Restart", PlaybackIcon::Restart, buttonSize)) {
            frame = {};
            haveRenderedFrame = false;
            renderer->restart();
            dragging = false;
            previous = glfwGetTime();
        }
        ImGui::SameLine();
        if (playbackButton(paused ? "Play" : "Pause", paused ? PlaybackIcon::Play : PlaybackIcon::Pause, buttonSize)) {
            paused = !paused;
            previous = glfwGetTime();
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%.2f s   %.1f fps   %d x %d", frame.time, frame.rate, width, height);
        ImGui::SameLine();
        const float actionWidth = buttonSize * 3 + ImGui::GetStyle().ItemSpacing.x * 2;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - actionWidth));
        playbackButton("Record", PlaybackIcon::Record, buttonSize);
        ImGui::SameLine();
        playbackButton("Sound", PlaybackIcon::Sound, buttonSize);
        ImGui::SameLine();
        if (playbackButton("Fullscreen", PlaybackIcon::Fullscreen, buttonSize))
            toggleFullscreen = true;
        ImGui::Spacing();
        editMetadataField("Title", "Add title", project.metadata.title, false);
        editMetadataField("Author", "Add author", project.metadata.author, false);
        ImGui::TextDisabled("Created");
        ImGui::SameLine();
        ImGui::TextUnformatted(project.metadata.createdDate.empty() ? "Not saved yet" : project.metadata.createdDate.c_str());
        editMetadataField("Description", "Add description", project.metadata.description, true);
        ImGui::EndChild();
        ImGui::SameLine(0, columnGap);

        ImGui::BeginChild("Editor column", {0, 0});
        if (ImGui::BeginTabBar("Passes")) {
            if (ImGui::TabItemButton("+", ImGuiTabItemFlags_Leading)) ImGui::OpenPopup("Add pass");
            if (ImGui::BeginPopup("Add pass")) {
                if (!project.common && ImGui::MenuItem("Common")) {
                    project.common.emplace(); editors[5].SetText(""); requestedTab = 5;
                }
                for (int i = 0; i < 4; ++i) {
                    const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                    if (!project.buffers[i] && ImGui::MenuItem(label.c_str())) {
                        project.buffers[i].emplace();
                        project.buffers[i]->source = defaultBuffer;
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
                if (!project.buffers[i]) continue;
                bool openTab = true;
                const auto label = std::string("Buffer ") + static_cast<char>('A' + i);
                if (ImGui::BeginTabItem(label.c_str(), &openTab, requestedTab == i + 1 ? ImGuiTabItemFlags_SetSelected : 0)) {
                    selected = i + 1;
                    ImGui::EndTabItem();
                }
                if (!openTab) {
                    project.buffers[i].reset();
                    auto clearReferences = [i](ProjectPass& pass) {
                        for (auto& channel : pass.channels)
                            if (channel.source == ChannelSource::Buffer && channel.buffer == i) {
                                channel.source = ChannelSource::None;
                                channel.buffer = -1;
                            }
                    };
                    clearReferences(project.image);
                    for (auto& pass : project.buffers) if (pass) clearReferences(*pass);
                    if (selected == i + 1) { selected = 0; requestedTab = 0; }
                    compilePending = true;
                }
            }
            if (project.common) {
                bool openTab = true;
                if (ImGui::BeginTabItem("Common", &openTab, requestedTab == 5 ? ImGuiTabItemFlags_SetSelected : 0)) {
                    selected = 5;
                    ImGui::EndTabItem();
                }
                if (!openTab) {
                    project.common.reset();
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
        const ImVec2 editorMin = ImGui::GetItemRectMin();
        const ImVec2 editorMax = ImGui::GetItemRectMax();
        if (const double remaining = compileFlashUntil - glfwGetTime(); remaining > 0) {
            const int alpha = static_cast<int>(std::min(1.0, remaining) * 255.0);
            const ImU32 color = compileFlashSuccess ? IM_COL32(40, 235, 110, alpha) : IM_COL32(255, 65, 70, alpha);
            ImGui::GetForegroundDrawList()->AddRect(editorMin, editorMax, color, 0.0f, 4.0f);
        }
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
        if (selected != 5) {
            auto& pass = selected == 0 ? project.image : *project.buffers[selected - 1];
            drawChannelCards(pass.channels, assets, thumbnails, project, projectPath, *renderer,
                             catalogSize, cardSize, compilePending);
        }
        ImGui::EndChild();
        ImGui::End();
        present(viewport);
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
    const bool dialogsAvailable = NFD_Init() == NFD_OKAY;
    if (!dialogsAvailable)
        std::cerr << "Cannot initialize file dialogs: " << NFD_GetError() << '\n';
    struct DialogState {
        bool initialized;
        ~DialogState() { if (initialized) NFD_Quit(); }
    } dialogs{dialogsAvailable};
    if (dialogsAvailable && !NFD_SetDisplayPropertiesFromGLFW())
        std::cerr << "Cannot set native dialog display properties\n";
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
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.Fonts->AddFontDefault();
    constexpr auto fontPath = FRAGMENTOY_RESOURCES "/fonts/JetBrainsMono-Regular.ttf";
    ImFontConfig uiGlyphFallback;
    uiGlyphFallback.MergeMode = true;
    io.Fonts->AddFontFromFileTTF(fontPath, 0.0f, &uiGlyphFallback);
    auto* codeFont = io.Fonts->AddFontFromFileTTF(fontPath, codeFontSize);
    if (!codeFont)
        throw std::runtime_error("Cannot load JetBrains Mono Regular");
    ui.platform = ImGui_ImplGlfw_InitForOpenGL(window.get(), true);
    if (!ui.platform)
        throw std::runtime_error("Cannot initialize ImGui GLFW backend");
    ui.renderer = ImGui_ImplOpenGL3_Init("#version 430 core");
    if (!ui.renderer)
        throw std::runtime_error("Cannot initialize ImGui OpenGL backend");
    runEditor(window.get(), codeFont, dialogsAvailable);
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
