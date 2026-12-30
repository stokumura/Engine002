#version 460 core
layout (location = 0) out vec4 FragColor;

in VS_OUT {
    vec3 FragPos;
    vec2 TexCoords;
    vec3 Normal;
    vec3 ViewPosition;
} fs_in;

struct Material {
    float shininess;
    vec3 albedo;
    float specular;

    float distorsion;
    float power;
    vec3 thickness;
    vec3 ambient;
};

struct PointLight {
    vec3 position;
    vec3 color;

    float scale;
};

uniform Material mat;
uniform PointLight light;

void main() {
    vec3 ambient = 0.1 * mat.albedo;

    vec3 N = normalize(fs_in.Normal);
    vec3 L = normalize(light.position - fs_in.FragPos);
    vec3 V = normalize(fs_in.ViewPosition - fs_in.FragPos);
    vec3 H = normalize(L + V);
    float distance = length(light.position - fs_in.FragPos);
    float attenuation = 1.0 / (distance * distance);

    float NdotL = max(dot(N, L), 0.0);
    vec3 diffuse = NdotL * light.color * mat.albedo;

    float NdotH = max(dot(N, H), 0.0);
    vec3 specular = NdotL > 0.0 ? pow(NdotH, mat.shininess) * light.color * mat.specular : vec3(0.0);

    vec3 LT = L + N * mat.distorsion;
    float LTDot = pow(clamp(dot(V, -LT), 0.0, 1.0), mat.power) * light.scale;
    vec3 backlit = (LTDot + mat.ambient) * mat.thickness * mat.albedo * light.color;

    vec3 result = ambient;
    diffuse *= attenuation;
    specular *= attenuation;
    backlit *= attenuation;
    result += diffuse + specular + backlit;
    
    FragColor = vec4(result, 1.0);
}