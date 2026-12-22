#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_image.h>
#include <glm/gtc/type_ptr.hpp>
#include <vector>
#include "renderer.hpp"
#include "shader.hpp"
#include "../core/camera.hpp"
#include "../core/options.hpp"
#include "../core/input.hpp"
#include "imguiOverlay.hpp"
#include "../world/block_interaction.hpp"
#include "../core/logger.hpp"
#include "../world/blockDB.hpp"
#include "../world/modelDB.hpp"
#include "../core/window.hpp"
#include "../core/saveManager.hpp"


Renderer::Renderer() = default;

Renderer::~Renderer() {
    LOG_INFO("Renderer: Cleaning up...");
    glDeleteTextures(1, &textureAtlas);
    glDeleteTextures(1, &uiAtlas);
    glDeleteTextures(1, &textureAtlas2D);
    glDeleteProgram(shaderProgram);
    glDeleteProgram(translucentShaderProgram);

    glDeleteVertexArrays(1, &crosshairVAO);
    glDeleteBuffers(1, &crosshairVBO);
    glDeleteProgram(crosshairShaderProgram);

    glDeleteVertexArrays(1, &borderVAO);
    glDeleteBuffers(1, &borderVBO);
    glDeleteBuffers(1, &borderEBO);
    glDeleteVertexArrays(1, &particleVAO);
    glDeleteBuffers(1, &particleQuadVBO);
    glDeleteBuffers(1, &particleQuadEBO);
    glDeleteBuffers(1, &particleInstanceVBO);
    glDeleteProgram(particleShaderProgram);

    glDeleteProgram(borderShaderProgram);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &fboColorTex);
    glDeleteTextures(1, &fboDepthTex);
    glDeleteVertexArrays(1, &quadVAO);
    glDeleteBuffers(1, &quadVBO);
    glDeleteProgram(postProcessShaderProgram);
    glDeleteProgram(skyShaderProgram);
    sky.cleanup();
}

