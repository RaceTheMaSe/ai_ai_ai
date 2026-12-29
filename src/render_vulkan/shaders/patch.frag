#version 450

layout(location = 0) in vec3 in_normal;
layout(location = 1) in float in_local_z_m;

layout(push_constant) uniform FramePush
{
    mat4  proj;
    vec3  sun_dir;
    float direct_weight;
    float sky_fill;
    float dragging_contours;
    float contour_step_m;
    float cam_up_z_m;
} u_frame;

layout(location = 0) out vec4 out_color;

void main()
{
    vec3  n           = normalize(in_normal);
    vec3  l           = normalize(u_frame.sun_dir);
    float ndl         = max(dot(n, l), 0.0);
    float hemi        = 0.5 + 0.5 * n.z;

    vec3  base_albedo = vec3(0.32, 0.34, 0.31);
    float light       = u_frame.direct_weight * ndl + u_frame.sky_fill * hemi;
    vec3  color       = base_albedo * light;

    if (u_frame.dragging_contours > 0.5)
    {
        float scaled = in_local_z_m / u_frame.contour_step_m;
        float dist   = abs(fract(scaled - 0.5) - 0.5);
        float aa     = max(fwidth(scaled), 1e-4);
        float line   = 1.0 - smoothstep(0.0, 1.5 * aa, dist);
        color        = mix(color, vec3(0.76, 0.80, 0.84), 0.35 * line);
    }

    out_color = vec4(color, 1.0);
}
