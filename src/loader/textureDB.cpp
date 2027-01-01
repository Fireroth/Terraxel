#include "textureDB.hpp"
#include "../core/logger.hpp"
#include "../core/options.hpp"
#include <stb_image.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

std::vector<TextureDB::TextureEntry> TextureDB::textures;
std::unordered_map<std::string, int> TextureDB::nameToLayer;
GLuint TextureDB::textureAtlas = 0;
int TextureDB::tileWidth = 16;
int TextureDB::tileHeight = 16;
int TextureDB::maxLayers = 256;
int TextureDB::fallbackLayer = 0;
int TextureDB::structureAirLayer = 0;

static std::string normalizeTextureName(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.size() > 4) {
        std::string ext = name.substr(name.size() - 4);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (ext == ".png") {
            name.resize(name.size() - 4);
        }
    }
    return name;
}

static void bleedTransparentPixels(unsigned char* pixels, int w, int h) {
    std::vector<unsigned char> copyScratch(w * h * 4);
    std::memcpy(copyScratch.data(), pixels, copyScratch.size());

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int i = (y * w + x) * 4;
            if (copyScratch[i + 3] == 0) {
                int rsum = 0, gsum = 0, bsum = 0, count = 0;
                for (int oy = -1; oy <= 1; ++oy) {
                    int ny = y + oy;
                    if (ny < 0 || ny >= h) continue;
                    for (int ox = -1; ox <= 1; ++ox) {
                        int nx = x + ox;
                        if (nx < 0 || nx >= w) continue;
                        int ni = (ny * w + nx) * 4;
                        if (copyScratch[ni + 3] > 0) {
                            rsum += copyScratch[ni + 0];
                            gsum += copyScratch[ni + 1];
                            bsum += copyScratch[ni + 2];
                            ++count;
                        }
                    }
                }
                if (count > 0) {
                    pixels[i + 0] = static_cast<unsigned char>(rsum / count);
                    pixels[i + 1] = static_cast<unsigned char>(gsum / count);
                    pixels[i + 2] = static_cast<unsigned char>(bsum / count);
                }
            }
        }
    }
}

static std::vector<unsigned char> resizeNearestRGBA(const unsigned char* src, int srcW, int srcH, int dstW, int dstH) {
    std::vector<unsigned char> out(dstW * dstH * 4, 0);
    for (int y = 0; y < dstH; ++y) {
        int sy = std::min(srcH - 1, (y * srcH) / dstH);
        for (int x = 0; x < dstW; ++x) {
            int sx = std::min(srcW - 1, (x * srcW) / dstW);
            int si = (sy * srcW + sx) * 4;
            int di = (y * dstW + x) * 4;
            out[di + 0] = src[si + 0];
            out[di + 1] = src[si + 1];
            out[di + 2] = src[si + 2];
            out[di + 3] = src[si + 3];
        }
    }
    return out;
}

static std::vector<unsigned char> makeCheckerboardPixels(
    int w, int h,
    unsigned char r1, unsigned char g1, unsigned char b1,
    unsigned char r2, unsigned char g2, unsigned char b2
) {
    std::vector<unsigned char> pixels(w * h * 4);
    int tileW = std::max(1, w / 2);
    int tileH = std::max(1, h / 2);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            bool first = ((x / tileW) + (y / tileH)) % 2 == 0;
            int i = (y * w + x) * 4;
            pixels[i + 0] = first ? r1 : r2;
            pixels[i + 1] = first ? g1 : g2;
            pixels[i + 2] = first ? b1 : b2;
            pixels[i + 3] = 255;
        }
    }
    return pixels;
}

