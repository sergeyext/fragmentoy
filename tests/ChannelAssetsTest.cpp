#include <cstring>
#include <algorithm>
#include <filesystem>
#include <fstream>

#include <gtest/gtest.h>
#include <stb_image_write.h>
#include <stb_image.h>

#include "Assets/VideoDecoder.hpp"

#include "Assets/ChannelAssets.hpp"

TEST(ChannelAssets, ManifestProvidesLogicalFormats)
{
    const auto catalog = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    const auto find = [&](const char* name) {
        return std::ranges::find_if(catalog, [&](const auto& asset) { return asset.name == name; });
    };
    const auto pebbles = find("Pebbles");
    ASSERT_NE(pebbles, catalog.end());
    EXPECT_EQ(pebbles->format.channels, 1);
    const auto image = Ftoy::Assets::decodeChannel(*pebbles, false);
    EXPECT_EQ(image.pixels[0].size(), static_cast<std::size_t>(image.width) * image.height);
    const auto font = find("Font 1");
    ASSERT_NE(font, catalog.end());
    EXPECT_EQ(font->format.channels, 4);
    const auto cube = find("Forest Blurred");
    ASSERT_NE(cube, catalog.end());
    EXPECT_EQ(cube->kind, Ftoy::Render::StaticMediaKind::Cubemap);
    EXPECT_EQ(cube->format.channels, 3);
}

TEST(ChannelAssets, RedComponentIsNotLuminance)
{
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-channel-red.png";
    const unsigned char source[] = {10, 100, 200, 20, 110, 210, 30, 120, 220};
    ASSERT_TRUE(stbi_write_png(path.string().c_str(), 3, 1, 3, source, 9));
    Ftoy::Assets::ChannelAsset asset{path, Ftoy::Render::StaticMediaKind::Texture2D};
    asset.format.channels = 1;
    const auto image = Ftoy::Assets::decodeChannel(asset, false);
    EXPECT_EQ(image.pixels[0], (std::vector<unsigned char>{10, 20, 30}));
    std::filesystem::remove(path);
}

TEST(ChannelAssets, RejectsMissingManifestRecord)
{
    const auto root = std::filesystem::temp_directory_path() / "fragmentoy-channel-manifest-test";
    std::filesystem::create_directories(root / "textures");
    std::ofstream(root / "textures" / "missing.png") << "x";
    std::ofstream(root / "assets.json") << R"({"textures":{},"cubemaps":{}})";
    EXPECT_THROW(Ftoy::Assets::channelAssets(root), std::runtime_error);
    std::filesystem::remove_all(root);
}

TEST(ChannelAssets, PackedFormatsAndGrayscale)
{
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-channel-formats.png";
    const unsigned char rgba[] = {1, 2, 3, 4, 10, 20, 30, 40, 100, 110, 120, 130};
    ASSERT_TRUE(stbi_write_png(path.string().c_str(), 3, 1, 4, rgba, 12));
    Ftoy::Assets::ChannelAsset asset{path, Ftoy::Render::StaticMediaKind::Texture2D};
    for (int channels = 1; channels <= 4; ++channels)
    {
        asset.format.channels = channels;
        const auto image = Ftoy::Assets::decodeChannel(asset, false);
        ASSERT_EQ(image.pixels[0].size(), static_cast<std::size_t>(3 * channels));
        for (int x = 0; x < 3; ++x)
            for (int c = 0; c < channels; ++c)
                EXPECT_EQ(image.pixels[0][x * channels + c], rgba[x * 4 + c]);
    }
    const unsigned char gray[] = {11, 120, 220};
    ASSERT_TRUE(stbi_write_png(path.string().c_str(), 3, 1, 1, gray, 3));
    asset.format.channels = 3;
    auto image = Ftoy::Assets::decodeChannel(asset, false);
    EXPECT_EQ(image.pixels[0], (std::vector<unsigned char>{11, 11, 11, 120, 120, 120, 220, 220, 220}));
    asset.format.componentType = Ftoy::Render::PixelFormat::ComponentType::UInt16;
    image = Ftoy::Assets::decodeChannel(asset, false);
    ASSERT_EQ(image.pixels[0].size(), 18);
    std::uint16_t first = 0;
    std::memcpy(&first, image.pixels[0].data(), sizeof(first));
    EXPECT_EQ(first, 11 * 257);
    std::filesystem::remove(path);
}

