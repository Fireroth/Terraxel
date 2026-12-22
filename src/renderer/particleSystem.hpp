#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <glm/glm.hpp>

class World;

struct ParticleSettings {
    double maxDistance = 64.0;

    struct Ambient {
        float samplesPerSecond = 28000.0f;
        int maxSamples = 950;
        size_t softCap = 8192;
        float nearRadius = 12.0f;
        glm::vec2 farRadius = glm::vec2(12.0f, 24.0f);
        float nearChance = 0.7f;
        int verticalRange = 12;
    } ambient;
};

struct ParticleDef {
    enum class Shape { Point, Block };
    enum class Require { None, AirAbove, AirBelow };

    glm::vec2 texture = glm::vec2(0.0f);
    bool blockTexture = false;
    float subUV = 1.0f;
    int face = -1;

    glm::vec4 color = glm::vec4(1.0f);
    glm::vec4 endColor = glm::vec4(1.0f);

    glm::vec2 size = glm::vec2(0.10f, 0.14f);
    float endSizeScale = 1.0f;
    glm::vec2 lifetime = glm::vec2(0.4f, 0.8f);
    bool emissive = false;

    glm::vec2 count = glm::vec2(1.0f);
    float chance = 1.0f;
    bool enabled = true;

    Shape shape = Shape::Point;
    glm::vec3 offset = glm::vec3(0.0f), spread = glm::vec3(0.0f);
    glm::vec3 velMin = glm::vec3(0.0f), velMax = glm::vec3(0.0f);
    glm::vec2 outwardSpeed = glm::vec2(0.0f);
    float inheritVelocity = 0.0f;

    float gravity = -20.0f, drag = 1.5f, bounce = 0.0f, friction = 12.0f, sway = 0.0f;
    bool collides = false;
    Require require = Require::None;
};

struct ParticleSpawnParams {
    uint16_t blockType = 0;
    glm::vec3 velocity = glm::vec3(0.0f);
    int count = 0;
};

class ParticleSystem {
public:
    static constexpr size_t MAX_PARTICLES = 16384;

    struct ParticleInstance {
        glm::vec3 relPos;
        float size;
        glm::vec4 texRect;
        float layer;
        glm::vec4 color;
        glm::vec2 light;
    };

    ParticleSystem();

    void clear();
    void loadDefinitions(const std::string& path = "assets/particles.json");
    const ParticleDef* getDefinition(const std::string& name) const;
    void update(float deltaTime, World* world, const glm::dvec3& cameraPos);
    void getRenderInstances(const glm::dvec3& cameraPos, std::vector<ParticleInstance>& instances) const;
    void spawn(World* world, const std::string& name, const glm::dvec3& pos, const ParticleSpawnParams& params = ParticleSpawnParams());
    size_t getActiveCount() const { return particles.size(); }

private:
    struct Particle {
        glm::dvec3 pos = glm::dvec3(0.0);
        glm::vec3 vel = glm::vec3(0.0f);
        glm::vec4 tint = glm::vec4(1.0f);
        glm::vec4 texRect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
        glm::vec2 light = glm::vec2(0.0f);
        const ParticleDef* def = nullptr;
        float layer = 0.0f, size = 0.1f, age = 0.0f, maxAge = 1.0f, phase = 0.0f;
    };

    struct ParticleEntry {
        ParticleDef levels[4];
    };

    struct SpawnContext;
    struct ChunkCache;

    ParticleSettings cfg;
    std::unordered_map<std::string, ParticleEntry> definitions;
    std::vector<Particle> particles;
    uint32_t rngState = 0x9E3779B9u;

    const ParticleDef* getDefinition(const std::string& name, int setting) const;
    void emit(const ParticleDef& def, const SpawnContext& ctx, bool rollChance = true);
    void spawnOne(const ParticleDef& def, const SpawnContext& ctx);
    void spawnAmbient(const ChunkCache& cache, const glm::dvec3& cameraPos, float deltaTime, int setting);
    bool updateParticle(Particle& p, float dt, const glm::dvec3& cameraPos, const ChunkCache& cache) const;
};
