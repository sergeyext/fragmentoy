#include <algorithm>
#include <cassert>
#include <cstring>
#include <functional>
#include <span>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include "Project/ProjectPaths.hpp"

#include "ChannelPicker.hpp"


namespace Ftoy::Ui
{
namespace
{
struct VideoChannelDrag
{
    Project::SourceId pass;
    int channel;
};
}

static void drawChannelAssets(
    Project::ProjectChannel& channel,
    const Project::ChannelSource source,
    const std::span<const Assets::ChannelAsset> assets,
    const std::function<unsigned(std::size_t)>& catalogPreview,
    bool& compilePending)
{
    const auto kind = source == Project::ChannelSource::Cubemap ? Render::StaticMediaKind::Cubemap :
        source == Project::ChannelSource::Volume ? Render::StaticMediaKind::Volume : Render::StaticMediaKind::Texture2D;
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
        if (asset.isVideo != (source == Project::ChannelSource::Video) || asset.kind != kind)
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
            if (asset.dimensions && kind == Render::StaticMediaKind::Volume)
                dimensions += " x " + std::to_string((*asset.dimensions)[2]);
            const std::string format = asset.name.empty() ? "Unknown format" : std::to_string(asset.format.channels) +
                " channels, " + (asset.format.componentType == Render::PixelFormat::ComponentType::UInt16 ? "uint16" : "uint8");
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 10), color,
                asset.name.empty() ? "Unknown" : asset.name.c_str(), nullptr, 0, &clip);
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 35), color, dimensions.c_str(), nullptr, 0, &clip);
            draw->AddText(nullptr, 0, ImVec2(textX, start.y + 55), color, format.c_str(), nullptr, 0, &clip);
        }
        draw->PopClipRect();
        if (selected)
        {
            channel.source = source;
            channel.assetId = Project::pathUtf8(asset.path.stem());
            channel.assetPath.clear();
            channel.buffer = -1;
            compilePending = true;
        }
        ImGui::PopID();
    }
}

