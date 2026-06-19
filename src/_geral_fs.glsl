#version 330 core

in vec2 TexCoord;
out vec4 FragColor;

uniform sampler2D tex0;
uniform vec4 uTint;

void main() {
    vec4 c = texture(tex0, TexCoord);
    if (c.a < 0.05) discard;
    FragColor = c * uTint;
}
