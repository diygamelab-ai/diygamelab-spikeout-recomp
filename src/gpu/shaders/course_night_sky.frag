#version 450

layout(location = 0) out vec4 colour;
layout(set = 2, binding = 0) uniform sampler2D panorama;
layout(std140, set = 3, binding = 0) uniform Sky {
    vec4 origin;
    vec4 across;
    vec4 down;
    vec4 viewport;
};

void main() {
    const float pi = 3.14159265359;
    vec2 screen = (gl_FragCoord.xy - viewport.xy) * viewport.zw;
    vec3 ray = origin.xyz + screen.x * across.xyz + screen.y * down.xyz;
    float horizontal = length(ray.xz);
    float u = horizontal > 1e-6 ? 0.5 + atan(ray.z, ray.x) / (2.0 * pi) : 0.5;
    float v = 0.5 - atan(ray.y, max(horizontal, 1e-6)) / pi;
    vec2 uv = vec2(u, v);
    // A derivative crossing the panorama seam must choose the short arc.
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    dx.x -= round(dx.x);
    dy.x -= round(dy.x);
    if (any(lessThan(screen, vec2(0.0))) || any(greaterThanEqual(screen, vec2(1.0)))) discard;
    colour = vec4(textureGrad(panorama, uv, dx, dy).rgb, 1.0);
}