void Renderer::init() {
    LOG_INFO("Renderer: Initializing...");
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(2.0f);

    LOG_INFO("Renderer: Loading and compiling shaders");
    std::string vertexSource = loadShaderSource("assets/shaders/vertex.glsl");
    std::string fragmentSource = loadShaderSource("assets/shaders/fragment.glsl");
    shaderProgram = createShaderProgram(vertexSource.c_str(), fragmentSource.c_str());

    std::string translucentVertexSource = loadShaderSource("assets/shaders/translucent_vertex.glsl");
    std::string translucentFragmentSource = loadShaderSource("assets/shaders/translucent_fragment.glsl");
    translucentShaderProgram = createShaderProgram(translucentVertexSource.c_str(), translucentFragmentSource.c_str());
    
    std::string crosshairVertexSource = loadShaderSource("assets/shaders/crosshair_vertex.glsl");
    std::string crosshairFragmentSource = loadShaderSource("assets/shaders/crosshair_fragment.glsl");
    crosshairShaderProgram = createShaderProgram(crosshairVertexSource.c_str(), crosshairFragmentSource.c_str());

    std::string borderVertexSource = loadShaderSource("assets/shaders/border_vertex.glsl");
    std::string borderFragmentSource = loadShaderSource("assets/shaders/border_fragment.glsl");
    borderShaderProgram = createShaderProgram(borderVertexSource.c_str(), borderFragmentSource.c_str());

    std::string postProcessVertexSource = loadShaderSource("assets/shaders/postprocess_vertex.glsl");
    std::string postProcessFragmentSource = loadShaderSource("assets/shaders/postprocess_fragment.glsl");
    postProcessShaderProgram = createShaderProgram(postProcessVertexSource.c_str(), postProcessFragmentSource.c_str());

    std::string skyVertexSource = loadShaderSource("assets/shaders/sky_vertex.glsl");
    std::string skyFragmentSource = loadShaderSource("assets/shaders/sky_fragment.glsl");
    skyShaderProgram = createShaderProgram(skyVertexSource.c_str(), skyFragmentSource.c_str());

    std::string particleVertexSource = loadShaderSource("assets/shaders/particle_vertex.glsl");
    std::string particleFragmentSource = loadShaderSource("assets/shaders/particle_fragment.glsl");
    particleShaderProgram = createShaderProgram(particleVertexSource.c_str(), particleFragmentSource.c_str());

    uCrosshairAspectLoc = glGetUniformLocation(crosshairShaderProgram, "aspectRatio");

    uTranslucentModelLoc = glGetUniformLocation(translucentShaderProgram, "model");
    uTranslucentViewLoc = glGetUniformLocation(translucentShaderProgram, "view");
    uTranslucentProjLoc = glGetUniformLocation(translucentShaderProgram, "projection");
    uTranslucentAtlasLoc = glGetUniformLocation(translucentShaderProgram, "atlas");
    uTranslucentTimeLoc = glGetUniformLocation(translucentShaderProgram, "time");

    uBorderModelLoc = glGetUniformLocation(borderShaderProgram, "model");
    uBorderViewLoc = glGetUniformLocation(borderShaderProgram, "view");
    uBorderProjLoc = glGetUniformLocation(borderShaderProgram, "projection");

    uModelLoc = glGetUniformLocation(shaderProgram, "model");
    uViewLoc = glGetUniformLocation(shaderProgram, "view");
    uProjLoc = glGetUniformLocation(shaderProgram, "projection");
    uAtlasLoc = glGetUniformLocation(shaderProgram, "atlas");

    uOpaqueFogEnabledLoc = glGetUniformLocation(shaderProgram, "fogEnabled");
    uOpaqueFogDensityLoc = glGetUniformLocation(shaderProgram, "fogDensity");
    uOpaqueFogStartLoc = glGetUniformLocation(shaderProgram, "fogStartDistance");
    uOpaqueFogColorLoc = glGetUniformLocation(shaderProgram, "fogColor");
    uOpaqueLightingEnabledLoc = glGetUniformLocation(shaderProgram, "lightingEnabled");
    uOpaqueSunIntensityLoc = glGetUniformLocation(shaderProgram, "sunIntensity");
    uOpaqueMinBrightnessLoc = glGetUniformLocation(shaderProgram, "minBrightness");

    uTranslucentFogEnabledLoc = glGetUniformLocation(translucentShaderProgram, "fogEnabled");
    uTranslucentFogDensityLoc = glGetUniformLocation(translucentShaderProgram, "fogDensity");
    uTranslucentFogStartLoc = glGetUniformLocation(translucentShaderProgram, "fogStartDistance");
    uTranslucentFogColorLoc = glGetUniformLocation(translucentShaderProgram, "fogColor");
    uTranslucentLightingEnabledLoc = glGetUniformLocation(translucentShaderProgram, "lightingEnabled");
    uTranslucentSunIntensityLoc = glGetUniformLocation(translucentShaderProgram, "sunIntensity");
    uTranslucentMinBrightnessLoc = glGetUniformLocation(translucentShaderProgram, "minBrightness");

    uPostProcessTextureLoc = glGetUniformLocation(postProcessShaderProgram, "screenTexture");
    uPostProcessEffectTypeLoc = glGetUniformLocation(postProcessShaderProgram, "effectType");
    uPostProcessTimeLoc = glGetUniformLocation(postProcessShaderProgram, "time");
    uPostProcessDepthTextureLoc = glGetUniformLocation(postProcessShaderProgram, "depthTexture");
    uPostProcessInvProjLoc = glGetUniformLocation(postProcessShaderProgram, "invProjection");
    uPostProcessFogEnabledLoc = glGetUniformLocation(postProcessShaderProgram, "fogEnabled");
    uPostProcessNormalFogStartLoc = glGetUniformLocation(postProcessShaderProgram, "normalFogStartDistance");
    uPostProcessVignetteEnabledLoc = glGetUniformLocation(postProcessShaderProgram, "vignetteEnabled");

    uSkyRenderModeLoc = glGetUniformLocation(skyShaderProgram, "renderMode");
    uSkyProjLoc = glGetUniformLocation(skyShaderProgram, "projection");
    uSkyViewLoc = glGetUniformLocation(skyShaderProgram, "view");
    uSkyInvProjLoc = glGetUniformLocation(skyShaderProgram, "invProjection");
    uSkyInvViewLoc = glGetUniformLocation(skyShaderProgram, "invView");
    uSkyCamPosLoc = glGetUniformLocation(skyShaderProgram, "cameraPos");
    uSkyColorLoc = glGetUniformLocation(skyShaderProgram, "skyColor");
    uSkyHorizonColorLoc = glGetUniformLocation(skyShaderProgram, "horizonColor");
    uSkyTimeOfDayLoc = glGetUniformLocation(skyShaderProgram, "timeOfDay");
    uSkyCloudNoiseTexLoc = glGetUniformLocation(skyShaderProgram, "cloudNoiseTexture");
    uSkyCloudColorLoc = glGetUniformLocation(skyShaderProgram, "cloudColor");
    uSkyCloudHeightLoc = glGetUniformLocation(skyShaderProgram, "cloudHeight");
    uSkyCloudOriginFracLoc = glGetUniformLocation(skyShaderProgram, "cloudOriginFrac");
    uSkyCloudBaseUVLoc = glGetUniformLocation(skyShaderProgram, "cloudBaseUV");
    uSkyCloudScaleLoc = glGetUniformLocation(skyShaderProgram, "cloudScale");
    uSkyCloudThresholdLoc = glGetUniformLocation(skyShaderProgram, "cloudThreshold");
    uSkyCloudPixelSizeLoc = glGetUniformLocation(skyShaderProgram, "cloudPixelSize");
    uSkyCloudThicknessLoc = glGetUniformLocation(skyShaderProgram, "cloudThickness");
    uSkyCloudOffsetLoc = glGetUniformLocation(skyShaderProgram, "cloudOffset");
    uSkyMaxCloudDistLoc = glGetUniformLocation(skyShaderProgram, "maxCloudDist");

    uParticleViewLoc = glGetUniformLocation(particleShaderProgram, "view");
    uParticleProjectionLoc = glGetUniformLocation(particleShaderProgram, "projection");
    uParticleAtlasLoc = glGetUniformLocation(particleShaderProgram, "atlas");
    uParticleFogEnabledLoc = glGetUniformLocation(particleShaderProgram, "fogEnabled");
    uParticleFogDensityLoc = glGetUniformLocation(particleShaderProgram, "fogDensity");
    uParticleFogStartLoc = glGetUniformLocation(particleShaderProgram, "fogStartDistance");
    uParticleFogColorLoc = glGetUniformLocation(particleShaderProgram, "fogColor");
    uParticleLightingEnabledLoc = glGetUniformLocation(particleShaderProgram, "lightingEnabled");
    uParticleSunIntensityLoc = glGetUniformLocation(particleShaderProgram, "sunIntensity");
    uParticleMinBrightnessLoc = glGetUniformLocation(particleShaderProgram, "minBrightness");

    LOG_INFO("Renderer: Loading texture assets");
    loadTextureAtlas("assets/textures/blocks.png");
    textureAtlas2D = loadTexture2D("assets/textures/blocks.png");
    uiAtlas = loadTexture2D("assets/textures/ui.png", true);

    LOG_INFO("Renderer: Finishing initialization");
    initCrosshair();
    initBorderMesh();
    initPostProcessQuad();
    initParticleRenderer();

    sky.init(SaveManager::getActiveSeed());
    world.particles.loadDefinitions();

    currentFov = getOptionFloat("fov");

    lightingEnabled = (getOptionInt("enable_lighting") != 0);\

    fogEnabled = getOptionInt("fog");
    vignetteEnabled = getOptionInt("vignette");
    cloudsMode = getOptionInt("clouds");
    cloudRenderDistance = getOptionInt("cloud_render_distance");
    fogDensity = 0.30f;
    fogStartDistance = ((getOptionFloat("render_distance") + 1) * 16) - 20;
    fogColor = sky.fogColor;
    minBrightness = getOptionFloat("brightness");
}

