#include <algorithm>
#include <cmath>
#include <fstream>
#include <shared_mutex>
#include <nlohmannJSON/json.hpp>
#include "particleSystem.hpp"
#include "../world/world.hpp"
#include "../world/chunk.hpp"
#include "../loader/blockDB.hpp"
#include "../loader/textureDB.hpp"
#include "../loader/modelDB.hpp"
#include "../world/block_interaction.hpp"
#include "../core/options.hpp"
#include "../core/logger.hpp"

using json = nlohmann::json;

static constexpr float TAU = 6.2831853f;
static constexpr float PARTICLE_RADIUS = 0.03f;
static constexpr float SETTLE_SPEED = 1.5f;
static constexpr int CACHE_RADIUS = 3;
static constexpr int CACHE_DIM = CACHE_RADIUS * 2 + 1;
static constexpr const char* FACE_NAMES[6] = {"north", "south", "west", "east", "up", "down"};
static constexpr float FACE_SHADE[7] = {0.90f, 0.90f, 0.80f, 0.80f, 1.00f, 0.70f, 0.95f};

static uint32_t fastRand(uint32_t& rng) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static float randFloat(uint32_t& rng, float minVal, float maxVal) {
    return minVal + static_cast<float>(fastRand(rng) >> 8) * (1.0f / 16777216.0f) * (maxVal - minVal);
}

static glm::vec3 randVec3(uint32_t& rng, const glm::vec3& minVal, const glm::vec3& maxVal) {
    return glm::vec3(randFloat(rng, minVal.x, maxVal.x), randFloat(rng, minVal.y, maxVal.y), randFloat(rng, minVal.z, maxVal.z));
}

static int faceIndex(const std::string& name) {
    static const std::unordered_map<std::string, int> faces = {
        {"north", 0}, {"front", 0}, {"south", 1}, {"back", 1}, {"west", 2}, {"left", 2},
        {"east", 3}, {"right", 3}, {"up", 4}, {"top", 4}, {"down", 5}, {"bottom", 5}
    };
    auto it = faces.find(name);
    return (it != faces.end()) ? it->second : -1;
}

static glm::vec2 parseRange(const json& v, const glm::vec2& def) {
    if (v.is_number()) return glm::vec2(v.get<float>());
    if (v.is_array() && v.size() >= 2) return glm::vec2(v[0].get<float>(), v[1].get<float>());
    return def;
}

static glm::vec2 readRange(const json& obj, const char* key, const glm::vec2& def) {
    return obj.contains(key) ? parseRange(obj[key], def) : def;
}

static void readVec(const json& obj, const char* key, float* out, size_t count) {
    if (!obj.contains(key) || !obj[key].is_array() || obj[key].size() < count) return;
    for (size_t i = 0; i < count; ++i) out[i] = obj[key][i].get<float>();
}

static ParticleSettings readSettings(const json& obj) {
    ParticleSettings s;
    s.maxDistance = obj.value("maxDistance", s.maxDistance);
    if (obj.contains("ambient") && obj["ambient"].is_object()) {
        const auto& a = obj["ambient"];
        s.ambient.samplesPerSecond = a.value("samplesPerSecond", s.ambient.samplesPerSecond);
        s.ambient.maxSamples = a.value("maxSamples", s.ambient.maxSamples);
        s.ambient.softCap = a.value("softCap", s.ambient.softCap);
        s.ambient.nearRadius = a.value("nearRadius", s.ambient.nearRadius);
        s.ambient.farRadius = readRange(a, "farRadius", s.ambient.farRadius);
        s.ambient.nearChance = a.value("nearChance", s.ambient.nearChance);
        s.ambient.verticalRange = a.value("verticalRange", s.ambient.verticalRange);
    }
    return s;
}