TEST(ChannelAssets, ValidatesCategoryAndMetadata)
{
    const auto root = std::filesystem::temp_directory_path() / "fragmentoy-channel-invalid-test";
    std::filesystem::create_directories(root / "textures");
    std::ofstream(root / "textures" / "same.png") << "x";
    const auto check = [&](const char* json) {
        std::ofstream(root / "assets.json") << json;
        EXPECT_THROW(Ftoy::Assets::channelAssets(root), std::runtime_error);
    };
    check(R"({"textures":{},"cubemaps":{"same":{"name":"Cube","channels":3,"componentType":"uint8"}}})");
    check(R"({"textures":{"same":{"name":"Bad","channels":0,"componentType":"uint8"}}})");
    check(R"({"textures":{"same":{"name":"Bad","channels":3,"componentType":"float"}}})");
    check(R"({"textures":{"same":{"name":"","channels":3,"componentType":"uint8"}}})");
    std::filesystem::remove_all(root);
}

TEST(ChannelAssets, NativeSixteenBitComponentsArePreserved)
{
    const unsigned char png[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,3,0,0,0,1,16,0,0,0,0,110,27,151,43,0,0,0,15,73,68,65,84,120,156,99,16,50,89,125,246,223,29,0,9,98,3,153,252,167,22,82,0,0,0,0,73,69,78,68,174,66,96,130};
    const auto path = std::filesystem::temp_directory_path() / "fragmentoy-channel-16.png";
    { std::ofstream file(path, std::ios::binary); file.write(reinterpret_cast<const char*>(png), sizeof(png)); }
    Ftoy::Assets::ChannelAsset asset{path, Ftoy::Render::StaticMediaKind::Texture2D};
    asset.format.channels = 1;
    asset.format.componentType = Ftoy::Render::PixelFormat::ComponentType::UInt16;
    const auto image = Ftoy::Assets::decodeChannel(asset, false);
    ASSERT_EQ(image.pixels[0].size(), 6);
    std::array<std::uint16_t, 3> values{};
    std::memcpy(values.data(), image.pixels[0].data(), 6);
    EXPECT_EQ(values, (std::array<std::uint16_t, 3>{0x1234, 0xabcd, 0xfedc}));
    std::filesystem::remove(path);
}

TEST(ChannelAssets, BundledVolumeCatalogEntries)
{
    const auto catalog = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    for (const auto* name : {"Grey Noise3D", "RGBA Noise3D"})
    {
        const auto found = std::ranges::find_if(catalog, [&](const auto& asset) { return asset.name == name; });
        ASSERT_NE(found, catalog.end());
        EXPECT_EQ(found->kind, Ftoy::Render::StaticMediaKind::Volume);
        const auto image = Ftoy::Assets::decodeChannel(*found, false);
        EXPECT_EQ(image.width, 32);
        EXPECT_EQ(image.height, 32);
        EXPECT_EQ(image.depth, 32);
        const int channels = std::string(name) == "Grey Noise3D" ? 1 : 4;
        EXPECT_EQ(image.format.channels, channels);
        EXPECT_EQ(image.format.componentType, Ftoy::Render::PixelFormat::ComponentType::UInt8);
        EXPECT_EQ(image.pixels[0].size(), static_cast<std::size_t>(32 * 32 * 32 * channels));
    }
}


