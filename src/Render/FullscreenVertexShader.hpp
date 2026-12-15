#pragma once


namespace Ftoy::Render
{
inline constexpr char fullscreenVertexShader[] =
    "#version 430 core\n"
    "void main(){ vec2 p=vec2((gl_VertexID << 1) & "
    "2, gl_VertexID & 2); gl_Position=vec4(p*2.0-1.0,0,1); }";
}
