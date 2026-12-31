#pragma once

#include <glad/glad.h>
#include <string>
#include <unordered_map>
#include <vector>

class TextureDB {
public:
    static void init();
    static void reloadTextureAtlas();
    static void cleanup();

    static int getTextureLayer(const std::string& name);
    static int getFallbackLayer();
    static int getStructureAirLayer();
    static bool hasTexture(const std::string& name);
    static GLuint getTextureAtlas();
    static int getTextureCount();
    static int getMaxTextureLayers();

private:
    struct TextureEntry {
        std::string name;
        std::string relativeName;
        std::string path;
        int layer = 0;
        std::vector<unsigned char> pixels;
    };

    static std::vector<TextureEntry> textures;
    static std::unordered_map<std::string, int> nameToLayer;
    static GLuint textureAtlas;
    static int tileWidth;
    static int tileHeight;
    static int maxLayers;
    static int fallbackLayer;
    static int structureAirLayer;

    static void buildTextureAtlas();
};