static void readDefFields(const json& obj, ParticleDef& d, bool defaultEndColor) {
    if (obj.contains("texture") && obj["texture"].is_string()) {
        std::string texName = obj["texture"].get<std::string>();
        if (texName == "block") {
            d.blockTexture = true;
        } else {
            d.blockTexture = false;
            d.textureLayer = TextureDB::getTextureLayer(texName);
        }
    }
    d.subUV = obj.value("subUV", d.subUV);
    if (obj.contains("face")) d.face = faceIndex(obj.value("face", std::string()));
    readVec(obj, "color", &d.color[0], 4);
    if (defaultEndColor) d.endColor = d.color;
    readVec(obj, "endColor", &d.endColor[0], 4);
    d.size = readRange(obj, "size", d.size);
    d.endSizeScale = obj.value("endSizeScale", d.endSizeScale);
    d.lifetime = readRange(obj, "lifetime", d.lifetime);
    d.emissive = obj.value("emissive", d.emissive);

    d.count = readRange(obj, "count", d.count);
    d.chance = obj.value("chance", d.chance);

    if (obj.contains("shape")) {
        d.shape = (obj.value("shape", std::string()) == "block") ? ParticleDef::Shape::Block : ParticleDef::Shape::Point;
    }
    readVec(obj, "offset", &d.offset[0], 3);
    readVec(obj, "spread", &d.spread[0], 3);
    if (obj.contains("velocity") && obj["velocity"].is_array() && obj["velocity"].size() >= 3) {
        for (int i = 0; i < 3; ++i) {
            glm::vec2 r = parseRange(obj["velocity"][i], glm::vec2(0.0f));
            d.velMin[i] = r.x;
            d.velMax[i] = r.y;
        }
    }

    d.outwardSpeed = readRange(obj, "outwardSpeed", d.outwardSpeed);
    d.inheritVelocity = obj.value("inheritVelocity", d.inheritVelocity);
    d.gravity = obj.value("gravity", d.gravity);
    d.drag = obj.value("drag", d.drag);
    d.bounce = obj.value("bounce", d.bounce);
    d.friction = obj.value("friction", d.friction);
    d.sway = obj.value("sway", d.sway);
    d.collides = obj.value("collides", d.collides);
    if (obj.contains("requires")) {
        std::string req = obj.value("requires", std::string());
        if (req == "airAbove") d.require = ParticleDef::Require::AirAbove;
        else if (req == "airBelow") d.require = ParticleDef::Require::AirBelow;
        else d.require = ParticleDef::Require::None;
    }
}

static inline glm::vec2 lightAt(Chunk* chunk, int lx, int by, int lz, uint8_t minBlockLight) {
    uint8_t sky = chunk->getSkyLight(lx, by, lz);
    uint8_t blk = chunk->getBlockLight(lx, by, lz);
    if (sky == 0 && blk == 0 && minBlockLight == 0 && by + 1 < Chunk::chunkHeight) {
        sky = chunk->getSkyLight(lx, by + 1, lz);
        blk = chunk->getBlockLight(lx, by + 1, lz);
    }
    return glm::vec2(static_cast<float>(sky), static_cast<float>(std::max(blk, minBlockLight)));
}

static glm::vec2 sampleLightWorld(World* world, const glm::dvec3& pos, uint8_t minBlockLight) {
    glm::vec2 open(15.0f, static_cast<float>(minBlockLight));
    if (!world) return open;

    int bx = static_cast<int>(std::floor(pos.x)), by = static_cast<int>(std::floor(pos.y)), bz = static_cast<int>(std::floor(pos.z));
    if (by >= Chunk::chunkHeight) return open;
    if (by < 0) return glm::vec2(0.0f, static_cast<float>(minBlockLight));

    int cx = worldToChunkCoord(bx, Chunk::chunkWidth);
    int cz = worldToChunkCoord(bz, Chunk::chunkDepth);
    Chunk* chunk = world->getChunk(cx, cz);
    if (!chunk) return open;
    return lightAt(chunk, bx - cx * Chunk::chunkWidth, by, bz - cz * Chunk::chunkDepth, minBlockLight);
}

