#include <algorithm>
#include <cassert>
#include <functional>
#include <span>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "project/ProjectPaths.hpp"

#include "ChannelPicker.hpp"


namespace ui
{
static void drawChannelAssets(
    project::ProjectChannel& channel,
    const project::ChannelSource source,
    const std::span<const assets::ChannelAsset> assets,
    const std::function<unsigned(std::size_t)>& catalogPreview,
    bool& compilePending)
{
    const bool cube = source == project::ChannelSource::Cubemap;
    constexpr ImVec2 previewSize(76, 56);
    const auto& style = ImGui::GetStyle();
    const float spacing = style.ItemSpacing.x;
    const float cellWidth = previewSize.x + style.FramePadding.x * 2.0f + spacing;
    const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / cellWidth));
    int visible = 0;
    for (std::size_t i = 0; i < assets.size(); ++i)
    {
        const auto& asset = assets[i];
        if (asset.cube != cube)
            continue;
        ImGui::PushID(static_cast<int>(i));
        if (visible++ % columns != 0)
            ImGui::SameLine();
        const auto texture = catalogPreview(i);
        const bool selected = texture
            ? ImGui::ImageButton("asset", static_cast<ImTextureID>(texture), previewSize)
            : ImGui::Button("Unavailable", previewSize);
        if (selected)
        {
            channel.source = source;
            channel.assetId = project::pathUtf8(asset.path.stem());
            channel.assetPath.clear();
            channel.buffer = -1;
            compilePending = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", project::pathUtf8(asset.path.filename()).c_str());
        ImGui::PopID();
    }
}