static void drawChannelSourceTabs(
    Project::ProjectChannel& channel,
    const Project::Project& project,
    const Project::SourceId consumer,
    const std::span<const Assets::ChannelAsset> assets,
    const std::function<unsigned(std::size_t)>& catalogPreview,
    bool& compilePending)
{
    if (!ImGui::BeginTabBar("Sources", ImGuiTabBarFlags_FittingPolicyScroll))
        return;

    const bool opening = ImGui::IsWindowAppearing();
    const auto selectOnOpen = [opening](const bool matches) -> ImGuiTabItemFlags
    { return opening && matches ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
    const auto source = channel.source;

    const bool misc = source == Project::ChannelSource::None || source == Project::ChannelSource::Keyboard ||
                      source == Project::ChannelSource::Buffer || source == Project::ChannelSource::CubeA ||
                      source == Project::ChannelSource::VolumeA;
    if (ImGui::BeginTabItem("Misc", nullptr, selectOnOpen(misc)))
    {
        if (ImGui::BeginChild("source list", ImVec2(0.0f, 0.0f)))
        {
            for (int buffer = 0; buffer < 4; ++buffer)
            {
                ImGui::BeginDisabled(!project.buffers[buffer]);
                const auto label = std::string("Buffer ") + static_cast<char>('A' + buffer);
                if (ImGui::Selectable(
                    label.c_str(), source == Project::ChannelSource::Buffer && channel.buffer == buffer))
                {
                    channel.source = Project::ChannelSource::Buffer;
                    channel.assetId.clear();
                    channel.assetPath.clear();
                    channel.buffer = buffer;
                    compilePending = true;
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::IsItemHovered())
                {
                    const auto consumerBuffer = Project::bufferIndex(consumer);
                    const bool previousFrame = consumerBuffer >= 0 && buffer >= consumerBuffer;
                    ImGui::SetTooltip("%s frame", previousFrame ? "Previous" : "Current");
                }
                ImGui::EndDisabled();
            }
            ImGui::BeginDisabled(!project.cubeA);
            if (ImGui::Selectable("Cubemap A", source == Project::ChannelSource::CubeA))
            {
                channel.source = Project::ChannelSource::CubeA;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s frame", (Project::bufferIndex(consumer) >= 0 || consumer == Project::SourceId::CubeA) ? "Previous" : "Current");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!project.volumeA);
            if (ImGui::Selectable("Volume A", source == Project::ChannelSource::VolumeA))
            {
                channel.source = Project::ChannelSource::VolumeA;
                channel.assetId.clear();
                channel.assetPath.clear();
                channel.buffer = -1;
                compilePending = true;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Volume A\n128 x 128 x 128, 1 ch, Float32, linear\n%s frame",
                    (Project::bufferIndex(consumer) >= 0 || consumer == Project::SourceId::CubeA ||
                     consumer == Project::SourceId::VolumeA) ? "Previous" : "Current");
            ImGui::EndDisabled();
            if (ImGui::Selectable("Keyboard", source == Project::ChannelSource::Keyboard))
            {
                channel.source = Project::ChannelSource::Keyboard;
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
    for (const auto media : {Project::ChannelSource::Texture2D, Project::ChannelSource::Cubemap,
                             Project::ChannelSource::Volume, Project::ChannelSource::Video})
    {
        const char*const label = media == Project::ChannelSource::Texture2D ? "Textures" :
            media == Project::ChannelSource::Cubemap ? "Cubemaps" :
            media == Project::ChannelSource::Volume ? "Volumes" : "Videos";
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
    std::array<Project::ProjectChannel, 4>& channels,
    const Project::Project& project,
    const Project::SourceId consumer,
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
        const auto texture = channel.source == Project::ChannelSource::CubeA ||
            channel.source == Project::ChannelSource::VolumeA ? 0 : frame.channelPreview(channel);
        const auto start = ImGui::GetCursorScreenPos();
        const ImVec2 end(start.x + size.x, start.y + size.y);
        if (ImGui::InvisibleButton("channel", size))
            ImGui::OpenPopup("Channel settings");
        if (channel.source == Project::ChannelSource::Video && ImGui::BeginDragDropSource())
        {
            const VideoChannelDrag drag {consumer, i};
            ImGui::SetDragDropPayload("FRAGMENTOY_VIDEO_CHANNEL", &drag, sizeof(drag));
            ImGui::Text("Video channel %d", i);
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget())
        {
            if (const auto* payload = ImGui::AcceptDragDropPayload("FRAGMENTOY_VIDEO_CHANNEL"))
            {
                if (payload->DataSize == sizeof(VideoChannelDrag))
                {
                    VideoChannelDrag drag {};
                    std::memcpy(&drag, payload->Data, sizeof(drag));
                    const auto source = drag.channel;
                    if (drag.pass == consumer && source >= 0 && source < static_cast<int>(channels.size()) &&
                        source != i && channels[source].source == Project::ChannelSource::Video)
                    {
                        const auto patch = App::copyVideoBinding(channels[source]);
                        frame.compilePending |= frame.updateChannel(Project::sourceName(consumer), i, patch);
                    }
                }
            }
            ImGui::EndDragDropTarget();
        }
        auto* draw = ImGui::GetWindowDrawList();
        assert(draw != nullptr);
        draw->AddRectFilled(start, end, IM_COL32(8, 12, 18, 255), 4.0f);
        if (texture)
        {
            const bool flipPreview = channel.source == Project::ChannelSource::Buffer ||
                ((channel.source == Project::ChannelSource::Texture2D ||
                  channel.source == Project::ChannelSource::Video) && !channel.flipY);
            const ImVec2 uv0 = flipPreview ? ImVec2(0, 1) : ImVec2(0, 0);
            const ImVec2 uv1 = flipPreview ? ImVec2(1, 0) : ImVec2(1, 1);
            draw->AddImage(static_cast<ImTextureID>(texture), start, end, uv0, uv1);
        }
        if (channel.source == Project::ChannelSource::Keyboard)
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), "Keyboard");
        else if (channel.source == Project::ChannelSource::Buffer)
        {
            const auto label = std::string("Buffer ") + static_cast<char>('A' + channel.buffer);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), label.c_str());
        }
        else if (channel.source == Project::ChannelSource::Texture2D || channel.source == Project::ChannelSource::Video)
        {
            const auto label = "Channel " + std::to_string(i);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), label.c_str());
        }
        else if (channel.source == Project::ChannelSource::CubeA)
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
        else if (channel.source == Project::ChannelSource::VolumeA)
        {
            const auto center = ImVec2((start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f);
            const auto radius = std::min(size.x, size.y) * 0.19f;
            const auto color = IM_COL32(160, 195, 230, 255);
            draw->AddRect(ImVec2(center.x - radius, center.y - radius),
                ImVec2(center.x + radius, center.y + radius), color);
            draw->AddLine(ImVec2(center.x - radius, center.y), ImVec2(center.x + radius, center.y), color);
            draw->AddLine(ImVec2(center.x, center.y - radius), ImVec2(center.x, center.y + radius), color);
            draw->AddText({start.x + 6.0f, start.y + 6.0f}, IM_COL32(220, 225, 230, 255), "Volume A");
        }
        draw->AddRect(start, end, IM_COL32(88, 103, 122, 255), 4.0f);
        if (channel.source == Project::ChannelSource::CubeA && ImGui::IsItemHovered())
            ImGui::SetTooltip("Cubemap A\n1024 x 1024, 4 ch, Float16, linear\n%s frame",
                (Project::bufferIndex(consumer) >= 0 || consumer == Project::SourceId::CubeA) ? "Previous" : "Current");
        if (channel.source == Project::ChannelSource::VolumeA && ImGui::IsItemHovered())
            ImGui::SetTooltip("Volume A\n128 x 128 x 128, 1 ch, Float32, linear\n%s frame",
                (Project::bufferIndex(consumer) >= 0 || consumer == Project::SourceId::CubeA ||
                 consumer == Project::SourceId::VolumeA) ? "Previous" : "Current");
        ImGui::Text("iChannel%d", i);
        if (beginChannelSettingsPopup())
        {
            bool changed = false;
            ImGui::Text("iChannel%d", i);
            if (channel.source != Project::ChannelSource::None)
            {
                ImGui::SameLine();
                const auto buttonSize = ImGui::GetTextLineHeight();
                const auto pressed = ImGui::Button("##clear", ImVec2(buttonSize, buttonSize));
                const auto min = ImGui::GetItemRectMin();
                const auto max = ImGui::GetItemRectMax();
                const auto center = ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
                const auto scale = buttonSize / 16.0f;
                const auto point = [center, scale](const float x, const float y)
                { return ImVec2(center.x + x * scale, center.y + y * scale); };
                auto* icon = ImGui::GetWindowDrawList();
                assert(icon != nullptr);
                const auto color = ImGui::GetColorU32(ImGuiCol_Text);
                icon->AddLine(point(-5, -4), point(5, -4), color);
                icon->AddLine(point(-2, -6), point(2, -6), color);
                icon->AddRect(point(-4, -3), point(4, 5), color);
                icon->AddLine(point(-1.5f, -1), point(-1.5f, 3), color);
                icon->AddLine(point(1.5f, -1), point(1.5f, 3), color);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Clear channel");
                if (pressed)
                {
                    channel.source = Project::ChannelSource::None;
                    channel.assetId.clear();
                    channel.assetPath.clear();
                    channel.buffer = -1;
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            const auto applicable = App::samplerApplicability(channel.source);
            if (applicable.filter)
            {
                ImGui::SetNextItemWidth(100);
                int filter = static_cast<int>(channel.sampler.filter);
                if (ImGui::Combo("Filter", &filter, "Nearest\0Linear\0Mipmap\0"))
                {
                    channel.sampler.filter = static_cast<Project::ProjectSampler::Filter>(filter);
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
            }
            drawChannelSourceTabs(channel,
                project,
                consumer,
                std::span(frame.assets).first(frame.catalogSize),
                frame.catalogPreview,
                changed);
            if (changed)
            {
                const auto& old = channels[i];
                App::ChannelPatch patch;
                if (channel.source != old.source || channel.assetId != old.assetId ||
                    channel.assetPath != old.assetPath || channel.buffer != old.buffer)
                    patch.source = App::ChannelSourceValue {channel.source, channel.assetId,
                        channel.assetPath, channel.buffer};
                if (channel.sampler.repeat != old.sampler.repeat) patch.repeat = channel.sampler.repeat;
                if (channel.sampler.filter != old.sampler.filter) patch.filter = channel.sampler.filter;
                if (channel.sampler.anisotropy != old.sampler.anisotropy)
                    patch.anisotropy = channel.sampler.anisotropy;
                if (patch.source || patch.repeat || patch.filter || patch.anisotropy)
                {
                    const auto* pass = Project::sourceName(consumer);
                    frame.compilePending |= frame.updateChannel(pass, i, patch);
                }
            }
            ImGui::EndPopup();
        }
        ImGui::EndGroup();
        ImGui::PopID();
    }
}


} // namespace Ftoy::Ui
