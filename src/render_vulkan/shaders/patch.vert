#version 450

layout(location = 0) in vec3 in_view_pos_m;
layout(location = 1) in vec3 in_normal;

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

layout(location = 0) out vec3 out_normal;
layout(location = 1) out float out_local_z_m;

void main()
{
    gl_Position = u_frame.proj * vec4(in_view_pos_m, 1.0);
    out_normal  = in_normal;
    // Approximation: reconstructs local z from camera-relative vertical offset.
    out_local_z_m = in_view_pos_m.y + u_frame.cam_up_z_m;
}