static void drawChannelSourceTabs(
    project::ProjectChannel& channel,
    const project::Project& project,
    const int consumerBuffer,
    const std::span<const assets::ChannelAsset> assets,
    const std::function<unsigned(std::size_t)>& catalogPreview,
    bool& compilePending)
{
    if (!ImGui::BeginTabBar("Sources", ImGuiTabBarFlags_FittingPolicyScroll))
        return;

    const bool opening = ImGui::IsWindowAppearing();
    const auto selectOnOpen = [opening](const bool matches) -> ImGuiTabItemFlags
    { return opening && matches ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
    const auto source = channel.source;

    const bool misc = source == project::ChannelSource::None || source == project::ChannelSource::Keyboard ||
                      source == project::ChannelSource::Buffer;
    if (ImGui::BeginTabItem("Misc", nullptr, selectOnOpen(misc)))
    {
        if (ImGui::BeginChild("source list", ImVec2(0.0f, 0.0f)))
        {
            if (ImGui::Selectable("None", source == project::ChannelSource::None))
            {
                channel.source = project::ChannelSource::None;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
            for (int buffer = 0; buffer < 4; ++buffer)
            {
                ImGui::BeginDisabled(!project.buffers[buffer]);
                const auto label = std::string("Buffer ") + static_cast<char>('A' + buffer);
                if (ImGui::Selectable(
                    label.c_str(), source == project::ChannelSource::Buffer && channel.buffer == buffer))
                {
                    channel.source = project::ChannelSource::Buffer;
                    channel.assetId.clear();
                    channel.assetPath.clear();
                    channel.buffer = buffer;
                    compilePending = true;
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::IsItemHovered())
                {
                    const bool previousFrame = consumerBuffer >= 0 && buffer >= consumerBuffer;
                    ImGui::SetTooltip("%s frame", previousFrame ? "Previous" : "Current");
                }
                ImGui::EndDisabled();
            }
            if (ImGui::Selectable("Keyboard", source == project::ChannelSource::Keyboard))
            {
                channel.source = project::ChannelSource::Keyboard;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndChild();
        ImGui::EndTabItem();
    }
    for (const auto media : {project::ChannelSource::Texture2D, project::ChannelSource::Cubemap})
    {
        const char*const label = media == project::ChannelSource::Texture2D ? "Textures" : "Cubemaps";
        if (ImGui::BeginTabItem(label, nullptr, selectOnOpen(source == media)))
        {
            if (ImGui::BeginChild("source list", ImVec2(0.0f, 0.0f)))
                drawChannelAssets(channel, media, assets, catalogPreview, compilePending);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
    }
    const auto unavailableTab = [&](const char* label, const char* message, bool matches = false)
    {
        if (ImGui::BeginTabItem(label, nullptr, selectOnOpen(matches)))
        {
            if (ImGui::BeginChild("source list", ImVec2(0.0f, 0.0f)))
                ImGui::TextWrapped("%s", message);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
    };
    unavailableTab("Volumes", "Volume textures are unavailable.", source == project::ChannelSource::Volume);
    unavailableTab("Videos", "Video inputs are unavailable.");
    unavailableTab("Music", "Music inputs are unavailable.");
    ImGui::EndTabBar();
}

static bool beginChannelSettingsPopup()
{
    if (!ImGui::IsPopupOpen("Channel settings"))
        return false;

    const auto* viewport = ImGui::GetMainViewport();
    assert(viewport != nullptr);
    const auto viewportSize = viewport->WorkSize;
    const ImVec2 maxSize(std::max(1.0f, viewportSize.x - 16.0f), std::max(1.0f, viewportSize.y - 16.0f));
    const ImVec2 minSize(std::min(320.0f, maxSize.x), std::min(150.0f, maxSize.y));
    ImGui::SetNextWindowSizeConstraints(minSize, maxSize);
    ImGui::SetNextWindowSize(
        ImVec2(std::min(386.0f, maxSize.x), std::min(298.0f, maxSize.y)), ImGuiCond_FirstUseEver);

    // BeginPopup always enables auto-resizing. Keep non-modal popup behavior but allow manual resizing.
    return ImGui::BeginPopupEx(ImGui::GetID("Channel settings"),
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar);
}

void drawChannelCards(
    std::array<project::ProjectChannel, 4>& channels,
    const project::Project& project,
    const int consumerBuffer,
    const WorkspaceFrame& frame,
    const ImVec2 size)
{
    for (int i = 0; i < 4; ++i)
    {
        if (i)
            ImGui::SameLine();
        ImGui::PushID(i);
        ImGui::BeginGroup();
        auto& channel = channels[i];
        const auto texture = frame.channelPreview(channel);
        const bool flipPreview = channel.source == project::ChannelSource::Buffer ||
                                 (channel.source == project::ChannelSource::Texture2D && !channel.sampler.flipY);
        const auto start = ImGui::GetCursorScreenPos();
        const ImVec2 end(start.x + size.x, start.y + size.y);
        if (ImGui::InvisibleButton("channel", size))
            ImGui::OpenPopup("Channel settings");
        auto* draw = ImGui::GetWindowDrawList();
        assert(draw != nullptr);
        draw->AddRectFilled(start, end, IM_COL32(8, 12, 18, 255), 4.0f);
        if (texture)
        {
            const ImVec2 uv0 = flipPreview ? ImVec2(0, 1) : ImVec2(0, 0);
            const ImVec2 uv1 = flipPreview ? ImVec2(1, 0) : ImVec2(1, 1);
            draw->AddImage(static_cast<ImTextureID>(texture), start, end, uv0, uv1);
        }
        if (channel.source == project::ChannelSource::Keyboard)
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), "Keyboard");
        else if (channel.source == project::ChannelSource::Buffer)
        {
            const auto label = std::string("Buffer ") + static_cast<char>('A' + channel.buffer);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), label.c_str());
        }
        else if (channel.source == project::ChannelSource::Texture2D)
        {
            const auto label = "Channel " + std::to_string(i);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), label.c_str());
        }
        draw->AddRect(start, end, IM_COL32(88, 103, 122, 255), 4.0f);
        ImGui::Text("iChannel%d", i);
        if (channel.source == project::ChannelSource::Volume && ImGui::IsItemHovered())
            ImGui::SetTooltip("Unsupported volume channel");
        if (beginChannelSettingsPopup())
        {
            ImGui::Text("iChannel%d", i);
            ImGui::BeginDisabled(channel.source == project::ChannelSource::None ||
                                 channel.source == project::ChannelSource::Keyboard);
            ImGui::SetNextItemWidth(100);
            int filter = static_cast<int>(channel.sampler.filter);
            if (ImGui::Combo("Filter", &filter, "Nearest\0Linear\0Mipmap\0"))
            {
                channel.sampler.filter = static_cast<project::ProjectSampler::Filter>(filter);
                frame.compilePending = true;
            }
            if (channel.source != project::ChannelSource::Cubemap)
            {
                ImGui::SameLine();
                if (ImGui::Checkbox("Repeat", &channel.sampler.repeat))
                    frame.compilePending = true;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(channel.source != project::ChannelSource::Texture2D);
            if (ImGui::Checkbox("Flip Y", &channel.sampler.flipY))
                frame.compilePending = true;
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            drawChannelSourceTabs(channel,
                project,
                consumerBuffer,
                std::span(frame.assets).first(frame.catalogSize),
                frame.catalogPreview,
                frame.compilePending);
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }
}


} // namespace ui
