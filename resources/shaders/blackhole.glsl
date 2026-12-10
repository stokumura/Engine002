#version 460 core
#define MAX_STEPS 100
#define R_MAX 100.0
layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout (binding = 0) uniform sampler2D gPosition;
layout (binding = 1) uniform sampler2D gAlbedo;

layout(rgba32f, binding = 0) uniform image2D outAlbedo;

layout(std140) uniform CameraData {
    mat4 view;
    mat4 projection;
    vec3 viewPosition;
};

// y = (r, vr, phi)
vec3 deriv(vec3 y, float L) {
    float w = L / (y.x * y.x);
    return vec3(y.y,
                (y.x - 1.5) * w * w,
                 w);
}

vec3 rk4(vec3 y, float L, float h) {
    vec3 k1 = deriv(y, L);
    vec3 k2 = deriv(y + 0.5 * h * k1, L);
    vec3 k3 = deriv(y + 0.5 * h * k2, L);
    vec3 k4 = deriv(y + h * k3, L);
    return y + (h / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
}

bool intersectGPosition(vec3 a, vec3 b, out vec2 hitUV) {
    const int STEPS = 64;
    const float THICKNESS = 0.2;
    const float BIAS = 0.01;

    hitUV = vec2(0.0);
    vec3 A = vec3(view * vec4(a, 1.0));
    vec3 B = vec3(view * vec4(b, 1.0));

    for (int i = 1; i <= STEPS; ++i) {
        vec3 S = mix(A, B, float(i) / float(STEPS));

        vec4 clip = projection * vec4(S, 1.0);
        if (clip.w <= 0.0) continue;

        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;

        vec3 P = texture(gPosition, uv).xyz;
        if (P.z >= 0.0) continue;

        float diff = P.z - S.z;
        if (diff > BIAS && diff < THICKNESS) {
            hitUV = uv;
            return true;
        }
    }
    return false;
}

void main() {
    ivec2 pixel_coords = ivec2(gl_GlobalInvocationID.xy);
    ivec2 dims = imageSize(outAlbedo);
    if (any(greaterThanEqual(pixel_coords, dims))) return;

    vec2 ndc = (vec2(pixel_coords) + 0.5) / vec2(dims) * 2.0 - 1.0;
    mat4 invView = inverse(view);
    vec4 target = inverse(projection) * vec4(ndc, 1.0, 1.0);
    vec3 ro = viewPosition;
    vec3 rd = normalize(mat3(invView) * (target.xyz / target.w));

    float r = length(ro);
    vec3 e1 = ro / r;
    float c = dot(rd, e1);
    vec3 t = rd - c * e1;
    float s = length(t);
    vec3 e2 = s > 1e-5 ? t / s : vec3(0.0);

    float L = r * s; 
    vec3 state = vec3(r, sqrt(1.0 - 1.0 / r) * c, 0.0);
    vec3 prevPos = ro;

    for (int i = 0; i < MAX_STEPS; i++) {
        float dl = clamp(0.02 * state.x, 0.005, 0.5);
        state = rk4(state, L, dl);

        if (state.x <= 1.0) {
            imageStore(outAlbedo, pixel_coords, vec4(0.0, 0.0, 0.0, 1.0));
            return;
        }
        if (state.x > R_MAX && state.y > 0.0) {
            imageStore(outAlbedo, pixel_coords, vec4(0.0, 0.0, 0.0, 1.0));
            return;
        }

        vec3 pos = state.x * (cos(state.z) * e1 + sin(state.z) * e2);
        vec2 hitUV;
        if (intersectGPosition(prevPos, pos, hitUV)) {
            vec4 color = texture(gAlbedo, hitUV);
            imageStore(outAlbedo, pixel_coords, color);
            return;
        }
        prevPos = pos;
    }
    imageStore(outAlbedo, pixel_coords, vec4(0.0, 0.0, 0.0, 1.0));
}
