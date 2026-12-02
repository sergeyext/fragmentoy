#pragma once
#include <array>
#include <string>
#include <vector>

struct ImageChannel {
  enum class Filter { Nearest, Linear, Mipmap };
  Filter filter = Filter::Linear;
  bool repeat = true;
  bool cube = false;
  int width = 0, height = 0;
  std::array<std::vector<unsigned char>, 6> pixels;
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
  bool compile(const std::string &source,
               const std::array<ImageChannel, 4> &channels, std::string &error);
  void render(int width, int height, const ImageFrame &frame);
  unsigned texture() const { return program_ && width_ > 0 ? output_ : 0; }

private:
  unsigned program_ = 0, vao_ = 0, framebuffer_ = 0, output_ = 0, fallback_ = 0;
  std::array<unsigned, 4> textures_{}, samplers_{};
  std::array<bool, 4> cubes_{};
  std::array<int, 4> widths_{}, heights_{};
  int width_ = 0, height_ = 0;
};
