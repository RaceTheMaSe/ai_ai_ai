#version 330 core
layout (location = 0) in vec2 aNdc;
layout (location = 1) in vec4 aColor;
out vec4 vColor;
void main() {
    gl_Position = vec4(aNdc, 0.0, 1.0);
    vColor = aColor;
}
