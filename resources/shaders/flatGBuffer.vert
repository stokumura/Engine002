#version 460 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;
layout (location = 2) in vec3 aNormal;

out VS_OUT {
    vec3 FragPos;
    vec2 TexCoords;
    vec3 Normal;
} vs_out;

layout(std140) uniform CameraData {
    mat4 view;
    mat4 projection;
    vec3 viewPosition;
};

uniform mat4 model;

void main() {
    vs_out.TexCoords = aTexCoords;
    vec4 viewPos = view * model * vec4(aPos, 1.0);
    vs_out.FragPos = viewPos.xyz;
    vs_out.Normal = mat3(view) * mat3(transpose(inverse(model))) * aNormal;
    gl_Position = projection * viewPos;
}

