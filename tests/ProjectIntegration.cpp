#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#include "ProjectIntegration.hpp"

namespace integration
{
static bool validImage(const Image& image)
{
    if (image.width <= 0 || image.height <= 0 || image.width > std::numeric_limits<int>::max() / 4)
        return false;
    const auto width = static_cast<std::size_t>(image.width);
    const auto height = static_cast<std::size_t>(image.height);
    return height <= std::numeric_limits<std::size_t>::max() / width / 4 &&
        image.pixels.size() == width * height * 4;
}

static std::string encodeName(const std::string& name)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result = "t-";
    for (const auto c : name)
    {
        const auto byte = static_cast<unsigned char>(c);
        if ((byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9') || byte == '_' || byte == '-')
            result += static_cast<char>(byte);
        else
        {
            result += '~';
            result += digits[byte >> 4];
            result += digits[byte & 15];
        }
    }
    return result;
}

std::filesystem::path artifactDirectory()
{
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    if (info == nullptr)
        throw std::runtime_error("No current test identity for image artifacts");
    return std::filesystem::path(FRAGMENTOY_TEST_ARTIFACTS) / encodeName(info->test_suite_name()) /
        encodeName(info->name());
}

void clearArtifacts()
{
    const auto directory = artifactDirectory();
    for (const auto* name : {"actual.png", "expected.png", "diff.png"})
    {
        std::error_code error;
        std::filesystem::remove(directory / name, error);
        if (error)
            throw std::filesystem::filesystem_error("Cannot remove stale image artifact", directory / name, error);
    }
}

Image runProject(const std::filesystem::path& relativePath, Ftoy::App::AutomatedRun configuration)
{
    if (relativePath.empty() || relativePath.is_absolute())
        throw std::invalid_argument("Test project path must be relative to tests/projects");
    const auto normalized = relativePath.lexically_normal();
    for (const auto& part : normalized)
        if (part == "..")
            throw std::invalid_argument("Test project path escapes tests/projects");
    configuration.projectPath = std::filesystem::path(FRAGMENTOY_TEST_PROJECTS) / normalized;
    return Ftoy::App::runAutomated(configuration);
}

Image loadPng(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        throw std::runtime_error("Cannot open PNG: " + path.string());
    const auto size = file.tellg();
    if (size <= 0 || size > std::numeric_limits<int>::max())
        throw std::runtime_error("Invalid PNG size: " + path.string());
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error("Cannot read PNG: " + path.string());
    Image result;
    int components = 0;
    const std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &result.width, &result.height,
            &components, 4), stbi_image_free);
    if (!pixels || result.width <= 0 || result.height <= 0 || result.width > std::numeric_limits<int>::max() / 4 ||
        static_cast<std::size_t>(result.height) > std::numeric_limits<std::size_t>::max() /
            static_cast<std::size_t>(result.width) / 4)
        throw std::runtime_error("Cannot decode PNG: " + path.string());
    const auto count = static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height) * 4;
    result.pixels.assign(pixels.get(), pixels.get() + count);
    return result;
}