void Renderer::initCrosshair() {
    float crosshairVertices[] = {
        -0.025f,  0.0f,
         0.025f,  0.0f,
         0.0f,  -0.025f,
         0.0f,   0.025f
    };

    glGenVertexArrays(1, &crosshairVAO);
    glGenBuffers(1, &crosshairVBO);

    glBindVertexArray(crosshairVAO);

    glBindBuffer(GL_ARRAY_BUFFER, crosshairVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(crosshairVertices), crosshairVertices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    glBindVertexArray(0);
}

void Renderer::initBorderMesh() {
    float borderVertices[] = {
        // Bottom
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
        // Top
        0.0f, 1.0f, 0.0f,
        1.0f, 1.0f, 0.0f,
        1.0f, 1.0f, 1.0f,
        0.0f, 1.0f, 1.0f
    };

    unsigned int borderIndices[] = {
        0, 1, 1, 2, 2, 3, 3, 0,
        4, 5, 5, 6, 6, 7, 7, 4,
        0, 4, 1, 5, 2, 6, 3, 7
    };

    glGenVertexArrays(1, &borderVAO);
    glGenBuffers(1, &borderVBO);
    glGenBuffers(1, &borderEBO);

    glBindVertexArray(borderVAO);

    glBindBuffer(GL_ARRAY_BUFFER, borderVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(borderVertices), borderVertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, borderEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(borderIndices), borderIndices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    glBindVertexArray(0);
}

void Renderer::initPostProcessQuad() {
    float quadVertices[] = {
        // positions   // texCoords
        -1.0f,  1.0f,  0.0f, 1.0f,
        -1.0f, -1.0f,  0.0f, 0.0f,
         1.0f, -1.0f,  1.0f, 0.0f,

        -1.0f,  1.0f,  0.0f, 1.0f,
         1.0f, -1.0f,  1.0f, 0.0f,
         1.0f,  1.0f,  1.0f, 1.0f
    };

    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);

    glBindVertexArray(quadVAO);

    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));

    glBindVertexArray(0);
}