TEST(ChannelAssets, VolumeHeaderAndRelativeResolution)
{
    const auto root = std::filesystem::temp_directory_path() / "fragmentoy-volume-decode";
    std::filesystem::create_directories(root);
    const auto path = root / "asymmetric.bin";
    std::vector<unsigned char> data = {'B', 'I', 'N', 0, 2, 0, 0, 0, 3, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0,
                                       0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    const auto write = [&] { std::ofstream out(path, std::ios::binary); out.write(
        reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size())); };
    write();
    Ftoy::Project::ProjectChannel channel;
    channel.source = Ftoy::Project::ChannelSource::Volume;
    channel.assetPath = "asymmetric.bin";
    const auto asset = Ftoy::Assets::resolveChannelAsset(channel, {}, root / "project.json");
    auto image = Ftoy::Assets::decodeChannel(asset, true);
    EXPECT_EQ(image.kind, Ftoy::Render::StaticMediaKind::Volume);
    EXPECT_EQ(image.width, 2);
    EXPECT_EQ(image.height, 3);
    EXPECT_EQ(image.depth, 2);
    EXPECT_EQ(image.format.channels, 1);
    EXPECT_EQ(image.pixels[0], (std::vector<unsigned char>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}));
    const auto valid = data;
    const auto reject = [&] { write(); EXPECT_THROW(Ftoy::Assets::decodeChannel(asset, false), std::runtime_error); };
    data[0] = 'X'; reject(); data = valid;
    data.resize(19); reject(); data = valid;
    data.pop_back(); reject(); data = valid;
    data.push_back(0); reject(); data = valid;
    data[4] = 0; reject(); data = valid;
    for (int i = 4; i < 16; ++i) data[i] = 255;
    reject(); data = valid;
    for (int i = 4; i < 16; ++i) data[i] = (i % 4 == 3) ? 127 : 255;
    reject(); data = valid;
    data[17] = 1; reject(); data = valid;
    data[18] = 1; reject(); data = valid;
    data[16] = 2; reject(); data = valid;
    write();
    auto mismatch = asset;
    mismatch.name = "manifest entry";
    mismatch.format.channels = 4;
    EXPECT_THROW(Ftoy::Assets::decodeChannel(mismatch, false), std::runtime_error);
    mismatch.format.channels = 1;
    mismatch.format.componentType = Ftoy::Render::PixelFormat::ComponentType::UInt16;
    EXPECT_THROW(Ftoy::Assets::decodeChannel(mismatch, false), std::runtime_error);
    channel.assetId = "asymmetric";
    channel.assetPath.clear();
    auto different = asset;
    different.kind = Ftoy::Render::StaticMediaKind::Texture2D;
    EXPECT_THROW(Ftoy::Assets::resolveChannelAsset(channel, std::span(&different, 1), root / "project.json"),
                 std::runtime_error);
    std::filesystem::remove_all(root);
}

TEST(ChannelAssets, BundledVideoPreviewsMatchDecodedFirstFrame)
{
    const auto catalog = Ftoy::Assets::channelAssets(FRAGMENTOY_RESOURCES);
    int count = 0;
    for (const auto& asset : catalog)
    {
        if (!asset.isVideo) continue;
        ++count;
        ASSERT_TRUE(asset.dimensions);
        EXPECT_EQ(asset.format.channels, 4);
        EXPECT_EQ(asset.format.componentType, Ftoy::Render::PixelFormat::ComponentType::UInt8);
        Ftoy::Assets::VideoDecoder decoder(asset.path);
        EXPECT_EQ(decoder.width(), (*asset.dimensions)[0]);
        EXPECT_EQ(decoder.height(), (*asset.dimensions)[1]);
        std::vector<std::uint8_t> pixels(decoder.frameBytes());
        Ftoy::Assets::VideoFrameInfo info;
        ASSERT_TRUE(decoder.next(pixels, info));
        int width = 0, height = 0, channels = 0;
        auto* const preview = stbi_load(asset.previewPath.string().c_str(), &width, &height, &channels, 4);
        ASSERT_NE(preview, nullptr);
        ASSERT_EQ(width, decoder.width());
        ASSERT_EQ(height, decoder.height());
        EXPECT_TRUE(std::equal(pixels.begin(), pixels.end(), preview));
        stbi_image_free(preview);
        EXPECT_THROW(Ftoy::Assets::decodeChannel(asset, false), std::runtime_error);
        Ftoy::Project::ProjectChannel selection;
        selection.source = Ftoy::Project::ChannelSource::Video;
        selection.assetId = asset.path.stem().string();
        EXPECT_EQ(Ftoy::Assets::resolveChannelAsset(selection, catalog, {}).path, asset.path);
        selection.source = Ftoy::Project::ChannelSource::Texture2D;
        EXPECT_THROW(Ftoy::Assets::resolveChannelAsset(selection, catalog, {}), std::runtime_error);
    }
    EXPECT_EQ(count, 4);
}

TEST(ChannelAssets, MissingVideoPreviewIsSafeAndInvalidMetadataIsRejected)
{
    const auto root = std::filesystem::temp_directory_path() / "fragmentoy-video-manifest-test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "videos");
    std::ofstream(root / "videos" / "sample.webm") << "video fixture";
    std::ofstream(root / "assets.json") << R"({"videos":{"sample":{"name":"Video","channels":4,"componentType":"uint8","width":4,"height":3}}})";
    const auto assets = Ftoy::Assets::channelAssets(root);
    ASSERT_EQ(assets.size(), 1u);
    EXPECT_TRUE(assets.front().isVideo);
    EXPECT_FALSE(std::filesystem::exists(assets.front().previewPath));
    std::ofstream(root / "assets.json") << R"({"videos":{"sample":{"name":"Video","channels":3,"componentType":"uint8","width":4,"height":3}}})";
    EXPECT_THROW(Ftoy::Assets::channelAssets(root), std::runtime_error);
    std::filesystem::remove_all(root);
}
