#version 460 core
#define MAX_STEPS        100
#define R_MAX            100.0   // en unidades de rs
#define MAX_SEG_SAMPLES  64

layout (local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// G-buffer de entrada (posición y normal en view space; z < 0 = hay geometría)
layout (binding = 0) uniform sampler2D gPosition;
layout (binding = 1) uniform sampler2D gAlbedo;
layout (binding = 2) uniform sampler2D gNormal;

// G-buffer lenteado de salida (texturas DISTINTAS a las de entrada)
layout (rgba32f, binding = 0) uniform image2D outAlbedo;
layout (rgba32f, binding = 1) uniform image2D outPosition;
layout (rgba32f, binding = 2) uniform image2D outNormal;

// Ajusta el binding al punto donde haces glBindBufferBase del UBO de cámara
layout (std140, binding = 0) uniform CameraData {
    mat4 view;
    mat4 projection;
    vec3 viewPosition;
};

uniform mat4 invView;
uniform mat4 invProjection;

uniform vec3  bhCenter = vec3(0.0); // posición del agujero en mundo
uniform float rs       = 1.0;       // radio de Schwarzschild en unidades de mundo

// Marcadores en outPosition.w para el pase de iluminación
const float W_SKY      =  0.0;  // escapó sin hit -> skybox
const float W_GEOMETRY =  1.0;  // hay superficie -> iluminar
const float W_HORIZON  = -1.0;  // cayó al horizonte -> negro absoluto

// ---------------------------------------------------------------------------
// Geodésica nula en Schwarzschild (rs = 1), estado y = (r, dr/dλ, φ)
// ---------------------------------------------------------------------------
vec3 deriv(vec3 y, float L) {
    float w = L / (y.x * y.x);
    return vec3(y.y, (y.x - 1.5) * w * w, w);
}

vec3 rk4(vec3 y, float L, float h) {
    vec3 k1 = deriv(y, L);
    vec3 k2 = deriv(y + 0.5 * h * k1, L);
    vec3 k3 = deriv(y + 0.5 * h * k2, L);
    vec3 k4 = deriv(y + h * k3, L);
    return y + (h / 6.0) * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
}

vec3 finalDirection(vec3 state, float L, vec3 e1, vec3 e2) {
    vec3 er   =  cos(state.z) * e1 + sin(state.z) * e2;
    vec3 ephi = -sin(state.z) * e1 + cos(state.z) * e2;
    float dphi = L / (state.x * state.x);
    return normalize(state.y * er + state.x * dphi * ephi);
}

// ---------------------------------------------------------------------------
// Utilidades del G-buffer
// ---------------------------------------------------------------------------
ivec2 uvToTexel(vec2 uv, ivec2 gDims) {
    return clamp(ivec2(uv * vec2(gDims)), ivec2(0), gDims - 1);
}

void writeHorizon(ivec2 p) {
    imageStore(outAlbedo,   p, vec4(0.0, 0.0, 0.0, 1.0));
    imageStore(outPosition, p, vec4(0.0, 0.0, 0.0, W_HORIZON));
    imageStore(outNormal,   p, vec4(0.0));
}

void writeSky(ivec2 p) {
    imageStore(outAlbedo,   p, vec4(0.0, 0.0, 0.0, 1.0));
    imageStore(outPosition, p, vec4(0.0, 0.0, 0.0, W_SKY));
    imageStore(outNormal,   p, vec4(0.0));
}

// Copia TODOS los attachments desde el mismo texel para que albedo,
// posición y normal sigan siendo coherentes entre sí
void writeFromGBuffer(ivec2 p, ivec2 tc) {
    vec4 P = texelFetch(gPosition, tc, 0);
    bool geo = P.z < 0.0;
    imageStore(outAlbedo,   p, texelFetch(gAlbedo, tc, 0));
    imageStore(outPosition, p, vec4(P.xyz, geo ? W_GEOMETRY : W_SKY));
    imageStore(outNormal,   p, geo ? texelFetch(gNormal, tc, 0) : vec4(0.0));
}

// Proyecta una dirección de mundo vista desde la cámara a un texel
bool projectDirection(vec3 dirWorld, ivec2 gDims, out ivec2 tc) {
    tc = ivec2(0);
    vec3 d = mat3(view) * dirWorld;
    if (d.z >= 0.0) return false;
    vec4 clip = projection * vec4(d, 1.0);
    if (clip.w <= 0.0) return false;
    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return false;
    tc = uvToTexel(uv, gDims);
    return true;
}

// Marcha en pantalla el segmento a->b (mundo) contra gPosition (view space)
bool intersectGBuffer(vec3 a, vec3 b, ivec2 gDims, out ivec2 hitTexel) {
    const float BASE_THICKNESS = 0.2;
    const float BIAS = 0.01;
    hitTexel = ivec2(0);

    vec3 A = (view * vec4(a, 1.0)).xyz;
    vec3 B = (view * vec4(b, 1.0)).xyz;
    if (A.z >= 0.0 && B.z >= 0.0) return false;

    int steps = MAX_SEG_SAMPLES;
    vec4 ca = projection * vec4(A, 1.0);
    vec4 cb = projection * vec4(B, 1.0);
    if (ca.w > 0.0 && cb.w > 0.0) {
        vec2 pa = (ca.xy / ca.w) * 0.5 * vec2(gDims);
        vec2 pb = (cb.xy / cb.w) * 0.5 * vec2(gDims);
        steps = clamp(int(ceil(length(pb - pa))), 1, MAX_SEG_SAMPLES);
    }

    // El grosor crece con la separación entre muestras para no atravesar superficies
    float sampleLen = length(B - A) / float(steps);
    float thickness = max(BASE_THICKNESS, 1.5 * sampleLen);

    for (int i = 1; i <= steps; ++i) {
        vec3 S = mix(A, B, float(i) / float(steps));
        if (S.z >= 0.0) continue;
        vec4 clip = projection * vec4(S, 1.0);
        if (clip.w <= 0.0) continue;
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) continue;

        ivec2 tc = uvToTexel(uv, gDims);
        vec3 P = texelFetch(gPosition, tc, 0).xyz;
        if (P.z >= 0.0) continue;

        float diff = P.z - S.z;
        if (diff > BIAS && diff < thickness) {
            hitTexel = tc;
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
void main() {
    ivec2 p    = ivec2(gl_GlobalInvocationID.xy);
    ivec2 dims = imageSize(outAlbedo);
    if (any(greaterThanEqual(p, dims))) return;
    ivec2 gDims = textureSize(gPosition, 0);

    vec2 uv  = (vec2(p) + 0.5) / vec2(dims);
    vec2 ndc = uv * 2.0 - 1.0;
    vec4 target = invProjection * vec4(ndc, 1.0, 1.0);
    vec3 rd = normalize(mat3(invView) * (target.xyz / target.w));

    // Integramos en unidades de rs con el agujero en el origen
    vec3  ro = (viewPosition - bhCenter) / rs;
    float r  = length(ro);
    if (r <= 1.0) { writeHorizon(p); return; }

    vec3  e1 = ro / r;
    float c  = dot(rd, e1);
    vec3  t  = rd - c * e1;
    float s  = length(t);
    vec3  e2 = s > 1e-5 ? t / s : vec3(0.0);

    float L     = r * s;                          // normalización E = sqrt(1 - 1/r)
    vec3  state = vec3(r, sqrt(1.0 - 1.0 / r) * c, 0.0);

    // Atajo: si la desviación (~2/b) es menor que medio píxel, el rayo es recto
    float b          = L / sqrt(1.0 - 1.0 / r);
    float pixelAngle = 2.0 / (projection[1][1] * float(dims.y));
    if (2.0 / max(b, 1e-6) < 0.5 * pixelAngle) {
        writeFromGBuffer(p, uvToTexel(uv, gDims));
        return;
    }

    vec3 prevPos = viewPosition; // en mundo
    for (int i = 0; i < MAX_STEPS; i++) {
        float dl = clamp(0.05 * state.x, 0.02, 0.5);
        state = rk4(state, L, dl);

        if (state.x <= 1.0) { writeHorizon(p); return; }

        vec3 pos = bhCenter + rs * state.x * (cos(state.z) * e1 + sin(state.z) * e2);

        ivec2 hit;
        if (intersectGBuffer(prevPos, pos, gDims, hit)) {
            writeFromGBuffer(p, hit);
            return;
        }

        // Se comprueba DESPUÉS de intersectar para no saltarse el último segmento
        if (state.x > R_MAX && state.y > 0.0) break;
        prevPos = pos;
    }

    // Escapó (o se agotaron los pasos): el resto del camino es casi recto
    ivec2 tc;
    if (projectDirection(finalDirection(state, L, e1, e2), gDims, tc))
        writeFromGBuffer(p, tc);
    else
        writeSky(p);
}