void Renderer::initParticleRenderer() {
    const float vertices[] = {-0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f};
    const unsigned int indices[] = {0, 1, 2, 2, 3, 0};

    glGenVertexArrays(1, &particleVAO);
    glGenBuffers(1, &particleQuadVBO);
    glGenBuffers(1, &particleQuadEBO);
    glGenBuffers(1, &particleInstanceVBO);

    glBindVertexArray(particleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, particleQuadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, particleQuadEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glBindBuffer(GL_ARRAY_BUFFER, particleInstanceVBO);
    const GLsizei stride = static_cast<GLsizei>(sizeof(ParticleSystem::ParticleInstance));

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, relPos));
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, size));
    glVertexAttribDivisor(2, 1);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, texRect));
    glVertexAttribDivisor(3, 1);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, layer));
    glVertexAttribDivisor(4, 1);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, color));
    glVertexAttribDivisor(5, 1);
    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(ParticleSystem::ParticleInstance, light));
    glVertexAttribDivisor(6, 1);

    glBindVertexArray(0);
    particleInstances.reserve(ParticleSystem::MAX_PARTICLES);
}

void Renderer::renderParticles(const glm::mat4& view, const glm::mat4& projection, const glm::dvec3& cameraPos) {
    world.particles.getRenderInstances(cameraPos, particleInstances);
    if (particleInstances.empty()) return;

    glUseProgram(particleShaderProgram);
    glUniformMatrix4fv(uParticleViewLoc, 1, GL_FALSE, &view[0][0]);
    glUniformMatrix4fv(uParticleProjectionLoc, 1, GL_FALSE, &projection[0][0]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textureAtlas);
    glUniform1i(uParticleAtlasLoc, 0);
    glUniform1i(uParticleFogEnabledLoc, fogEnabled ? 1 : 0);
    glUniform1f(uParticleFogDensityLoc, fogDensity);
    glUniform1f(uParticleFogStartLoc, fogStartDistance);
    glUniform3fv(uParticleFogColorLoc, 1, &fogColor[0]);
    glUniform1i(uParticleLightingEnabledLoc, lightingEnabled ? 1 : 0);
    glUniform1f(uParticleSunIntensityLoc, sky.sunIntensity);
    glUniform1f(uParticleMinBrightnessLoc, minBrightness);

    glBindVertexArray(particleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, particleInstanceVBO);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(particleInstances.size() * sizeof(ParticleSystem::ParticleInstance)), particleInstances.data(), GL_STREAM_DRAW);

    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr, static_cast<GLsizei>(particleInstances.size()));
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);

    glBindVertexArray(0);
    glUseProgram(0);
}