static bool sampleBlockTexture(uint16_t blockType, int preferredFace, float subUV, uint32_t& rng, float& outLayer, glm::vec4& outRect, float& outShade) {
    const BlockDB::BlockInfo* info = BlockDB::getBlockInfo(blockType);
    if (!info) return false;

    const Model* model = ModelDB::getModel(info->modelName);
    glm::vec2 uvFrom(0.0f), uvTo(1.0f);
    int texLayer = info->textureLayers[0];
    int usedFace = 0;

    if (model && !model->cuboids.empty()) {
        const auto& cuboid = model->cuboids[fastRand(rng) % model->cuboids.size()];
        if (!cuboid.faces.empty()) {
            int wanted = (preferredFace >= 0) ? preferredFace : static_cast<int>(fastRand(rng) % 6);
            auto it = cuboid.faces.find(FACE_NAMES[wanted]);
            if (it == cuboid.faces.end()) it = cuboid.faces.begin();
            usedFace = std::max(0, faceIndex(it->first));
            uvFrom = it->second.uvFrom;
            uvTo = it->second.uvTo;
            texLayer = info->textureLayers[usedFace];
        }
    } else if (model && !model->planes.empty()) {
        size_t planeIdx = fastRand(rng) % model->planes.size();
        const auto& plane = model->planes[planeIdx];
        if (!plane.faces.empty()) {
            uvFrom = plane.faces.begin()->second.uvFrom;
            uvTo = plane.faces.begin()->second.uvTo;
        }
        if (!info->multiTextureLayers.empty()) {
            texLayer = info->multiTextureLayers[std::min(planeIdx, info->multiTextureLayers.size() - 1)][0];
        }
        usedFace = 6;
    }

    float rangeU = std::max(0.02f, uvTo.x - uvFrom.x);
    float rangeV = std::max(0.02f, uvTo.y - uvFrom.y);
    float w = std::min(subUV, rangeU);
    float h = std::min(subUV, rangeV);
    outLayer = static_cast<float>(texLayer);
    outRect = glm::vec4(uvFrom.x + randFloat(rng, 0.0f, rangeU - w), uvFrom.y + randFloat(rng, 0.0f, rangeV - h), w, h);
    outShade = FACE_SHADE[usedFace] * randFloat(rng, 0.88f, 1.0f);
    return true;
}

static const std::string* blockEventParticle(const BlockDB::BlockInfo& info, const std::string& event) {
    if (event == "break") return &info.particles.breakParticle;
    if (event == "step") return &info.particles.stepParticle;
    if (event == "landing") return &info.particles.landingParticle;
    if (event == "splash") return &info.particles.splashParticle;
    if (event == "swim") return &info.particles.swimParticle;
    return nullptr;
}

struct ParticleSystem::SpawnContext {
    glm::dvec3 pos = glm::dvec3(0.0);
    uint16_t blockType = 0;
    glm::vec2 light = glm::vec2(15.0f, 0.0f);
    glm::vec3 inheritVel = glm::vec3(0.0f), boxMin = glm::vec3(0.0f), boxMax = glm::vec3(1.0f);
    int countOverride = 0;
    bool ambient = false;
};

struct ParticleSystem::ChunkCache {
    struct Cell {
        Chunk* chunk = nullptr;
        int lx = 0, lz = 0;
        uint16_t type = 0;
    };

    int centerX = 0, centerZ = 0;
    Chunk* grid[CACHE_DIM][CACHE_DIM] = {nullptr};

    void build(World* world, const glm::dvec3& center) {
        centerX = worldToChunkCoord(static_cast<int>(std::floor(center.x)), Chunk::chunkWidth);
        centerZ = worldToChunkCoord(static_cast<int>(std::floor(center.z)), Chunk::chunkDepth);
        if (!world) return;
        std::shared_lock<std::shared_mutex> lock(world->chunksMutex);
        for (int dx = -CACHE_RADIUS; dx <= CACHE_RADIUS; ++dx) {
            for (int dz = -CACHE_RADIUS; dz <= CACHE_RADIUS; ++dz) {
                auto it = world->chunks.find(std::make_pair(centerX + dx, centerZ + dz));
                if (it != world->chunks.end()) grid[dx + CACHE_RADIUS][dz + CACHE_RADIUS] = it->second;
            }
        }
    }

