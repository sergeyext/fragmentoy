#include "ImageRenderer.hpp"
#include <GL/glew.h>
#include <algorithm>

namespace {
unsigned shader(unsigned type, const std::string &source, std::string &error) {
  unsigned s = glCreateShader(type);
  const char *text = source.c_str();
  glShaderSource(s, 1, &text, nullptr);
  glCompileShader(s);
  int ok = 0, length = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    glGetShaderiv(s, GL_INFO_LOG_LENGTH, &length);
    std::string log(std::max(length, 1), '\0');
    glGetShaderInfoLog(s, length, nullptr, log.data());
    error = "Image: " + log;
    glDeleteShader(s);
    return 0;
  }
  return s;
}
} // namespace
ImageRenderer::ImageRenderer() {
  glGenVertexArrays(1, &vao_);
  glGenFramebuffers(1, &framebuffer_);
  glGenTextures(1, &output_);
  glGenTextures(1, &fallback_);
  const unsigned char black[] = {0, 0, 0, 255};
  glBindTexture(GL_TEXTURE_2D, fallback_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
               black);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
ImageRenderer::~ImageRenderer() {
  glDeleteProgram(program_);
  glDeleteTextures(4, textures_.data());
  glDeleteSamplers(4, samplers_.data());
  glDeleteTextures(1, &fallback_);
  glDeleteTextures(1, &output_);
  glDeleteFramebuffers(1, &framebuffer_);
  glDeleteVertexArrays(1, &vao_);
}
bool ImageRenderer::compile(const std::string &source,
                            const std::array<ImageChannel, 4> &channels,
                            std::string &error) {
  error.clear();
  for (const auto &c : channels) {
    if (c.width < 0 || c.height < 0 || ((c.width == 0) != (c.height == 0))) {
      error = "Image: Invalid image dimensions";
      return false;
    }
    if (c.width)
      for (int f = 0; f < (c.cube ? 6 : 1); ++f)
        if ((c.cube && c.width != c.height) ||
            c.pixels[f].size() != static_cast<size_t>(c.width) * c.height * 4) {
          error = "Image: Invalid image pixels";
          return false;
        }
  }
  std::string frag =
      "#version 300 es\nprecision highp float;\nprecision highp int;\nuniform "
      "vec3 iResolution; uniform float iTime, iTimeDelta, iFrameRate, "
      "iSampleRate; uniform int iFrame; uniform vec4 iMouse, iDate; uniform "
      "float iChannelTime[4]; uniform vec3 iChannelResolution[4];\n";
  for (int i = 0; i < 4; ++i)
    frag +=
        std::string("uniform ") +
        (channels[i].width && channels[i].cube ? "samplerCube" : "sampler2D") +
        " iChannel" + std::to_string(i) + ";\n";
  frag += "#line 1 1\n" + source +
          "\n#line 1 2\nout vec4 outputColor; void main(){ "
          "mainImage(outputColor, gl_FragCoord.xy); }\n";
  auto vs =
      shader(GL_VERTEX_SHADER,
             "#version 300 es\nvoid main(){ vec2 p=vec2((gl_VertexID << 1) & "
             "2, gl_VertexID & 2); gl_Position=vec4(p*2.0-1.0,0,1); }",
             error);
  if (!vs)
    return false;
  auto fs = shader(GL_FRAGMENT_SHADER, frag, error);
  if (!fs) {
    glDeleteShader(vs);
    return false;
  }
  unsigned candidate = glCreateProgram();
  glAttachShader(candidate, vs);
  glAttachShader(candidate, fs);
  glLinkProgram(candidate);
  glDeleteShader(vs);
  glDeleteShader(fs);
  int ok = 0;
  glGetProgramiv(candidate, GL_LINK_STATUS, &ok);
  if (!ok) {
    int len = 0;
    glGetProgramiv(candidate, GL_INFO_LOG_LENGTH, &len);
    error.resize(std::max(len, 1));
    glGetProgramInfoLog(candidate, len, nullptr, error.data());
    error = "Image: " + error;
    glDeleteProgram(candidate);
    return false;
  }
  int blocks = 0;
  glGetProgramiv(candidate, GL_ACTIVE_UNIFORM_BLOCKS, &blocks);
  if (blocks) {
    error = "Image: Uniform blocks are unsupported";
    glDeleteProgram(candidate);
    return false;
  }
  int count = 0;
  glGetProgramiv(candidate, GL_ACTIVE_UNIFORMS, &count);
  for (int i = 0; i < count; ++i) {
    char name[256];
    int size;
    unsigned type;
    glGetActiveUniform(candidate, i, sizeof(name), nullptr, &size, &type, name);
    bool sampler = false;
    switch (type) {
    case GL_SAMPLER_2D:
    case GL_SAMPLER_3D:
    case GL_SAMPLER_CUBE:
    case GL_SAMPLER_2D_SHADOW:
    case GL_SAMPLER_2D_ARRAY:
    case GL_SAMPLER_2D_ARRAY_SHADOW:
    case GL_SAMPLER_CUBE_SHADOW:
    case GL_INT_SAMPLER_2D:
    case GL_INT_SAMPLER_3D:
    case GL_INT_SAMPLER_CUBE:
    case GL_INT_SAMPLER_2D_ARRAY:
    case GL_UNSIGNED_INT_SAMPLER_2D:
    case GL_UNSIGNED_INT_SAMPLER_3D:
    case GL_UNSIGNED_INT_SAMPLER_CUBE:
    case GL_UNSIGNED_INT_SAMPLER_2D_ARRAY:
      sampler = true;
      break;
    default:
      break;
    }
    bool channel = false;
    for (int slot = 0; slot < 4; ++slot)
      if (std::string(name) == "iChannel" + std::to_string(slot) && size == 1 &&
          type == (channels[slot].width && channels[slot].cube ? GL_SAMPLER_CUBE
                                                               : GL_SAMPLER_2D))
        channel = true;
    if (sampler && !channel) {
      error = std::string("Image: Unsupported sampler: ") + name;
      glDeleteProgram(candidate);
      return false;
    }
  }
  int max2d = 0, maxCube = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max2d);
  glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maxCube);
  for (const auto &c : channels)
    if (c.width > (c.cube ? maxCube : max2d) ||
        c.height > (c.cube ? maxCube : max2d)) {
      error = "Image: Texture exceeds device limits";
      glDeleteProgram(candidate);
      return false;
    }
  while (glGetError() != GL_NO_ERROR) {
  }
  std::array<unsigned, 4> uploaded{};
  std::array<unsigned, 4> samplers{};
  glGenSamplers(4, samplers.data());
  for (int i = 0; i < 4; ++i)
    if (channels[i].width) {
      const auto &c = channels[i];
      auto target = c.cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
      glGenTextures(1, &uploaded[i]);
      glBindTexture(target, uploaded[i]);
      for (int f = 0; f < (c.cube ? 6 : 1); ++f)
        glTexImage2D(c.cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + f
                            : GL_TEXTURE_2D,
                     0, GL_RGBA8, c.width, c.height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, c.pixels[f].data());
      glSamplerParameteri(samplers[i], GL_TEXTURE_MIN_FILTER,
                          c.filter == ImageChannel::Filter::Nearest ? GL_NEAREST
                          : c.filter == ImageChannel::Filter::Mipmap
                              ? GL_LINEAR_MIPMAP_LINEAR
                              : GL_LINEAR);
      glSamplerParameteri(
          samplers[i], GL_TEXTURE_MAG_FILTER,
          c.filter == ImageChannel::Filter::Nearest ? GL_NEAREST : GL_LINEAR);
      glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_S,
                          c.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
      glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_T,
                          c.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
      glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_R,
                          c.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
      if (c.filter == ImageChannel::Filter::Mipmap)
        glGenerateMipmap(target);
    }
  for (int i = 0; i < 4; ++i)
    if (!channels[i].width) {
      glSamplerParameteri(samplers[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glSamplerParameteri(samplers[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
  if (glGetError() != GL_NO_ERROR) {
    error = "Image: Texture upload failed";
    glDeleteTextures(4, uploaded.data());
    glDeleteSamplers(4, samplers.data());
    glDeleteProgram(candidate);
    return false;
  }
  glDeleteProgram(program_);
  glDeleteTextures(4, textures_.data());
  glDeleteSamplers(4, samplers_.data());
  program_ = candidate;
  textures_ = uploaded;
  samplers_ = samplers;
  for (int i = 0; i < 4; ++i) {
    cubes_[i] = channels[i].cube;
    widths_[i] = channels[i].width;
    heights_[i] = channels[i].height;
  }
  return true;
}
void ImageRenderer::render(int width, int height, const ImageFrame &frame) {
  if (!program_ || width <= 0 || height <= 0)
    return;
  if (width != width_ || height != height_) {
    int maxSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
    if (width > maxSize || height > maxSize)
      return;
    while (glGetError() != GL_NO_ERROR) {
    }
    unsigned replacement = 0;
    glGenTextures(1, &replacement);
    glBindTexture(GL_TEXTURE_2D, replacement);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           replacement, 0);
    if (glGetError() != GL_NO_ERROR ||
        glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, output_, 0);
      glDeleteTextures(1, &replacement);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      return;
    }
    glDeleteTextures(1, &output_);
    output_ = replacement;
    width_ = width;
    height_ = height;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
  glViewport(0, 0, width, height);
  glDisable(GL_BLEND);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_CULL_FACE);
  glUseProgram(program_);
  glBindVertexArray(vao_);
  auto loc = [this](const char *n) {
    return glGetUniformLocation(program_, n);
  };
  glUniform3f(loc("iResolution"), width, height, 1);
  glUniform1f(loc("iTime"), frame.time);
  glUniform1f(loc("iTimeDelta"), frame.delta);
  glUniform1f(loc("iFrameRate"), frame.rate);
  glUniform1i(loc("iFrame"), frame.frame);
  glUniform4fv(loc("iMouse"), 1, frame.mouse.data());
  glUniform4fv(loc("iDate"), 1, frame.date.data());
  glUniform1f(loc("iSampleRate"), 0);
  float resolutions[12]{};
  float times[4]{};
  for (int i = 0; i < 4; ++i) {
    glActiveTexture(GL_TEXTURE0 + i);
    glBindTexture(textures_[i] && cubes_[i] ? GL_TEXTURE_CUBE_MAP
                                            : GL_TEXTURE_2D,
                  textures_[i] ? textures_[i] : fallback_);
    glBindSampler(i, samplers_[i]);
    glUniform1i(loc(("iChannel" + std::to_string(i)).c_str()), i);
    resolutions[3 * i] = static_cast<float>(widths_[i]);
    resolutions[3 * i + 1] = static_cast<float>(heights_[i]);
    resolutions[3 * i + 2] = widths_[i] ? 1.0f : 0.0f;
  }
  glUniform3fv(loc("iChannelResolution[0]"), 4, resolutions);
  glUniform1fv(loc("iChannelTime[0]"), 4, times);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
