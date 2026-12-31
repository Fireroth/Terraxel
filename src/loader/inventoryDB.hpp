#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <nlohmannJSON/json.hpp>

struct InventoryTab {
    std::string id;
    std::string name;
    std::string tabName;
    uint16_t iconBlockId = 0;
    bool isSearch = false;
    bool isInternal = false;
    bool alignRight = false;
    std::vector<uint16_t> blocks;
};

class InventoryDB {
public:
    static void init();
    static const std::vector<InventoryTab>& getTabs();
    static uint16_t resolveBlockRef(const nlohmann::json& value);

private:
    static std::vector<InventoryTab> tabs;
    static void buildFallbackTabs();
};

