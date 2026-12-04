#version 460 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;
layout (location = 2) in vec3 aNormal;
layout (location = 3) in vec3 aTangent;
layout (location = 4) in vec3 aBitangent;

out VS_OUT {
    vec3 FragPos;
    vec2 TexCoords;
    mat3 TBN;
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

    mat3 normalMatrix = mat3(view) * mat3(transpose(inverse(model)));
    vec3 T = normalize(normalMatrix * aTangent);
    vec3 N = normalize(normalMatrix * aNormal);
    T = normalize(T - dot(T, N) * N);
    vec3 B = cross(T, N);
    mat3 TBN = mat3(T, B, N);
    vs_out.TBN = TBN;

    gl_Position = projection * viewPos;
}

