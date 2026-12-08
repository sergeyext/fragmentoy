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
    const auto kind = source == project::ChannelSource::Cubemap ? render::StaticMediaKind::Cubemap :
        source == project::ChannelSource::Volume ? render::StaticMediaKind::Volume : render::StaticMediaKind::Texture2D;
    const auto& style = ImGui::GetStyle();
    const float spacing = style.ItemSpacing.x;
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    constexpr float initWidth = 230.0f;
    const int columns = std::max(1, static_cast<int>((available + spacing) / (initWidth + spacing)));
    assert(columns > 0);
    const float width = std::max(1.0f, (available - spacing * (columns - 1)) / columns);
    int visible = 0;
    for (std::size_t i = 0; i < assets.size(); ++i)
    {
        constexpr float height = 100.0f;
        const auto& asset = assets[i];
        if (asset.kind != kind)
            continue;
        ImGui::PushID(static_cast<int>(i));
        if (visible++ % columns != 0)
            ImGui::SameLine();
        const auto start = ImGui::GetCursorScreenPos();
        const ImVec2 end(start.x + width, start.y + height);
        const bool selected = ImGui::InvisibleButton("asset", ImVec2(width, height));
        const bool hovered = ImGui::IsItemHovered();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(start, end, ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_HeaderActive :
            hovered ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg), 4.0f);
        draw->PushClipRect(start, end, true);
        const float preview = std::min(80.0f, std::max(0.0f, width - 16.0f));
        const ImVec2 previewStart(start.x + 8.0f, start.y + 10.0f);
        const auto texture = catalogPreview(i);
        if (texture && preview > 0.0f)
        {
            float w = preview, h = preview;
            if (asset.dimensions && (*asset.dimensions)[0] > 0 && (*asset.dimensions)[1] > 0)
            {
                const float ratio = static_cast<float>((*asset.dimensions)[0]) / (*asset.dimensions)[1];
                if (ratio > 1.0f) h /= ratio; else w *= ratio;
            }
            const ImVec2 p(previewStart.x + (preview - w) / 2, previewStart.y + (preview - h) / 2);
            draw->AddImage(static_cast<ImTextureID>(texture), p, ImVec2(p.x + w, p.y + h));
        }
        else
            draw->AddText(previewStart, ImGui::GetColorU32(ImGuiCol_TextDisabled), "Unavailable");
        const float textX = previewStart.x + preview + 8.0f;
        const ImVec4 clip(textX, start.y, end.x - 4.0f, end.y);
        if (clip.z > clip.x)
        {
            const auto color = ImGui::GetColorU32(ImGuiCol_Text);
            std::string dimensions = asset.dimensions
                ? std::to_string((*asset.dimensions)[0]) + " x " + std::to_string((*asset.dimensions)[1]) : "Unknown size";
            if (asset.dimensions && kind == render::StaticMediaKind::Volume)
                dimensions += " x " + std::to_string((*asset.dimensions)[2]);
            const std::string format = asset.name.empty() ? "Unknown format" : std::to_string(asset.format.channels) +
                " channels, " + (asset.format.componentType == render::PixelFormat::ComponentType::UInt16 ? "uint16" : "uint8");
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 10), color,
                asset.name.empty() ? "Unknown" : asset.name.c_str(), nullptr, 0, &clip);
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 35), color, dimensions.c_str(), nullptr, 0, &clip);
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 55), color, format.c_str(), nullptr, 0, &clip);
        }
        draw->PopClipRect();
        if (selected)
        {
            channel.source = source;
            channel.assetId = project::pathUtf8(asset.path.stem());
            channel.assetPath.clear();
            channel.buffer = -1;
            compilePending = true;
        }
        if (hovered)
            ImGui::SetTooltip("%s", asset.name.c_str());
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
                      source == project::ChannelSource::Buffer || source == project::ChannelSource::CubeA;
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
            ImGui::BeginDisabled(!project.cubeA);
            if (ImGui::Selectable("Cubemap A", source == project::ChannelSource::CubeA))
            {
                channel.source = project::ChannelSource::CubeA;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s frame", consumerBuffer >= 0 && consumerBuffer <= 4 ? "Previous" : "Current");
            ImGui::EndDisabled();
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
    for (const auto media : {project::ChannelSource::Texture2D, project::ChannelSource::Cubemap,
                             project::ChannelSource::Volume})
    {
        const char*const label = media == project::ChannelSource::Texture2D ? "Textures" :
            media == project::ChannelSource::Cubemap ? "Cubemaps" : "Volumes";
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
    // Explicitly allow all four borders and corners for this popup.
    ImGui::SetNextWindowAllowResizeFlags(0xff);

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
        auto channel = channels[i];
        const auto texture = channel.source == project::ChannelSource::CubeA ? 0 : frame.channelPreview(channel);
        const bool flipPreview = channel.source == project::ChannelSource::Buffer ||
                                 (channel.source == project::ChannelSource::Texture2D && !channel.flipY);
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
        else if (channel.source == project::ChannelSource::CubeA)
        {
            static constexpr auto color = IM_COL32(160, 195, 230, 255);
            const ImVec2 center((start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f);
            const float radius = std::min(size.x, size.y) * 0.19f;
            const ImVec2 top(center.x, center.y - radius), left(center.x - radius, center.y - radius * 0.5f);
            const ImVec2 right(center.x + radius, center.y - radius * 0.5f);
            const ImVec2 bottom(center.x, center.y + radius);
            const ImVec2 lowerLeft(center.x - radius, center.y + radius * 0.5f);
            const ImVec2 lowerRight(center.x + radius, center.y + radius * 0.5f);
            draw->AddLine(top, left, color);
            draw->AddLine(top, right, color);
            draw->AddLine(left, center, color);
            draw->AddLine(right, center, color);
            draw->AddLine(center, bottom, color);
            draw->AddLine(left, lowerLeft, color);
            draw->AddLine(right, lowerRight, color);
            draw->AddLine(lowerLeft, bottom, color);
            draw->AddLine(lowerRight, bottom, color);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), "Cubemap A");
        }
        draw->AddRect(start, end, IM_COL32(88, 103, 122, 255), 4.0f);
        if (channel.source == project::ChannelSource::CubeA && ImGui::IsItemHovered())
            ImGui::SetTooltip("Cubemap A\n1024 x 1024, 4 ch, Float16, linear\n%s frame",
                consumerBuffer >= 0 && consumerBuffer <= 4 ? "Previous" : "Current");
        ImGui::Text("iChannel%d", i);
        if (beginChannelSettingsPopup())
        {
            bool changed = false;
            ImGui::Text("iChannel%d", i);
            const auto applicable = app::samplerApplicability(channel.source);
            if (applicable.filter)
            {
                ImGui::SetNextItemWidth(100);
                int filter = static_cast<int>(channel.sampler.filter);
                if (ImGui::Combo("Filter", &filter, "Nearest\0Linear\0Mipmap\0"))
                {
                    channel.sampler.filter = static_cast<project::ProjectSampler::Filter>(filter);
                    changed = true;
                }
                if (applicable.repeat)
                {
                    ImGui::SameLine();
                    if (ImGui::Checkbox("Repeat", &channel.sampler.repeat))
                        changed = true;
                }
                ImGui::SetNextItemWidth(100);
                if (ImGui::SliderInt("Anisotropy", &channel.sampler.anisotropy, 1, 16, "%d",
                    ImGuiSliderFlags_AlwaysClamp))
                    changed = true;
                if (channel.source == project::ChannelSource::Texture2D)
                {
                    ImGui::SameLine();
                    if (ImGui::Checkbox("Flip Y", &channel.flipY))
                        changed = true;
                }
            }
            drawChannelSourceTabs(channel,
                project,
                consumerBuffer,
                std::span(frame.assets).first(frame.catalogSize),
                frame.catalogPreview,
                changed);
            if (changed)
            {
                const auto& old = channels[i];
                app::ChannelPatch patch;
                if (channel.source != old.source || channel.assetId != old.assetId ||
                    channel.assetPath != old.assetPath || channel.buffer != old.buffer)
                    patch.source = app::ChannelSourceValue {channel.source, channel.assetId,
                        channel.assetPath, channel.buffer};
                if (channel.sampler.repeat != old.sampler.repeat) patch.repeat = channel.sampler.repeat;
                if (channel.sampler.filter != old.sampler.filter) patch.filter = channel.sampler.filter;
                if (channel.sampler.anisotropy != old.sampler.anisotropy)
                    patch.anisotropy = channel.sampler.anisotropy;
                const auto pass = consumerBuffer < 0 ? std::string("image") : consumerBuffer == 4 ?
                    std::string("cubeA") : consumerBuffer == 5 ? std::string("sound") :
                    std::string("buffer") + char('A' + consumerBuffer);
                if (patch.source || patch.repeat || patch.filter || patch.anisotropy)
                    frame.compilePending |= frame.updateChannel(pass, i, patch);
                if (channel.flipY != channels[i].flipY)
                {
                    channels[i].flipY = channel.flipY;
                    frame.compilePending = true;
                }
            }
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }
}


} // namespace ui
