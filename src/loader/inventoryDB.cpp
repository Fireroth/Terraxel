#include "inventoryDB.hpp"
#include "blockDB.hpp"
#include "../core/logger.hpp"
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;
using json = nlohmann::json;

std::vector<InventoryTab> InventoryDB::tabs;

static std::string toLowerString(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

uint16_t InventoryDB::resolveBlockRef(const json& value) {
    if (value.is_number_unsigned() || value.is_number_integer()) {
        int id = value.get<int>();
        if (id > 0 && id <= 65535 && BlockDB::hasBlock(static_cast<uint16_t>(id))) {
            return static_cast<uint16_t>(id);
        }
        return 0;
    }

    if (value.is_string()) {
        std::string str = value.get<std::string>();
        try {
            size_t idx = 0;
            int id = std::stoi(str, &idx);
            if (idx == str.size() && id > 0 && id <= 65535 && BlockDB::hasBlock(static_cast<uint16_t>(id))) {
                return static_cast<uint16_t>(id);
            }
        } catch (...) {}
    }

    return 0;
}

void InventoryDB::buildFallbackTabs() {
    tabs.clear();
    std::unordered_map<std::string, size_t> tabIndices;

    for (uint16_t id : BlockDB::getRegisteredBlockIDs()) {
        if (id == 0) continue;
        const auto* info = BlockDB::getBlockInfo(id);
        if (!info) continue;

        const std::string tabName = info->tabName.empty() ? "Blocks" : info->tabName;
        auto it = tabIndices.find(tabName);
        if (it == tabIndices.end()) {
            InventoryTab tab;
            tab.id = toLowerString(tabName);
            tab.name = tabName;
            tab.tabName = tabName;
            tab.iconBlockId = id;
            tab.isInternal = (tabName == "Internal");
            tabIndices[tabName] = tabs.size();
            tabs.push_back(tab);
            it = tabIndices.find(tabName);
        }
        tabs[it->second].blocks.push_back(id);
    }

    InventoryTab searchTab;
    searchTab.id = "search";
    searchTab.name = "Search Blocks";
    searchTab.isSearch = true;
    searchTab.alignRight = true;
    tabs.push_back(searchTab);
}

void InventoryDB::init() {
    LOG_INFO("InventoryDB: Initializing...");
    tabs.clear();

    fs::path invPath = fs::current_path() / "assets/inventory.json";
    if (!fs::exists(invPath) || !fs::is_regular_file(invPath)) {
        invPath = fs::current_path() / "inventory.json";
    }

    std::vector<fs::path> inventoryFiles;
    if (fs::exists(invPath) && fs::is_regular_file(invPath)) {
        inventoryFiles.push_back(invPath);
    }

    fs::path assetPacksDir = fs::current_path() / "assetPacks";
    if (fs::exists(assetPacksDir) && fs::is_directory(assetPacksDir)) {
        std::vector<fs::path> packFiles;
        for (const auto& pack : fs::directory_iterator(assetPacksDir)) {
            fs::path packInventory = pack.path() / "inventory.json";
            if (fs::is_regular_file(packInventory))
                packFiles.push_back(packInventory);
        }
        std::sort(packFiles.begin(), packFiles.end());
        inventoryFiles.insert(inventoryFiles.end(), packFiles.begin(), packFiles.end());
    }

    if (inventoryFiles.empty()) {
        LOG_WARN("InventoryDB: could not find 'inventory.json' at ", invPath.string(), ", using fallback tabs");
        buildFallbackTabs();
        return;
    }

    for (const auto& filePath : inventoryFiles) {
        std::ifstream file(filePath);
        if (!file.is_open()) {
            LOG_ERROR("InventoryDB: failed to open ", filePath.string());
            continue;
        }

        try {
            json j;
            file >> j;

            if (!j.contains("tabs") || !j["tabs"].is_array()) {
                LOG_ERROR("InventoryDB: 'tabs' array missing in ", filePath.string());
                continue;
            }

            for (const auto& tabJson : j["tabs"]) {
                if (!tabJson.is_object()) continue;

                InventoryTab tab;
                tab.name = tabJson.value("name", std::string("Tab"));
                tab.id = tabJson.value("id", toLowerString(tab.name));
                tab.tabName = tabJson.value("tabName", tab.name);

                std::string typeStr = toLowerString(tabJson.value("type", std::string("blocks")));
                tab.isSearch = (typeStr == "search") || tabJson.value("search", false);
                tab.isInternal = tabJson.value("internal", toLowerString(tab.tabName) == "internal");

                std::string alignStr = toLowerString(tabJson.value("align", tab.isSearch ? std::string("right") : std::string("left")));
                tab.alignRight = (alignStr == "right");

                if (tabJson.contains("icon")) {
                    tab.iconBlockId = resolveBlockRef(tabJson["icon"]);
                    if (tab.iconBlockId == 0 && !tab.isSearch) {
                        LOG_WARN("InventoryDB: Could not resolve icon for tab '", tab.name, "'");
                    }
                }

                auto existingTab = std::find_if(tabs.begin(), tabs.end(), [&](const InventoryTab& existing) {
                    return existing.id == tab.id;
                });
                if (existingTab != tabs.end()) {
                    *existingTab = std::move(tab);
                } else {
                    tabs.push_back(std::move(tab));
                }
            }
        } catch (const std::exception& e) {
            LOG_ERROR("InventoryDB: JSON parse error in ", filePath.string(), ": ", e.what());
        }
    }

    if (tabs.empty()) {
        LOG_WARN("InventoryDB: No tabs defined in inventory files, using fallback tabs");
        buildFallbackTabs();
        return;
    }

    std::unordered_map<std::string, size_t> lookup;
    for (size_t i = 0; i < tabs.size(); ++i) {
        if (tabs[i].isSearch) continue;
        lookup[toLowerString(tabs[i].tabName)] = i;
        lookup[toLowerString(tabs[i].name)] = i;
        lookup[toLowerString(tabs[i].id)] = i;
    }

    for (uint16_t id : BlockDB::getRegisteredBlockIDs()) {
        if (id == 0) continue;
        const auto* info = BlockDB::getBlockInfo(id);
        if (!info) continue;

        const std::string blockTab = info->tabName.empty() ? "Blocks" : info->tabName;
        const std::string blockTabLower = toLowerString(blockTab);
        auto it = lookup.find(blockTabLower);
        if (it == lookup.end()) {
            InventoryTab extraTab;
            extraTab.id = blockTabLower;
            extraTab.name = blockTab;
            extraTab.tabName = blockTab;
            extraTab.iconBlockId = id;
            extraTab.isInternal = (blockTabLower == "internal");
            size_t newIdx = tabs.size();
            tabs.push_back(std::move(extraTab));
            lookup[blockTabLower] = newIdx;
            it = lookup.find(blockTabLower);
        }
        tabs[it->second].blocks.push_back(id);
    }

    for (auto& tab : tabs) {
        if (tab.iconBlockId == 0 && !tab.isSearch && !tab.blocks.empty()) {
            tab.iconBlockId = tab.blocks[0];
        }
    }

    LOG_INFO("InventoryDB: Loaded ", tabs.size(), " tabs from ", inventoryFiles.size(), " inventory files");
}

const std::vector<InventoryTab>& InventoryDB::getTabs() {
    return tabs;
}