void TextureDB::init() {
    LOG_INFO("TextureDB: Initializing...");
    cleanup();

    GLint gpuMaxLayers = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &gpuMaxLayers);
    maxLayers = (gpuMaxLayers > 0) ? static_cast<int>(gpuMaxLayers) : 256;

    fs::path texturesRoot = fs::current_path() / "assets/textures";
    if (!fs::exists(texturesRoot) || !fs::is_directory(texturesRoot)) {
        texturesRoot = fs::current_path() / "textures";
    }
    if (!fs::exists(texturesRoot) || !fs::is_directory(texturesRoot)) {
        LOG_ERROR("TextureDB: could not find 'textures' directory at ", texturesRoot);
    }

    const std::vector<std::string> subDirs = {"blocks", "particles"};
    std::vector<std::pair<fs::path, std::string>> files;

    for (const std::string& subDir : subDirs) {
        fs::path dir = texturesRoot / subDir;
        if (!fs::exists(dir) || !fs::is_directory(dir)) {
            LOG_WARN("TextureDB: subdirectory not found: ", dir);
            continue;
        }
        for (const auto& entry : fs::recursive_directory_iterator(dir)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (ext != ".png") continue;

            std::string rel = fs::relative(entry.path(), texturesRoot).generic_string();
            files.emplace_back(entry.path(), normalizeTextureName(rel));
        }
    }

    fs::path assetPacksDir = fs::current_path() / "assetPacks";
    if (fs::exists(assetPacksDir) && fs::is_directory(assetPacksDir)) {
        for (const auto& pack : fs::directory_iterator(assetPacksDir)) {
            fs::path packTexturesDir = pack.path() / "textures";
            if (!fs::is_directory(packTexturesDir)) continue;
            for (const auto& entry : fs::recursive_directory_iterator(packTexturesDir)) {
                if (!entry.is_regular_file()) continue;
                std::string ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                if (ext != ".png") continue;

                std::string rel = fs::relative(entry.path(), packTexturesDir).generic_string();
                files.emplace_back(entry.path(), normalizeTextureName(rel));
            }
        }
    }

    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return a.second < b.second;
    });

    tileWidth = 0;
    tileHeight = 0;
    stbi_set_flip_vertically_on_load(true);

    const int maxDiskTextures = std::max(0, maxLayers - 2);
    for (const auto& [filePath, relName] : files) {
        if (static_cast<int>(textures.size()) >= maxDiskTextures) {
            LOG_ERROR("TextureDB: Texture count reached GPU GL_MAX_ARRAY_TEXTURE_LAYERS limit (", maxLayers, "), skipping remaining textures starting at '", relName, "'");
            break;
        }

        int w = 0, h = 0, channels = 0;
        unsigned char* data = stbi_load(filePath.string().c_str(), &w, &h, &channels, 4);
        if (!data) {
            LOG_ERROR("TextureDB: Failed to load texture: ", filePath.string());
            continue;
        }

        if (tileWidth == 0 || tileHeight == 0) {
            tileWidth = w;
            tileHeight = h;
        }

        std::vector<unsigned char> pixels;
        if (w != tileWidth || h != tileHeight) {
            LOG_WARN("TextureDB: Texture '", relName, "' size (", w, "x", h, ") differs from ", tileWidth, "x", tileHeight, ", resizing");
            pixels = resizeNearestRGBA(data, w, h, tileWidth, tileHeight);
        } else {
            pixels.assign(data, data + static_cast<size_t>(w * h * 4));
        }
        stbi_image_free(data);

        bleedTransparentPixels(pixels.data(), tileWidth, tileHeight);

        std::string stem = filePath.stem().string();
        int layer = static_cast<int>(textures.size());

        TextureEntry entry;
        entry.name = stem;
        entry.relativeName = relName;
        entry.path = filePath.string();
        entry.layer = layer;
        entry.pixels = std::move(pixels);
        textures.push_back(std::move(entry));

        if (nameToLayer.find(stem) != nameToLayer.end()) {
            LOG_WARN("TextureDB: Duplicate texture name '", stem, "' at ", relName, " (use relative name '", relName, "' to disambiguate)");
        } else {
            nameToLayer[stem] = layer;
        }
        nameToLayer[relName] = layer;
    }

    if (tileWidth == 0 || tileHeight == 0) {
        tileWidth = 16;
        tileHeight = 16;
    }

    auto addBuiltinTexture = [&](const std::string& builtinName, std::vector<unsigned char> pixels) -> int {
        int layer = static_cast<int>(textures.size());
        TextureEntry entry;
        entry.name = builtinName;
        entry.relativeName = builtinName;
        entry.layer = layer;
        entry.pixels = std::move(pixels);
        textures.push_back(std::move(entry));
        nameToLayer[builtinName] = layer;
        return layer;
    };

    // 2x2 purple & black missing texture
    if (static_cast<int>(textures.size()) < maxLayers) {
        fallbackLayer = addBuiltinTexture("__fallback", makeCheckerboardPixels(tileWidth, tileHeight, 255, 0, 255, 0, 0, 0));
    }
    // green & yellow pattern
    if (static_cast<int>(textures.size()) < maxLayers) {
        structureAirLayer = addBuiltinTexture("__structure_air", makeCheckerboardPixels(tileWidth, tileHeight, 0, 255, 0, 255, 255, 0));
    } else {
        structureAirLayer = fallbackLayer;
    }

    buildTextureAtlas();
    LOG_INFO("TextureDB: Loaded ", textures.size(), "/", maxLayers, " textures (", tileWidth, "x", tileHeight, ")");
}

