#version 450

layout(location = 0) in vec3 in_local_pos_m;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in float in_surface_tag;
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

layout(location = 0) out vec3 out_normal;
layout(location = 1) out vec3 out_local_pos_m;
layout(location = 2) flat out int out_surface_tag;
layout(location = 3) out float out_signed_lat_m;

void main()
{
    gl_Position      = u_frame.proj * vec4(in_local_pos_m, 1.0);
    out_normal       = in_normal;
    out_local_pos_m  = in_local_pos_m;
    out_surface_tag  = int(round(in_surface_tag));
    out_signed_lat_m = in_signed_lat_m;
}