    Cell cell(int bx, int by, int bz) const {
        if (by < 0 || by >= Chunk::chunkHeight) return Cell();
        int cx = worldToChunkCoord(bx, Chunk::chunkWidth), cz = worldToChunkCoord(bz, Chunk::chunkDepth);
        int gx = cx - centerX + CACHE_RADIUS, gz = cz - centerZ + CACHE_RADIUS;
        if (gx < 0 || gx >= CACHE_DIM || gz < 0 || gz >= CACHE_DIM) return Cell();
        Chunk* chunk = grid[gx][gz];
        if (!chunk) return Cell();
        int lx = bx - cx * Chunk::chunkWidth, lz = bz - cz * Chunk::chunkDepth;
        return {chunk, lx, lz, chunk->blocks[lx][by][lz].type};
    }

    bool solidAt(double wx, double wy, double wz, double* topY = nullptr) const {
        int bx = static_cast<int>(std::floor(wx)), by = static_cast<int>(std::floor(wy)), bz = static_cast<int>(std::floor(wz));
        uint16_t blockType = cell(bx, by, bz).type;
        if (blockType == 0) return false;
        const BlockDB::BlockInfo* info = BlockDB::getBlockInfo(blockType);
        if (!info || info->modelName == "cube") {
            if (topY) *topY = 1.0;
            return true;
        }
        if (info->liquid) return false;
        const Model* model = ModelDB::getModel(info->modelName);
        if (!model) return false;

        double fx = wx - bx, fy = wy - by, fz = wz - bz;
        auto inBox = [&](const glm::vec3& min, const glm::vec3& max) {
            if (fx < min.x || fx > max.x || fy < min.y || fy > max.y || fz < min.z || fz > max.z) return false;
            if (topY) *topY = max.y;
            return true;
        };
        for (const auto& cuboid : model->cuboids) {
            if (!cuboid.collisions.enabled) continue;
            if (cuboid.collisions.box.empty() && inBox(cuboid.from, cuboid.to)) return true;
            for (const auto& box : cuboid.collisions.box) {
                if (inBox(box.from, box.to)) return true;
            }
        }
        return false;
    }
};

ParticleSystem::ParticleSystem() { particles.reserve(MAX_PARTICLES); }
void ParticleSystem::clear() { particles.clear(); }

void ParticleSystem::loadDefinitions(const std::string& path) {
    clear();
    definitions.clear();
    std::ifstream in(path);
    if (!in.is_open()) {
        LOG_ERROR("ParticleSystem: Failed to open ", path);
        return;
    }
    try {
        json root = json::parse(in);
        cfg = readSettings(root.value("settings", json::object()));
        const json& all = root.at("particles");
        for (auto it = all.begin(); it != all.end(); ++it) {
            const json& obj = it.value();
            ParticleEntry entry;
            entry.levels[0].enabled = false;
            ParticleDef base;
            bool baseHasEndColor = obj.contains("endColor");
            readDefFields(obj, base, !baseHasEndColor);
            for (int q = 1; q <= 3; ++q) entry.levels[q] = base;

            if (obj.contains("quality") && obj["quality"].is_object()) {
                const json& qual = obj["quality"];
                const char* keys[4] = {"0", "1", "2", "3"};
                for (int q = 1; q <= 3; ++q) {
                    if (!qual.contains(keys[q])) continue;
                    const json& qVal = qual[keys[q]];
                    if (qVal.is_null() || (qVal.is_boolean() && !qVal.get<bool>())) {
                        entry.levels[q].enabled = false;
                    } else if (qVal.is_string()) {
                        std::string s = qVal.get<std::string>();
                        if (s == "None" || s == "none" || s == "Off" || s == "off") {
                            entry.levels[q].enabled = false;
                        }
                    } else if (qVal.is_object()) {
                        readDefFields(qVal, entry.levels[q], !baseHasEndColor && !qVal.contains("endColor"));
                    }
                }
            }
            definitions[it.key()] = entry;
        }
        LOG_INFO("ParticleSystem: Loaded ", definitions.size(), " definitions from ", path);
    } catch (const std::exception& e) {
        LOG_ERROR("ParticleSystem: JSON error in ", path, ": ", e.what());
    }
}

const ParticleDef* ParticleSystem::getDefinition(const std::string& name, int setting) const {
    if (setting <= 0 || setting > 3) return nullptr;
    auto it = definitions.find(name);
    if (it == definitions.end()) return nullptr;
    const ParticleDef& def = it->second.levels[setting];
    return def.enabled ? &def : nullptr;
}