void Renderer::renderWorld(const Camera& camera, float aspectRatio, float deltaTime, float currentFrame) {
    glEnable(GL_DEPTH_TEST);

    GLFWwindow* contextWindow = glfwGetCurrentContext();
    int width = 0, height = 0;
    if (contextWindow) {
        glfwGetFramebufferSize(contextWindow, &width, &height);
    }
    if (width <= 0) width = 1280;
    if (height <= 0) height = 720;
    updateFBO(width, height);

    // Check camera eye block for liquid effects
    uint16_t eyeBlock = camera.getEyeBlock(&world);
    int effectType = 0;
    const BlockDB::BlockInfo* eyeBlockInfo = BlockDB::getBlockInfo(eyeBlock);
    if (eyeBlockInfo && eyeBlockInfo->liquid) {
        effectType = eyeBlock;
    }

    if (dayCycleEnabled) {
        timeOfDay += sky.cycleSpeed * deltaTime;
        if (timeOfDay >= 24000.0f) timeOfDay -= 24000.0f;
    }
    sky.updateColors(timeOfDay);
    fogColor = sky.fogColor;

    fogStartDistance = ((getOptionFloat("render_distance") + 1) * 16) - 20;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, width, height);
    glPolygonMode(GL_FRONT_AND_BACK, getWireframeEnabled() ? GL_LINE : GL_FILL);
    glClearColor(fogColor.r, fogColor.g, fogColor.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    
    // Check if mipmap options changed
    int currentMipmapOption = getOptionInt("use_mipmaps");
    int currentMipmapLevels = getOptionInt("mipmap_levels");
    float currentLodBias = getOptionFloat("lod_bias");
    if (currentMipmapOption != lastMipmapOption || currentMipmapLevels != lastMipmapLevels || currentLodBias != lastLodBias) {
        lastMipmapOption = currentMipmapOption;
        lastMipmapLevels = currentMipmapLevels;
        lastLodBias = currentLodBias;
        reloadTextureAtlases();
    }
    
    int renderDist = getOptionInt("render_distance") + 1; // +1 to account for invisible "mesh helper" chunk
    world.updateChunksAroundPlayer(camera.getPositionDouble(), renderDist);

    GLFWwindow* window = getCurrentGLFWwindow();
    float baseFov = getOptionFloat("fov");
    
    bool sprintState = window && getSpeedMultiplier(window) > 2.0f;
    float sprintFov = baseFov + 10.0f;

    bool zoomState = window && getZoomState(window);
    float zoomFov = baseFov * 0.1f;

    float targetFov = baseFov;
    if (zoomState) {
        targetFov = zoomFov;
    } else if (sprintState) {
        targetFov = sprintFov;
    }

    float fovLerpSpeed = 20.0f;
    float lerpFactor = 1.0f - expf(-fovLerpSpeed * deltaTime);
    currentFov = currentFov + (targetFov - currentFov) * lerpFactor;

    glm::mat4 view = camera.getViewMatrix();
    glm::mat4 projection = glm::perspective(glm::radians(currentFov), aspectRatio, 0.1f, 5000.0f);
    
    Frustum frustum = World::extractFrustumPlanes(projection * view);

    glm::vec3 camPos = camera.getPosition();

    auto uploadEnvironmentUniforms = [&](GLint fogEnLoc, GLint fogDensLoc, GLint fogStartLoc, GLint fogColLoc, GLint lightEnLoc, GLint sunIntLoc = -1, GLint minBrightLoc = -1) {
        if (fogEnLoc != -1) glUniform1i(fogEnLoc, fogEnabled ? 1 : 0);
        if (fogDensLoc != -1) glUniform1f(fogDensLoc, fogDensity);
        if (fogStartLoc != -1) glUniform1f(fogStartLoc, fogStartDistance);
        if (fogColLoc != -1) glUniform3fv(fogColLoc, 1, &fogColor[0]);
        if (lightEnLoc != -1) glUniform1i(lightEnLoc, lightingEnabled ? 1 : 0);
        if (sunIntLoc != -1) glUniform1f(sunIntLoc, sky.sunIntensity);
        if (minBrightLoc != -1) glUniform1f(minBrightLoc, minBrightness);
    };

    // -------------------------------- Render Sky Background --------------------------------
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(skyShaderProgram);
    glUniform1i(uSkyRenderModeLoc, 0);

    glm::mat4 invProj = glm::inverse(projection);
    glm::mat4 invView = glm::inverse(view);
    glUniformMatrix4fv(uSkyInvProjLoc, 1, GL_FALSE, glm::value_ptr(invProj));
    glUniformMatrix4fv(uSkyInvViewLoc, 1, GL_FALSE, glm::value_ptr(invView));
    glUniform3fv(uSkyColorLoc, 1, glm::value_ptr(sky.skyColor));
    glUniform3fv(uSkyHorizonColorLoc, 1, glm::value_ptr(sky.horizonColor));
    glUniform1f(uSkyTimeOfDayLoc, timeOfDay);

    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);

    // -------------------------------- Render main --------------------------------

    glUseProgram(shaderProgram);
    glEnable(GL_CULL_FACE);
    
    glUniformMatrix4fv(uViewLoc, 1, GL_FALSE, &view[0][0]);
    glUniformMatrix4fv(uProjLoc, 1, GL_FALSE, &projection[0][0]);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textureAtlas);
    glUniform1i(uAtlasLoc, 0);

    uploadEnvironmentUniforms(uOpaqueFogEnabledLoc, uOpaqueFogDensityLoc, uOpaqueFogStartLoc, uOpaqueFogColorLoc, uOpaqueLightingEnabledLoc, uOpaqueSunIntensityLoc, uOpaqueMinBrightnessLoc);

    world.render(camera, uModelLoc, frustum);

    // -------------------------------- Render cross --------------------------------

    glDisable(GL_CULL_FACE);
    world.renderCross(camera, uModelLoc, frustum);
    glEnable(GL_CULL_FACE);

    // -------------------------------- Render Clouds --------------------------------
    if (cloudsMode > 0) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        glUseProgram(skyShaderProgram);
        glUniform1i(uSkyRenderModeLoc, cloudsMode);
        glUniformMatrix4fv(uSkyProjLoc, 1, GL_FALSE, glm::value_ptr(projection));
        glUniformMatrix4fv(uSkyViewLoc, 1, GL_FALSE, glm::value_ptr(view));
        glUniform3fv(uSkyCamPosLoc, 1, glm::value_ptr(camPos));
        glUniform1f(uSkyCloudHeightLoc, sky.cloudHeight);
        glUniform3fv(uSkyCloudColorLoc, 1, glm::value_ptr(sky.cloudColor));

        sky.cloudRenderDistance = static_cast<float>(glm::clamp(cloudRenderDistance, 4, 96) * 16);
        glUniform1f(uSkyMaxCloudDistLoc, sky.cloudRenderDistance);

        const glm::dvec3 camPosD = camera.getPositionDouble();
        const double cloudTime = glfwGetTime();

        if (cloudsMode == 1) {
            // 2D
            glDisable(GL_CULL_FACE);
            glm::vec2 originFrac, baseUV;
            sky.compute2DCloudOrigin(camPosD, cloudTime, originFrac, baseUV);
            glUniform2fv(uSkyCloudOriginFracLoc, 1, glm::value_ptr(originFrac));
            glUniform2fv(uSkyCloudBaseUVLoc, 1, glm::value_ptr(baseUV));
            glUniform1f(uSkyCloudScaleLoc, sky.cloudScale);
            glUniform1f(uSkyCloudThresholdLoc, sky.cloudThreshold);
            glUniform1f(uSkyCloudPixelSizeLoc, sky.cloudPixelSize);

            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, sky.cloudTexture);
            glUniform1i(uSkyCloudNoiseTexLoc, 0);

            glBindVertexArray(sky.cloudVAO);
            glDrawArrays(GL_TRIANGLES, 0, sky.cloudVertexCount);
            glBindVertexArray(0);
        } else if (cloudsMode == 2) {
            // 3D
            sky.update3DMesh(camPosD, cloudTime);

            bool insideClouds = (camPos.y >= sky.cloudHeight && camPos.y <= sky.cloudHeight + sky.cloudThickness);
            if (insideClouds) {
                glDisable(GL_CULL_FACE);
            } else {
                glEnable(GL_CULL_FACE);
            }

            glUniform3fv(uSkyCloudOffsetLoc, 1, glm::value_ptr(sky.cloud3DOffset));

            glBindVertexArray(sky.cloud3DVAO);
            glDrawArrays(GL_TRIANGLES, 0, sky.cloud3DVertexCount);
            glBindVertexArray(0);
        }

        glDepthMask(GL_TRUE);
        glEnable(GL_CULL_FACE);
    }

    // -------------------------------- Render translucent & liquid --------------------------------
    glEnable(GL_BLEND);
    glEnable(GL_CULL_FACE);

    glUseProgram(translucentShaderProgram);

    glUniformMatrix4fv(uTranslucentViewLoc, 1, GL_FALSE, &view[0][0]);
    glUniformMatrix4fv(uTranslucentProjLoc, 1, GL_FALSE, &projection[0][0]);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textureAtlas);
    glUniform1i(uTranslucentAtlasLoc, 0);
    glUniform1f(uTranslucentTimeLoc, currentFrame);

    uploadEnvironmentUniforms(uTranslucentFogEnabledLoc, uTranslucentFogDensityLoc, uTranslucentFogStartLoc, uTranslucentFogColorLoc, uTranslucentLightingEnabledLoc, uTranslucentSunIntensityLoc, uTranslucentMinBrightnessLoc);

    world.renderTranslucent(camera, uTranslucentModelLoc, frustum);

    // -------------------------------- Update & Render Particles --------------------------------
    const glm::dvec3 cameraPosition = camera.getPositionDouble();
    world.particles.update(deltaTime, &world, cameraPosition);
    renderParticles(view, projection, cameraPosition);

    // -------------------- Render selected block border --------------------
    glEnable(GL_DEPTH_TEST);
    renderSelectedBlockBorder(camera, aspectRatio);

    glDisable(GL_BLEND);

    // -------------------- Render post-processed quad --------------------
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    glDisable(GL_DEPTH_TEST);
    glUseProgram(postProcessShaderProgram);
    glUniform1i(uPostProcessEffectTypeLoc, effectType);
    glUniform1f(uPostProcessTimeLoc, currentFrame);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, fboColorTex);
    glUniform1i(uPostProcessTextureLoc, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, fboDepthTex);
    glUniform1i(uPostProcessDepthTextureLoc, 1);

    if (uPostProcessInvProjLoc != -1) {
        glm::mat4 invProj = glm::inverse(projection);
        glUniformMatrix4fv(uPostProcessInvProjLoc, 1, GL_FALSE, glm::value_ptr(invProj));
    }
    if (uPostProcessFogEnabledLoc != -1) {
        glUniform1i(uPostProcessFogEnabledLoc, fogEnabled ? 1 : 0);
    }
    if (uPostProcessVignetteEnabledLoc != -1) {
        glUniform1i(uPostProcessVignetteEnabledLoc, vignetteEnabled ? 1 : 0);
    }
    if (uPostProcessNormalFogStartLoc != -1) {
        glUniform1f(uPostProcessNormalFogStartLoc, fogStartDistance);
    }

    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    glActiveTexture(GL_TEXTURE0);

    glEnable(GL_DEPTH_TEST);
}

