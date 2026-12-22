#version 330 core

in vec3 TexCoord;
in vec4 Color;
in vec2 Light;
in vec3 WorldPos;

out vec4 FragColor;

uniform sampler2DArray atlas;
uniform bool fogEnabled;
uniform float fogDensity;
uniform float fogStartDistance;
uniform vec3 fogColor;
uniform bool lightingEnabled;
uniform float sunIntensity;
uniform float minBrightness;

vec3 applyFog(vec3 color) {
    if (!fogEnabled) return color;
    float adjustedDistance = max(0.0, length(WorldPos) - fogStartDistance);
    return mix(fogColor, color, exp(-fogDensity * adjustedDistance));
}

void main() {
    vec4 baseColor = texture(atlas, TexCoord) * Color;
    if (baseColor.a < 0.15)
        discard;

    vec3 light = vec3(1.0);
    if (lightingEnabled) {
        float skyFactor = pow(max(clamp(Light.x / 15.0, 0.0, 1.0), minBrightness), 1.4);
        float blockFactor = pow(clamp(Light.y / 15.0, 0.0, 1.0), 1.4);
        float sunInt = (sunIntensity > 0.0) ? sunIntensity : 1.0;
        vec3 totalLight = max(vec3(skyFactor * sunInt), vec3(1.05, 0.85, 0.60) * blockFactor);
        light = max(vec3(minBrightness), totalLight);
    }

    vec3 finalColor = applyFog(baseColor.rgb * light);
    float d = (fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5) / 255.0;
    FragColor = vec4(finalColor + d, baseColor.a);
}
