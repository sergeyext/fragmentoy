#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

struct ImageChannel {
  enum class Filter { Nearest, Linear, Mipmap };
  Filter filter = Filter::Linear;
  bool repeat = true;
  bool cube = false;
  int buffer = -1;
  int width = 0, height = 0;
  std::array<std::vector<unsigned char>, 6> pixels;
};
struct ImagePass {
  std::string source;
  std::array<ImageChannel, 4> channels{};
};
struct ImageProject {
  std::string common;
  std::array<std::optional<ImagePass>, 4> buffers{};
  ImagePass image;
};
struct ImageFrame {
  float time = 0, delta = 1.0f / 60.0f, rate = 60;
  int frame = 0;
  std::array<float, 4> mouse{}, date{};
};
class ImageRenderer {
public:
  ImageRenderer();
  ~ImageRenderer();
  ImageRenderer(const ImageRenderer &) = delete;
  ImageRenderer &operator=(const ImageRenderer &) = delete;
  bool compile(const ImageProject &project, std::string &error);
  bool compile(const std::string &source,
               const std::array<ImageChannel, 4> &channels, std::string &error);
  bool render(int width, int height, const ImageFrame &frame, bool advance = true);
  void restart();
  unsigned texture() const { return passes_[4].program && width_ > 0 ? output_ : 0; }
  unsigned bufferTexture(int index) const;

private:
  struct Pass {
    Pass() = default;
    ~Pass();
    Pass(const Pass &) = delete;
    Pass &operator=(const Pass &) = delete;
    Pass(Pass &&other) noexcept;
    Pass &operator=(Pass &&other) noexcept;
    unsigned program = 0;
    std::array<unsigned, 4> textures{}, samplers{};
    std::array<bool, 4> cubes{}, mipmaps{};
    std::array<int, 4> widths{}, heights{}, buffers{{-1, -1, -1, -1}};
    void release();
  };
  struct Buffer {
    std::array<unsigned, 2> textures{};
    int current = 0;
    std::array<bool, 2> mipDirty{{true, true}};
  };
  bool compilePass(const std::string &common, const ImagePass &pass,
                   const std::string &name, unsigned vertexShader, Pass &candidate,
                   std::string &error);
  bool createBuffer(int width, int height, Buffer &buffer);
  bool resize(int width, int height);
  void clearBuffers();
  void drawPass(const Pass &pass, unsigned target, const ImageFrame &frame);
  std::array<Pass, 5> passes_{};
  std::array<Buffer, 4> buffers_{};
  unsigned vao_ = 0, framebuffer_ = 0, output_ = 0, fallback_ = 0;
  int width_ = 0, height_ = 0;
  bool resetPending_ = false, imageDirty_ = true;
};