void Renderer::renderCrosshair(float aspectRatio) {
    if (!hotbarOpen) return;
    glDisable(GL_DEPTH_TEST);
    glUseProgram(crosshairShaderProgram);
    
    if (uCrosshairAspectLoc != -1) {
        glUniform1f(uCrosshairAspectLoc, aspectRatio);
    }
    glBindVertexArray(crosshairVAO);
    glDrawArrays(GL_LINES, 0, 4);
    glBindVertexArray(0);
}


void Renderer::renderSelectedBlockBorder(const Camera& camera, float aspectRatio) {
    if (!hotbarOpen) return;
    RaycastResult hit = raycast(&world, camera.getPositionDouble(), camera.getFront(), 6.0f);
    if (!hit.hit || !hit.hitChunk) return;

    glm::ivec3 worldPos = glm::ivec3(
        hit.hitChunk->chunkX * Chunk::chunkWidth + hit.hitBlockPos.x,
        hit.hitBlockPos.y,
        hit.hitChunk->chunkZ * Chunk::chunkDepth + hit.hitBlockPos.z
    );

    uint16_t type = hit.hitChunk->blocks[hit.hitBlockPos.x][hit.hitBlockPos.y][hit.hitBlockPos.z].type;
    std::vector<std::pair<glm::vec3, glm::vec3>> boxes;
    const BlockDB::BlockInfo* blockInfo = BlockDB::getBlockInfo(type);
    if (blockInfo) {
        if (!ModelDB::getHitBoxes(blockInfo->modelName, boxes) || boxes.empty()) {
            boxes.clear();
            boxes.emplace_back(glm::vec3(0.0f), glm::vec3(1.0f));
        }
    } else {
        boxes.emplace_back(glm::vec3(0.0f), glm::vec3(1.0f));
    }

    glm::mat4 view = camera.getViewMatrix();
    glm::mat4 projection = glm::perspective(glm::radians(currentFov), aspectRatio, 0.1f, 5000.0f);

    glUseProgram(borderShaderProgram);
    glDisable(GL_CULL_FACE);
    glLineWidth(2.5f);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_LINE);
    glPolygonOffset(-1.0f, -1.0f);
    glBindVertexArray(borderVAO);

    glUniformMatrix4fv(uBorderViewLoc, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(uBorderProjLoc, 1, GL_FALSE, glm::value_ptr(projection));

    for (const auto& box : boxes) {
        glm::vec3 minBound = box.first;
        glm::vec3 maxBound = box.second;

        if (minBound.x > 0.0f) minBound.x -= 0.001f;
        if (minBound.y > 0.0f) minBound.y -= 0.001f;
        if (minBound.z > 0.0f) minBound.z -= 0.001f;
        if (maxBound.x < 1.0f) maxBound.x += 0.001f;
        if (maxBound.y < 1.0f) maxBound.y += 0.001f;
        if (maxBound.z < 1.0f) maxBound.z += 0.001f;

        glm::vec3 size = maxBound - minBound;
        glm::dvec3 finalPos = glm::dvec3(worldPos) + glm::dvec3(minBound) - camera.getPositionDouble();

        glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(finalPos));
        model = glm::scale(model, size);

        glUniformMatrix4fv(uBorderModelLoc, 1, GL_FALSE, glm::value_ptr(model));
        glDrawElements(GL_LINES, 24, GL_UNSIGNED_INT, 0);
    }

    glBindVertexArray(0);
    glDisable(GL_POLYGON_OFFSET_LINE);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glLineWidth(2.0f);
    glEnable(GL_CULL_FACE);
    glUseProgram(0);
}