Comparison compareImages(const Image& actual, const Image& expected, const int tolerance)
{
    Comparison result;
    if (tolerance < 0 || tolerance > 255 || !validImage(actual) || !validImage(expected))
    {
        std::ostringstream details;
        details << "Invalid tolerance or image dimensions/pixel buffer size: actual " << actual.width << 'x'
            << actual.height << " (" << actual.pixels.size() << " bytes), expected " << expected.width << 'x'
            << expected.height << " (" << expected.pixels.size() << " bytes), tolerance " << tolerance;
        result.details = details.str();
        return result;
    }
    const int width = std::max(actual.width, expected.width);
    const int height = std::max(actual.height, expected.height);
    if (static_cast<std::size_t>(height) > std::numeric_limits<std::size_t>::max() /
        static_cast<std::size_t>(width) / 4)
    {
        result.details = "Image union dimensions are too large";
        return result;
    }
    const auto total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    result.diff = {width, height, std::vector<unsigned char>(total * 4)};
    std::size_t failures = 0;
    std::size_t comparedPixels = 0;
    int maxError = 0;
    int firstX = -1, firstY = -1;
    std::string firstValues;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const bool hasActual = x < actual.width && y < actual.height;
            const bool hasExpected = x < expected.width && y < expected.height;
            const auto output = (static_cast<std::size_t>(y) * width + x) * 4;
            if (!hasActual && !hasExpected)
            {
                result.diff.pixels[output + 3] = 255;
                continue;
            }
            ++comparedPixels;
            bool different = hasActual != hasExpected;
            std::array<int, 4> a {}, e {}, errors {};
            if (hasActual)
            {
                const auto ai = (static_cast<std::size_t>(y) * actual.width + x) * 4;
                for (int c = 0; c < 4; ++c)
                    a[c] = actual.pixels[ai + c];
            }
            if (hasExpected)
            {
                const auto ei = (static_cast<std::size_t>(y) * expected.width + x) * 4;
                for (int c = 0; c < 4; ++c)
                    e[c] = expected.pixels[ei + c];
            }
            if (hasActual && hasExpected)
            {
                for (int c = 0; c < 4; ++c)
                {
                    errors[c] = std::abs(a[c] - e[c]);
                    maxError = std::max(maxError, errors[c]);
                    different |= errors[c] > tolerance;
                }
                // Fourfold RGB absolute error; alpha error is shown in every RGB channel.
                for (int c = 0; c < 3; ++c)
                    result.diff.pixels[output + c] = static_cast<unsigned char>(
                        std::min(255, 4 * std::max(errors[c], errors[3])));
            }
            else
            {
                // Magenta marks actual-only pixels; cyan marks expected-only pixels.
                result.diff.pixels[output] = hasActual ? 255 : 0;
                result.diff.pixels[output + 1] = hasExpected ? 255 : 0;
                result.diff.pixels[output + 2] = 255;
            }
            result.diff.pixels[output + 3] = 255;
            if (different)
            {
                ++failures;
                if (firstX < 0)
                {
                    firstX = x;
                    firstY = y;
                    std::ostringstream values;
                    if (hasActual)
                        values << "actual RGBA (" << a[0] << ',' << a[1] << ',' << a[2] << ',' << a[3] << ')';
                    else
                        values << "actual RGBA absent";
                    if (hasExpected)
                        values << ", expected RGBA (" << e[0] << ',' << e[1] << ',' << e[2] << ',' << e[3] << ')';
                    else
                        values << ", expected RGBA absent";
                    firstValues = values.str();
                }
            }
        }
    }
    result.matches = actual.width == expected.width && actual.height == expected.height && failures == 0;
    std::ostringstream details;
    if (actual.width != expected.width || actual.height != expected.height)
        details << "Size mismatch; ";
    details << "actual " << actual.width << 'x' << actual.height << ", expected " << expected.width << 'x'
        << expected.height << "; tolerance " << tolerance << "; failing pixels " << failures << '/' << comparedPixels
        << " (" << std::fixed << std::setprecision(2) << (100.0 * static_cast<double>(failures) / comparedPixels)
        << "%), maximum absolute component error " << maxError;
    if (firstX >= 0)
        details << "; first difference (" << firstX << ',' << firstY << ") top-left: " << firstValues;
    result.details = details.str();
    return result;
}

static std::string writeImage(const std::filesystem::path& path, const Image& image)
{
    if (!validImage(image))
        return "invalid image";
    std::ofstream file(path, std::ios::binary);
    if (!file)
        return "cannot open file";
    const auto write = [](void* context, void* data, const int size)
    {
        static_cast<std::ofstream*>(context)->write(static_cast<const char*>(data), size);
    };
    if (!stbi_write_png_to_func(write, &file, image.width, image.height, 4, image.pixels.data(), image.width * 4))
        return "PNG encoding failed";
    file.close();
    return file ? std::string() : "file write failed";
}

::testing::AssertionResult compareProjectImage(
    const Ftoy::App::AutomatedRun& configuration, const Image& actual, const Image& expected, const int tolerance)
{
    const auto comparison = compareImages(actual, expected, tolerance);
    if (comparison.matches)
        return ::testing::AssertionSuccess();
    std::ostringstream message;
    message << "Requested viewport " << configuration.width << 'x' << configuration.height << ", completed frames "
        << configuration.frames << ", final iFrame " << configuration.frames - 1 << "; " << comparison.details;
    const auto directory = artifactDirectory();
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error)
        message << "\nCannot create artifact directory " << directory << ": " << error.message();
    else
    {
        const std::array<std::pair<const char*, const Image*>, 3> files {{
            {"actual.png", &actual}, {"expected.png", &expected}, {"diff.png", &comparison.diff}}};
        for (const auto& [name, image] : files)
        {
            const auto path = directory / name;
            const auto writeError = writeImage(path, *image);
            message << '\n' << path;
            if (!writeError.empty())
                message << ": " << writeError;
        }
    }
    return ::testing::AssertionFailure() << message.str();
}
} // namespace integration