const ParticleDef* ParticleSystem::getDefinition(const std::string& name) const {
    return getDefinition(name, std::clamp(getOptionInt("particles"), 0, 3));
}

void ParticleSystem::emit(const ParticleDef& def, const SpawnContext& ctx, bool rollChance) {
    if (!def.enabled) return;
    if (rollChance && def.chance < 1.0f && randFloat(rngState, 0.0f, 1.0f) >= def.chance) return;

    float countFloat = (ctx.countOverride > 0) ? static_cast<float>(ctx.countOverride) : randFloat(rngState, def.count.x, def.count.y);
    int count = static_cast<int>(countFloat + randFloat(rngState, 0.0f, 1.0f));
    for (int i = 0; i < count; ++i) spawnOne(def, ctx);
}

void ParticleSystem::spawnOne(const ParticleDef& def, const SpawnContext& ctx) {
    float layer = static_cast<float>(def.textureLayer);
    glm::vec4 rect(0.0f, 0.0f, 1.0f, 1.0f);
    float shade = 1.0f;
    if (def.blockTexture && ctx.blockType != 0) {
        if (!sampleBlockTexture(ctx.blockType, def.face, def.subUV, rngState, layer, rect, shade)) return;
    }

    glm::dvec3 pos = ctx.pos;
    glm::vec3 outward(0.0f);
    if (def.shape == ParticleDef::Shape::Block) {
        glm::vec3 local = glm::mix(ctx.boxMin, ctx.boxMax, randVec3(rngState, glm::vec3(0.0f), glm::vec3(1.0f)));
        glm::vec3 fromCenter = local - (ctx.boxMin + ctx.boxMax) * 0.5f;
        float len = glm::length(fromCenter);
        outward = (len > 0.001f) ? (fromCenter / len) : glm::vec3(0.0f, 1.0f, 0.0f);
        pos += glm::dvec3(local);
    } else if (def.outwardSpeed.x != 0.0f || def.outwardSpeed.y != 0.0f) {
        float angle = randFloat(rngState, 0.0f, TAU);
        outward = glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
    }
    pos += glm::dvec3(def.offset + randVec3(rngState, -def.spread, def.spread));

    glm::vec3 vel = randVec3(rngState, def.velMin, def.velMax);
    vel += outward * randFloat(rngState, def.outwardSpeed.x, def.outwardSpeed.y) + ctx.inheritVel * def.inheritVelocity;

    Particle p;
    p.pos = pos;
    p.vel = vel;
    p.tint = glm::vec4(shade, shade, shade, 1.0f);
    p.texRect = rect;
    p.layer = layer;
    p.def = &def;
    p.size = randFloat(rngState, def.size.x, def.size.y);
    p.maxAge = randFloat(rngState, def.lifetime.x, def.lifetime.y);
    p.phase = randFloat(rngState, 0.0f, TAU);
    p.light = def.emissive ? glm::vec2(0.0f, 15.0f) : ctx.light;

    if (ctx.ambient && particles.size() >= cfg.ambient.softCap) return;
    if (particles.size() < MAX_PARTICLES) {
        particles.push_back(p);
    } else {
        particles[fastRand(rngState) % MAX_PARTICLES] = p;
    }
}

