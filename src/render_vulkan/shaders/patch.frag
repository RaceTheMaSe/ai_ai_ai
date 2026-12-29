#version 450

layout(location = 0) in vec3 in_normal;
layout(location = 1) in vec3 in_local_pos_m;
layout(location = 2) flat in int in_surface_tag;
layout(location = 3) in float in_signed_lat_m;

layout(push_constant) uniform FramePush
{
    mat4  proj;
    vec3  sun_dir;
    float direct_weight;
    float sky_fill;
    float dragging_contours;
    float contour_step_m;
    float cam_up_z_m;
    vec2  intersection_xy_m;
    vec2  vertical_xy_m;
}

u_frame;

layout(location = 0) out vec4 out_color;

vec3 surface_albedo(int tag)
{
    if (tag == 1)
    {
        return vec3(0.16, 0.17, 0.18); // Asphalt
    }
    if (tag == 2)
    {
        return vec3(0.28, 0.36, 0.22); // TurfVerge
    }
    if (tag == 3)
    {
        return vec3(0.42, 0.37, 0.30); // CutFillSlope
    }
    return vec3(0.32, 0.35, 0.28); // NaturalGround
}

float handle_ring(vec2 pos_xy, vec2 center_xy, float radius_m)
{
    float d    = length(pos_xy - center_xy);
    float core = 1.0 - smoothstep(radius_m * 0.45, radius_m * 0.65, d);
    float ring = (1.0 - smoothstep(0.35, 0.75, abs(d - radius_m)));
    return max(core, ring);
}

void main()
{
    vec3  n     = normalize(in_normal);
    vec3  l     = normalize(u_frame.sun_dir);
    float ndl   = max(dot(n, l), 0.0);
    float hemi  = 0.5 + 0.5 * n.z;

    float light = u_frame.direct_weight * ndl + u_frame.sky_fill * hemi;
    vec3  color = surface_albedo(in_surface_tag) * light;

    if (in_surface_tag == 1)
    {
        float stripe = 1.0 - smoothstep(0.06, 0.12, abs(in_signed_lat_m));
        color        = mix(color, vec3(0.88, 0.88, 0.84), stripe);
    }

    if (u_frame.dragging_contours > 0.5)
    {
        float scaled = in_local_pos_m.z / u_frame.contour_step_m;
        float dist   = abs(fract(scaled - 0.5) - 0.5);
        float aa     = max(fwidth(scaled), 1e-4);
        float line   = 1.0 - smoothstep(0.0, 1.5 * aa, dist);
        color        = mix(color, vec3(0.76, 0.80, 0.84), 0.35 * line);
    }

    float h_align = handle_ring(in_local_pos_m.xy, u_frame.intersection_xy_m, 4.5);
    float h_vert  = handle_ring(in_local_pos_m.xy, u_frame.vertical_xy_m, 4.5);
    color         = mix(color, vec3(0.96, 0.64, 0.16), h_align); // Amber: horizontal intersection
    color         = mix(color, vec3(0.22, 0.76, 0.96), h_vert);  // Cyan: vertical grade-break bead

    out_color     = vec4(color, 1.0);
}
