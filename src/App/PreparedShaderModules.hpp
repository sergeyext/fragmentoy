#pragma once

#include <string>

#include "Render/ImageInputs.hpp"
#include "Render/ShaderPreparationWorker.hpp"


namespace Ftoy::App
{
// Match the submission order in ImageRenderer; share names and order between
// failure dumps and compilation statistics.
template<class Visitor>
void forEachPreparedModule(const Render::ImageProject& project,
    const Render::ShaderPreparationResult& prepared, Visitor&& visit)
{
    visit("Vertex", prepared.vertex);
    std::size_t index = 0;
    const auto pass = [&](const std::string& name)
    {
        if (index < prepared.shaders.size())
            visit(name, prepared.shaders[index++]);
    };
    for (std::size_t i = 0; i < project.buffers.size(); ++i)
        if (project.buffers[i])
            pass(std::string("Buffer") + static_cast<char>('A' + i));
    pass("Image");
    if (project.cubeA) pass("CubeA");
    if (project.sound) pass("Sound");
    if (project.volumeA) pass("VolumeA");
}
}