void ParticleSystem::spawn(World* world, const std::string& name, const glm::dvec3& pos, const ParticleSpawnParams& params) {
    const BlockDB::BlockInfo* info = params.blockType ? BlockDB::getBlockInfo(params.blockType) : nullptr;
    const std::string* particleName = &name;
    if (info) {
        const std::string* mapped = blockEventParticle(*info, name);
        if (mapped) particleName = mapped;
    }
    const ParticleDef* def = getDefinition(*particleName);
    if (!def || (def->blockTexture && params.blockType == 0)) return;

    SpawnContext ctx;
    ctx.pos = pos;
    ctx.blockType = params.blockType;
    ctx.inheritVel = params.velocity;
    ctx.countOverride = params.count;

    uint8_t emission = info ? info->lightEmission : 0;
    if (def->shape == ParticleDef::Shape::Block) {
        std::vector<std::pair<glm::vec3, glm::vec3>> boxes;
        if (info && ModelDB::getHitBoxes(info->modelName, boxes) && !boxes.empty()) {
            ctx.boxMin = boxes[0].first;
            ctx.boxMax = boxes[0].second;
            for (const auto& box : boxes) {
                ctx.boxMin = glm::min(ctx.boxMin, box.first);
                ctx.boxMax = glm::max(ctx.boxMax, box.second);
            }
        }
        static const glm::dvec3 neighbors[6] = {
            glm::dvec3(1, 0, 0), glm::dvec3(-1, 0, 0), glm::dvec3(0, 1, 0),
            glm::dvec3(0, -1, 0), glm::dvec3(0, 0, 1), glm::dvec3(0, 0, -1)
        };
        glm::dvec3 center = pos + 0.5;
        ctx.light = sampleLightWorld(world, center, emission);
        for (int i = 0; i < 6; ++i) ctx.light = glm::max(ctx.light, sampleLightWorld(world, center + neighbors[i], 0));
    } else {
        ctx.light = sampleLightWorld(world, pos + glm::dvec3(0.0, 0.2, 0.0), emission);
    }
    emit(*def, ctx);
}

void ParticleSystem::spawnAmbient(const ChunkCache& cache, const glm::dvec3& cameraPos, float deltaTime, int setting) {
    const auto& ambient = cfg.ambient;
    if (particles.size() >= ambient.softCap) return;

    int samples = std::clamp(static_cast<int>(deltaTime * ambient.samplesPerSecond), 1, ambient.maxSamples);
    int baseX = static_cast<int>(std::floor(cameraPos.x));
    int baseY = static_cast<int>(std::floor(cameraPos.y));
    int baseZ = static_cast<int>(std::floor(cameraPos.z));

    for (int s = 0; s < samples; ++s) {
        bool nearSample = randFloat(rngState, 0.0f, 1.0f) < ambient.nearChance;
        float rMin = nearSample ? 0.0f : ambient.farRadius.x;
        float rMax = nearSample ? ambient.nearRadius : ambient.farRadius.y;
        float radius = std::sqrt(randFloat(rngState, rMin * rMin, rMax * rMax));
        float angle = randFloat(rngState, 0.0f, TAU);
        int bx = baseX + static_cast<int>(std::round(std::cos(angle) * radius));
        int bz = baseZ + static_cast<int>(std::round(std::sin(angle) * radius));
        int by = baseY + static_cast<int>(fastRand(rngState) % (2 * ambient.verticalRange + 1)) - ambient.verticalRange;

        ChunkCache::Cell cell = cache.cell(bx, by, bz);
        if (cell.type == 0) continue;
        const BlockDB::BlockInfo* info = BlockDB::getBlockInfo(cell.type);
        if (!info) continue;

        for (const std::string& name : info->particles.ambientParticles) {
            const ParticleDef* def = getDefinition(name, setting);
            if (!def) continue;
            if (def->chance < 1.0f && randFloat(rngState, 0.0f, 1.0f) > def->chance) continue;

            SpawnContext ctx;
            ctx.pos = glm::dvec3(bx + 0.5, by + 0.5, bz + 0.5);
            ctx.blockType = cell.type;
            ctx.ambient = true;

            if (def->require == ParticleDef::Require::AirAbove) {
                if (by + 1 >= Chunk::chunkHeight || cache.cell(bx, by + 1, bz).type != 0) continue;
            } else if (def->require == ParticleDef::Require::AirBelow) {
                uint16_t below = cache.cell(bx, by - 1, bz).type;
                if (below != 0) {
                    const BlockDB::BlockInfo* belowInfo = BlockDB::getBlockInfo(below);
                    if (!belowInfo || belowInfo->liquid || by < 2 || cache.cell(bx, by - 2, bz).type != 0) continue;
                    ctx.pos.y -= 1.0;
                }
            }
            ctx.light = lightAt(cell.chunk, cell.lx, by, cell.lz, 0);
            emit(*def, ctx, false);
        }
    }
}

