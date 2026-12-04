#version 460 core
layout (location = 0) out vec4 gPosition;
layout (location = 1) out vec3 gNormal;
layout (location = 2) out vec4 gAlbedoSpec;

in VS_OUT {
    vec3 FragPos;
    vec2 TexCoords;
    vec3 Normal;
} fs_in;

uniform sampler2D uDiffuse;
uniform float uSpecular;

void main() {
    gPosition = vec4(fs_in.FragPos, 1.0);

    gNormal = fs_in.Normal;

    gAlbedoSpec.rgb = texture(uDiffuse, fs_in.TexCoords).rgb;
    gAlbedoSpec.a = uSpecular;
}