void Renderer::updateFBO(int width, int height) {
    if (fboWidth == width && fboHeight == height && fbo != 0) {
        return;
    }

    fboWidth = width;
    fboHeight = height;

    if (fbo != 0) {
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &fboColorTex);
        glDeleteTextures(1, &fboDepthTex);
        fbo = 0;
        fboColorTex = 0;
        fboDepthTex = 0;
    }

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    glGenTextures(1, &fboColorTex);
    glBindTexture(GL_TEXTURE_2D, fboColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboColorTex, 0);

    glGenTextures(1, &fboDepthTex);
    glBindTexture(GL_TEXTURE_2D, fboDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, fboDepthTex, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        LOG_ERROR("Renderer::updateFBO: Framebuffer is not complete!");
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}



void Renderer::loadTextureAtlas(const std::string& path) {
    int width, height, channels;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!data) {
        LOG_ERROR("Renderer: Failed to load texture atlas: ", path);
        return;
    }

    int tile_w = width / 16;
    int tile_h = height / 16;
    int tileSize = tile_w * tile_h * 4;

    std::vector<unsigned char> tileData(tileSize);
    std::vector<unsigned char> copyScratch(tileSize);

    auto bleedTransparent = [&](unsigned char* pixels, int w, int h) {
        memcpy(copyScratch.data(), pixels, tileSize);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int i = (y * w + x) * 4;
                unsigned char a = copyScratch[i + 3];
                if (a == 0) {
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
                        // leave alpha at 0
                    }
                }
            }
        }
    };

    glGenTextures(1, &textureAtlas);
    glBindTexture(GL_TEXTURE_2D_ARRAY, textureAtlas);

    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, tile_w, tile_h, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    for (int row = 0; row < 16; ++row) {
        for (int col = 0; col < 16; ++col) {
            for (int y = 0; y < tile_h; ++y) {
                int srcY = row * tile_h + y;
                int srcX = col * tile_w;
                memcpy(&tileData[y * tile_w * 4], &data[(srcY * width + srcX) * 4], tile_w * 4);
            }
            bleedTransparent(tileData.data(), tile_w, tile_h);
            int layer = (15 - row) * 16 + col;
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, tile_w, tile_h, 1, GL_RGBA, GL_UNSIGNED_BYTE, tileData.data());
        }
    }

    int maxMipLevel = getOptionInt("mipmap_levels");
    float lodBias = getOptionFloat("lod_bias");
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, maxMipLevel);
    glTexParameterf(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_LOD_BIAS, lodBias);
    
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);

    int mipmapOption = getOptionInt("use_mipmaps");
    if (mipmapOption) {
        if (mipmapOption == 1) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST); // Nearest
        } else if (mipmapOption == 2) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST); // Bilinear
        } else if (mipmapOption == 3) {
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); // Trilinear
        }
    } else {
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    }
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    stbi_image_free(data);
}

GLuint Renderer::loadTexture2D(const std::string& path, bool generateMipmaps) {
    int width, height, channels;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!data) {
        LOG_ERROR("Renderer: Failed to load 2D texture: ", path);
        return 0;
    }

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    if (generateMipmaps) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    stbi_image_free(data);
    return tex;
}

void Renderer::reloadTextureAtlases() {
    if (textureAtlas != 0) {
        glDeleteTextures(1, &textureAtlas);
        textureAtlas = 0;
    }
    if (textureAtlas2D != 0) {
        glDeleteTextures(1, &textureAtlas2D);
        textureAtlas2D = 0;
    }

    loadTextureAtlas("assets/textures/blocks.png");
    textureAtlas2D = loadTexture2D("assets/textures/blocks.png");
    LOG_INFO("Renderer: Texture atlases reloaded");
}