bool ParticleSystem::updateParticle(Particle& p, float dt, const glm::dvec3& cameraPos, const ChunkCache& cache) const {
    const ParticleDef& def = *p.def;
    p.age += dt;
    glm::dvec3 toCam = p.pos - cameraPos;
    if (p.age >= p.maxAge || glm::dot(toCam, toCam) > cfg.maxDistance * cfg.maxDistance) return false;

    if (def.sway > 0.0f) {
        p.vel.x += std::sin(p.phase + p.age * 3.8f) * def.sway * dt;
        p.vel.z += std::cos(p.phase * 1.3f + p.age * 3.1f) * def.sway * dt;
    }
    p.vel.y += def.gravity * dt;
    float drag = std::exp(-def.drag * dt);
    p.vel.x *= drag;
    p.vel.z *= drag;
    if (def.gravity >= 0.0f || def.sway > 0.0f) p.vel.y *= drag;

    if (!def.collides) {
        p.pos += glm::dvec3(p.vel) * static_cast<double>(dt);
    } else {
        double top = 1.0;
        double nextY = p.pos.y + static_cast<double>(p.vel.y) * dt;
        double probeY = nextY + ((p.vel.y < 0.0f) ? -PARTICLE_RADIUS : PARTICLE_RADIUS);
        if (cache.solidAt(p.pos.x, probeY, p.pos.z, &top)) {
            if (p.vel.y < 0.0f) {
                p.pos.y = std::floor(probeY) + top + PARTICLE_RADIUS;
                p.vel.y = (p.vel.y < -SETTLE_SPEED) ? (-p.vel.y * def.bounce) : 0.0f;
                float friction = std::exp(-def.friction * dt);
                p.vel.x *= friction;
                p.vel.z *= friction;
            } else {
                p.vel.y = -p.vel.y * def.bounce;
            }
        } else {
            p.pos.y = nextY;
        }

        for (int axis = 0; axis <= 2; axis += 2) {
            double next = p.pos[axis] + static_cast<double>(p.vel[axis]) * dt;
            glm::dvec3 probe = p.pos;
            probe[axis] = next + ((p.vel[axis] >= 0.0f) ? PARTICLE_RADIUS : -PARTICLE_RADIUS);
            if (cache.solidAt(probe.x, probe.y, probe.z)) {
                p.vel[axis] = -p.vel[axis] * def.bounce;
            } else {
                p.pos[axis] = next;
            }
        }
    }

    if (!def.emissive) {
        int by = static_cast<int>(std::floor(p.pos.y));
        if (by >= Chunk::chunkHeight) {
            p.light = glm::vec2(15.0f, 0.0f);
        } else if (by >= 0) {
            ChunkCache::Cell cell = cache.cell(static_cast<int>(std::floor(p.pos.x)), by, static_cast<int>(std::floor(p.pos.z)));
            if (cell.chunk) p.light = lightAt(cell.chunk, cell.lx, by, cell.lz, 0);
        }
    }
    return true;
}

void ParticleSystem::update(float deltaTime, World* world, const glm::dvec3& cameraPos) {
    int setting = std::clamp(getOptionInt("particles"), 0, 3);
    if (setting == 0) {
        particles.clear();
        return;
    }
    float dt = std::min(deltaTime, 0.05f);

    ChunkCache cache;
    cache.build(world, cameraPos);
    spawnAmbient(cache, cameraPos, dt, setting);

    for (size_t i = 0; i < particles.size();) {
        if (updateParticle(particles[i], dt, cameraPos, cache)) {
            ++i;
        } else {
            particles[i] = particles.back();
            particles.pop_back();
        }
    }
}

void ParticleSystem::getRenderInstances(const glm::dvec3& cameraPos, std::vector<ParticleInstance>& instances) const {
    instances.clear();
    for (const Particle& p : particles) {
        const ParticleDef& def = *p.def;
        float t = std::clamp(p.age / p.maxAge, 0.0f, 1.0f);
        float size = glm::mix(p.size, p.size * def.endSizeScale, t);
        instances.push_back({glm::vec3(p.pos - cameraPos), size, p.texRect, p.layer, glm::mix(def.color, def.endColor, t) * p.tint, p.light});
    }
}
