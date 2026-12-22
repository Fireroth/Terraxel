#version 330 core

layout (location = 0) in vec2 aQuadPos;
layout (location = 1) in vec3 aRelPos;
layout (location = 2) in float aSize;
layout (location = 3) in vec4 aTexRect;
layout (location = 4) in float aLayer;
layout (location = 5) in vec4 aColor;
layout (location = 6) in vec2 aLight;

out vec2 LocalUV;
out vec3 TexCoord;
out float Layer;
out vec4 Color;
out vec2 Light;
out vec3 WorldPos;

uniform mat4 view;
uniform mat4 projection;

void main() {
    vec3 camRight = vec3(view[0][0], view[1][0], view[2][0]);
    vec3 camUp = vec3(view[0][1], view[1][1], view[2][1]);

    vec3 worldRelPos = aRelPos + (camRight * aQuadPos.x + camUp * aQuadPos.y) * aSize;
    gl_Position = projection * view * vec4(worldRelPos, 1.0);

    vec2 unitUV = aQuadPos + vec2(0.5);
    LocalUV = unitUV;
    TexCoord = vec3(aTexRect.xy + unitUV * aTexRect.zw, max(aLayer, 0.0));
    Layer = aLayer;
    Color = aColor;
    Light = aLight;
    WorldPos = worldRelPos;
}