void TextureDB::buildTextureAtlas() {
    if (textures.empty()) return;

    if (textureAtlas == 0) {
        glGenTextures(1, &textureAtlas);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, textureAtlas);

    GLsizei layerCount = static_cast<GLsizei>(textures.size());
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, tileWidth, tileHeight, layerCount, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    for (const auto& entry : textures) {
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, entry.layer, tileWidth, tileHeight, 1, GL_RGBA, GL_UNSIGNED_BYTE, entry.pixels.data());
    }

    int maxMipLevel = getOptionInt("mipmap_levels");
    float lodBias = getOptionFloat("lod_bias");
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, maxMipLevel);
    glTexParameterf(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_LOD_BIAS, lodBias);

    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);

    int mipmapOption = getOptionInt("use_mipmaps");
    if (mipmapOption) {
        if (mipmapOption == 1) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        } else if (mipmapOption == 2) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        } else if (mipmapOption == 3) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        }
    } else {
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    }
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
}

void TextureDB::reloadTextureAtlas() {
    if (textureAtlas != 0) {
        glDeleteTextures(1, &textureAtlas);
        textureAtlas = 0;
    }
    buildTextureAtlas();
    LOG_INFO("TextureDB: Texture atlas reloaded");
}

void TextureDB::cleanup() {
    if (textureAtlas != 0) {
        glDeleteTextures(1, &textureAtlas);
        textureAtlas = 0;
    }
    textures.clear();
    nameToLayer.clear();
    tileWidth = 16;
    tileHeight = 16;
    maxLayers = 256;
    fallbackLayer = 0;
    structureAirLayer = 0;
}

int TextureDB::getTextureLayer(const std::string& name) {
    if (name.empty()) return fallbackLayer;
    std::string key = normalizeTextureName(name);
    auto it = nameToLayer.find(key);
    if (it != nameToLayer.end()) {
        return it->second;
    }
    LOG_WARN("TextureDB: Texture '", name, "' not found, using fallback layer ", fallbackLayer);
    return fallbackLayer;
}

int TextureDB::getFallbackLayer() {
    return fallbackLayer;
}

int TextureDB::getStructureAirLayer() {
    return structureAirLayer;
}

bool TextureDB::hasTexture(const std::string& name) {
    if (name.empty()) return false;
    return nameToLayer.find(normalizeTextureName(name)) != nameToLayer.end();
}

GLuint TextureDB::getTextureAtlas() {
    return textureAtlas;
}

int TextureDB::getTextureCount() {
    return static_cast<int>(textures.size());
}

int TextureDB::getMaxTextureLayers() {
    return maxLayers;
}

