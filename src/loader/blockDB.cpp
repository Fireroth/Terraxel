#include <filesystem>
#include <fstream>
#include <nlohmannJSON/json.hpp>
#include "blockDB.hpp"
#include "textureDB.hpp"
#include "../core/options.hpp"
#include "../core/logger.hpp"

std::unordered_map<uint16_t, BlockDB::BlockInfo> BlockDB::blockData;
const BlockDB::BlockInfo* BlockDB::blockDataArray[65536] = {nullptr};
std::vector<uint16_t> BlockDB::registeredBlockIDs;
namespace fs = std::filesystem;

void BlockDB::init() {
    LOG_INFO("BlockDB: Initializing...");
    blockData.clear();

    fs::path blocksDir = fs::current_path() / "assets/blocks";
    bool hasBlocksDir = fs::exists(blocksDir) && fs::is_directory(blocksDir);
    if (!hasBlocksDir) {
        LOG_ERROR("BlockDB: could not find 'blocks' directory at ", blocksDir);
    }

    std::vector<fs::path> blockFiles;
    if (hasBlocksDir) {
        for (const auto& entry : fs::recursive_directory_iterator(blocksDir)) {
            if (entry.is_regular_file() && entry.path().extension() == ".json")
                blockFiles.push_back(entry.path());
        }
    }

    fs::path assetPacksDir = fs::current_path() / "assetPacks";
    if (fs::exists(assetPacksDir) && fs::is_directory(assetPacksDir)) {
        for (const auto& pack : fs::directory_iterator(assetPacksDir)) {
            fs::path packBlocksDir = pack.path() / "blocks";
            if (!fs::is_directory(packBlocksDir)) continue;
            for (const auto& entry : fs::recursive_directory_iterator(packBlocksDir)) {
                if (entry.is_regular_file() && entry.path().extension() == ".json")
                    blockFiles.push_back(entry.path());
            }
        }
    }
    std::sort(blockFiles.begin(), blockFiles.end());

    // Temp entries to pick fast/slow variant
    struct TempEntry {
        std::string baseName;
        std::string variant;
        int id;
        BlockInfo info;
    };

    std::vector<TempEntry> tempEntries;

    for (const auto& filePath : blockFiles) {
        std::ifstream in(filePath);
        if (!in.is_open()) {
            LOG_ERROR("BlockDB: failed to open ", filePath);
            continue;
        }

        try {
            nlohmann::json j;
            in >> j;

            int blocksLoaded = 0;
            for (auto it = j.begin(); it != j.end(); it++) {
                const std::string blockKey = it.key();
                const auto &obj = it.value();

                if (!obj.contains("id")) continue;
                int id = obj["id"].get<int>();
                if (id < 0 || id > 65535) continue;

                int fallbackLayer = TextureDB::getFallbackLayer();
                BlockInfo info;
                for (int t = 0; t < 6; t++)
                    info.textureLayers[t] = fallbackLayer;

                info.multiTextureLayers.clear();
                for (int setIndex = 1; setIndex <= 16; setIndex++) {
                    std::string key = (setIndex == 1) ? std::string("textures") : std::string("textures") + std::to_string(setIndex);
                    if (!obj.contains(key) || !obj[key].is_array()) break;

                    std::array<int, 6> setArr;
                    setArr.fill(fallbackLayer);

                    int idx = 0;
                    for (const auto &tex : obj[key]) {
                        if (idx >= 6) break;
                        if (tex.is_string()) {
                            setArr[idx] = TextureDB::getTextureLayer(tex.get<std::string>());
                        }
                        idx++;
                    }
                    if (idx == 1) {
                        for (int i = 1; i < 6; i++) setArr[i] = setArr[0];
                    }
                    info.multiTextureLayers.push_back(setArr);
                }

                // Keep backward compatible with single textureLayers
                if (!info.multiTextureLayers.empty()) {
                    auto &first = info.multiTextureLayers.front();
                    for (int t = 0; t < 6; t++)
                        info.textureLayers[t] = first[t];
                }

                info.transparent = obj.value("transparent", false);
                info.translucent = obj.value("translucent", false);
                info.liquid = obj.value("liquid", false);
                info.drag = obj.value("drag", info.liquid ? 5.0f : 0.0f);
                info.name = obj.value("name", blockKey);
                info.modelName = obj.value("model", std::string("cube"));
                info.renderFacesInBetween = obj.value("renderFacesInBetween", false);
                info.tabName = obj.value("tabName", std::string("Blocks"));
                info.lightEmission = obj.value("lightEmission", 0);
                if (obj.contains("particles") && obj["particles"].is_object()) {
                    const auto &p = obj["particles"];
                    info.particles.breakParticle = p.value("break", info.particles.breakParticle);
                    info.particles.stepParticle = p.value("step", info.particles.stepParticle);
                    info.particles.landingParticle = p.value("landing", info.particles.landingParticle);
                    info.particles.splashParticle = p.value("splash", std::string(""));
                    info.particles.swimParticle = p.value("swim", std::string(""));
                    if (p.contains("ambient")) {
                        if (p["ambient"].is_string()) {
                            info.particles.ambientParticles.push_back(p["ambient"].get<std::string>());
                        } else if (p["ambient"].is_array()) {
                            for (const auto &item : p["ambient"]) {
                                if (item.is_string()) info.particles.ambientParticles.push_back(item.get<std::string>());
                            }
                        }
                    }
                }

                std::string baseName = blockKey;
                std::string variant;
                if (auto pos = blockKey.find(':'); pos != std::string::npos) {
                    baseName = blockKey.substr(0, pos);
                    variant = blockKey.substr(pos + 1);
                }
                info.key = baseName;

                tempEntries.push_back({baseName, variant, id, info});
                blocksLoaded++;
            }

            LOG_INFO("BlockDB: found ", blocksLoaded, " blocks in ", filePath.filename().string());

        } catch (std::exception &e) {
            LOG_ERROR("BlockDB: JSON parse error in ", filePath, ": ", e.what());
            continue;
        }
    }

    bool fasterModels = (getOptionInt("faster_models") != 0);
    std::string preferred = fasterModels ? "fast" : "slow";
    std::string fallback  = fasterModels ? "slow" : "fast";

    std::unordered_map<std::string, std::vector<TempEntry>> grouped;
    for (auto &te : tempEntries)
        grouped[te.baseName].push_back(te);

    for (auto &[baseName, vec] : grouped) {
        TempEntry *chosen = nullptr;

        for (auto &te : vec)
            if (te.variant == preferred)
                chosen = &te;

        if (!chosen)
            for (auto &te : vec)
                if (te.variant == fallback)
                    chosen = &te;

        if (!chosen)
            chosen = &vec[0];

        blockData[(uint16_t)chosen->id] = chosen->info;
    }

    BlockInfo fallbackBlock;
    int fallbackBlockLayer = TextureDB::getFallbackLayer();
    for (int t = 0; t < 6; t++) {
        fallbackBlock.textureLayers[t] = fallbackBlockLayer;
    }
    fallbackBlock.transparent = false;
    fallbackBlock.translucent = false;
    fallbackBlock.liquid = false;
    fallbackBlock.name = "Fallback Block";
    fallbackBlock.modelName = "cube";
    fallbackBlock.drag = 0.0f;
    fallbackBlock.renderFacesInBetween = false;
    fallbackBlock.tabName = "Internal";
    fallbackBlock.lightEmission = 0;

    blockData[65000] = fallbackBlock;

    BlockInfo structureAir;
    int structureAirLayer = TextureDB::getStructureAirLayer();
    for (int t = 0; t < 6; t++) {
        structureAir.textureLayers[t] = structureAirLayer;
    }
    structureAir.transparent = false;
    structureAir.translucent = false;
    structureAir.liquid = false;
    structureAir.drag = 0.0f;
    structureAir.key = "structure_air";
    structureAir.name = "Structure Air";
    structureAir.modelName = "cube";
    structureAir.renderFacesInBetween = false;
    structureAir.tabName = "Internal";
    structureAir.lightEmission = 0;

    blockData[65001] = structureAir;

    registeredBlockIDs.clear();
    for (int i = 0; i < 65536; i++) {
        auto iterator = blockData.find(static_cast<uint16_t>(i));
        if (iterator != blockData.end()) {
            blockDataArray[i] = &iterator->second;
            registeredBlockIDs.push_back(static_cast<uint16_t>(i));
        } else {
            blockDataArray[i] = nullptr;
        }
    }

    LOG_INFO("BlockDB: loaded ", blockData.size(), " blocks");
}

bool BlockDB::hasBlock(uint16_t blockId) {
    return blockId != 0 && blockDataArray[blockId] != nullptr;
}

const BlockDB::BlockInfo* BlockDB::getBlockInfo(const uint16_t& blockName) {
    const BlockInfo* info = blockDataArray[blockName];
    if (!info) {
        return blockDataArray[65000];
    }
    return info;
}

const std::vector<uint16_t>& BlockDB::getRegisteredBlockIDs() {
    return registeredBlockIDs;
}
