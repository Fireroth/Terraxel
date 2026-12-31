#version 330 core
in vec3 vTexCoord;
in float vFaceID;

uniform sampler2DArray atlas;

float faceShade() {
    int face = int(vFaceID + 0.5);
    if (face >= 6) return 1.0;
    if (face == 4) return 1.0;
    if (face == 1) return 0.90;
    if (face == 2) return 0.75;
    return 0.85;
}

out vec4 FragColor;
void main() {
    vec4 color = texture(atlas, vTexCoord);
    if (color.a < 0.1) discard;
    FragColor = vec4(color.rgb * faceShade(), color.a);
}