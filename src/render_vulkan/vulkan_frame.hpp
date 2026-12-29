#pragma once

#include "world/core/surface_model.hpp"
#include "world/render/frame_view.hpp"
#include "world/render/local_patch.hpp"

#include <vulkan/vulkan.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <type_traits>
#include <vector>

namespace world::render::vk
{

// Vulkan clip Y points downward; negate proj.m[5] once at upload to keep CCW winding.
[[nodiscard]] constexpr FrameView to_vulkan_clip(FrameView view) noexcept
{
    view.proj.m[5] = -view.proj.m[5];
    return view;
}

// Matches GLSL FramePush layout in patch.vert / patch.frag (112 bytes total).
struct VulkanFramePush
{
    std::array<float, 16> proj{};
    std::array<float, 3>  sun_dir{};
    float                 direct_weight{1.0f};
    float                 sky_fill{0.25f};
    float                 dragging_contours{0.0f};
    float                 contour_step_m{0.10f};
    float                 cam_up_z_m{0.0f};
    std::array<float, 2>  intersection_xy_m{};
    std::array<float, 2>  vertical_xy_m{};
};

static_assert(sizeof(VulkanFramePush) == 112u);
static_assert(std::is_standard_layout_v<world::render::PatchVertex>);
static_assert(sizeof(world::render::PatchVertex) == 32u);

[[nodiscard]] constexpr VulkanFramePush to_vulkan_push(
    const FrameView&   view,
    const LocalCamera& cam) noexcept
{
    const FrameView vk_view = to_vulkan_clip(view);
    const auto&     p       = vk_view.proj.m;

    const double rx         = cam.right.x.numerical_value_in(mpu::one);
    const double ry         = cam.right.y.numerical_value_in(mpu::one);
    const double rz         = cam.right.z.numerical_value_in(mpu::one);
    const double ux         = cam.up.x.numerical_value_in(mpu::one);
    const double uy         = cam.up.y.numerical_value_in(mpu::one);
    const double uz         = cam.up.z.numerical_value_in(mpu::one);
    const double bx         = -cam.forward.x.numerical_value_in(mpu::one);
    const double by         = -cam.forward.y.numerical_value_in(mpu::one);
    const double bz         = -cam.forward.z.numerical_value_in(mpu::one);

    const double cx         = cam.pos.x.numerical_value_in(metre);
    const double cy         = cam.pos.y.numerical_value_in(metre);
    const double cz         = cam.pos.z.numerical_value_in(metre);

    const std::array<double, 16> v{
        rx, ux, bx, 0.0,
        ry, uy, by, 0.0,
        rz, uz, bz, 0.0,
        -(rx * cx + ry * cy + rz * cz),
        -(ux * cx + uy * cy + uz * cz),
        -(bx * cx + by * cy + bz * cz),
        1.0};

    std::array<float, 16> vp{};
    for (std::size_t col = 0; col < 4u; ++col)
    {
        for (std::size_t row = 0; row < 4u; ++row)
        {
            double sum = 0.0;
            for (std::size_t k = 0; k < 4u; ++k)
            {
                sum += static_cast<double>(p[k * 4u + row]) * v[col * 4u + k];
            }
            vp[col * 4u + row] = static_cast<float>(sum);
        }
    }

    return {
        vp,
        vk_view.sun_dir,
        vk_view.direct_weight,
        vk_view.sky_fill,
        vk_view.dragging_contours,
        static_cast<float>(world::surface::contour_interval().numerical_value_in(metre)),
        0.0f};
}

inline constexpr VkFormat    depth_format      = VK_FORMAT_D32_SFLOAT;
inline constexpr VkCompareOp depth_compare     = VK_COMPARE_OP_GREATER_OR_EQUAL;
inline constexpr float       depth_clear_value = 0.0f;

[[nodiscard]] VulkanFramePush pack_vulkan_push(
    const LocalCamera&    cam,
    const PatchConfig&    patch,
    const LightingConfig& light,
    bool                  is_dragging) noexcept;

static_assert(std::is_standard_layout_v<PatchVertex>);
static_assert(sizeof(PatchVertex) == 32u);

inline constexpr VkVertexInputBindingDescription patch_vertex_binding{
    0u,
    static_cast<uint32_t>(sizeof(PatchVertex)),
    VK_VERTEX_INPUT_RATE_VERTEX};
inline constexpr std::array<VkVertexInputAttributeDescription, 4>
    patch_vertex_attributes{{{0u, 0u, VK_FORMAT_R32G32B32_SFLOAT,
                              static_cast<uint32_t>(offsetof(world::render::PatchVertex, view_pos_m))},
                             {1u, 0u, VK_FORMAT_R32G32B32_SFLOAT,
                              static_cast<uint32_t>(offsetof(world::render::PatchVertex, normal))},
                             {2u, 0u, VK_FORMAT_R32_SFLOAT,
                              static_cast<uint32_t>(offsetof(world::render::PatchVertex, surface_tag))},
                             {3u, 0u, VK_FORMAT_R32_SFLOAT,
                              static_cast<uint32_t>(offsetof(world::render::PatchVertex, signed_lat_m))}}};


inline constexpr VkPushConstantRange frame_push_range{
    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
    0u,
    static_cast<uint32_t>(sizeof(VulkanFramePush))};

[[nodiscard]] constexpr VkPipelineLayoutCreateInfo
make_patch_pipeline_layout_info() noexcept
{
    VkPipelineLayoutCreateInfo info{};
    info.sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.pushConstantRangeCount = 1u;
    info.pPushConstantRanges    = &frame_push_range;
    return info;
}

[[nodiscard]] constexpr VkPipelineInputAssemblyStateCreateInfo
make_patch_input_assembly_info() noexcept
{
    VkPipelineInputAssemblyStateCreateInfo info{};
    info.sType                  = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    info.topology               = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    info.primitiveRestartEnable = VK_FALSE;
    return info;
}

[[nodiscard]] constexpr VkPipelineRasterizationStateCreateInfo
make_patch_rasterization_info() noexcept
{
    VkPipelineRasterizationStateCreateInfo info{};
    info.sType       = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    info.polygonMode = VK_POLYGON_MODE_FILL;
    info.cullMode    = VK_CULL_MODE_BACK_BIT;
    info.frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    info.lineWidth   = 1.0f;
    return info;
}

[[nodiscard]] constexpr VkPipelineDepthStencilStateCreateInfo
make_patch_depth_stencil_info() noexcept
{
    VkPipelineDepthStencilStateCreateInfo info{};
    info.sType            = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    info.depthTestEnable  = VK_TRUE;
    info.depthWriteEnable = VK_TRUE;
    info.depthCompareOp   = depth_compare;
    return info;
}

[[nodiscard]] constexpr VkClearValue make_depth_clear_value() noexcept
{
    VkClearValue clear{};
    clear.depthStencil.depth   = depth_clear_value;
    clear.depthStencil.stencil = 0u;
    return clear;
}

[[nodiscard]] constexpr VkRenderingAttachmentInfo
make_color_attachment_info(
    VkImageView       view,
    VkClearColorValue clear_color) noexcept
{
    VkRenderingAttachmentInfo info{};
    info.sType            = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    info.imageView        = view;
    info.imageLayout      = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    info.loadOp           = VK_ATTACHMENT_LOAD_OP_CLEAR;
    info.storeOp          = VK_ATTACHMENT_STORE_OP_STORE;
    info.clearValue.color = clear_color;
    return info;
}

[[nodiscard]] constexpr VkRenderingAttachmentInfo
make_depth_attachment_info(VkImageView view) noexcept
{
    VkRenderingAttachmentInfo info{};
    info.sType       = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    info.imageView   = view;
    info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    info.loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR;
    info.storeOp     = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    info.clearValue  = make_depth_clear_value();
    return info;
}

[[nodiscard]] constexpr VkPipelineRenderingCreateInfo
make_patch_pipeline_rendering_info(const VkFormat* color_format) noexcept
{
    VkPipelineRenderingCreateInfo info{};
    info.sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.colorAttachmentCount    = 1u;
    info.pColorAttachmentFormats = color_format;
    info.depthAttachmentFormat   = depth_format;
    return info;
}

struct PatchDrawBatch
{
    VkPipelineLayout  layout{VK_NULL_HANDLE};
    VkPipeline        pipeline{VK_NULL_HANDLE};
    VkBuffer          vertex_buffer{VK_NULL_HANDLE};
    VkBuffer          index_buffer{VK_NULL_HANDLE};
    uint32_t          index_count{0u};
    VkExtent2D        extent{};
    VkImageView       color_view{VK_NULL_HANDLE};
    VkImageView       depth_view{VK_NULL_HANDLE};
    VkClearColorValue clear_color{{0.52f, 0.58f, 0.64f, 1.0f}};
};

void record_patch_draw(
    VkCommandBuffer        cmd,
    const PatchDrawBatch&  batch,
    const VulkanFramePush& push) noexcept;

struct PatchPipeline
{
    VkPipelineLayout layout{VK_NULL_HANDLE};
    VkPipeline       pipeline{VK_NULL_HANDLE};
};

[[nodiscard]] PatchPipeline create_patch_pipeline(
    VkDevice                     device,
    VkFormat                     color_format,
    const std::filesystem::path& vert_spv,
    const std::filesystem::path& frag_spv);

void destroy_patch_pipeline(VkDevice device, PatchPipeline& out) noexcept;

struct GpuBuffer
{
    VkBuffer       handle{VK_NULL_HANDLE};
    VkDeviceMemory memory{VK_NULL_HANDLE};
};

struct PatchGpuBuffers
{
    GpuBuffer vertex{};
    GpuBuffer index{};
    uint32_t  index_count{0u};
};

[[nodiscard]] PatchGpuBuffers upload_patch_buffers(
    VkPhysicalDevice                physical_device,
    VkDevice                        device,
    const world::render::PatchMesh& mesh) noexcept;

void destroy_patch_buffers(VkDevice device, PatchGpuBuffers& out) noexcept;

struct PatchDepthTarget
{
    VkImage        image{VK_NULL_HANDLE};
    VkDeviceMemory memory{VK_NULL_HANDLE};
    VkImageView    view{VK_NULL_HANDLE};
    VkExtent2D     extent{};
};

[[nodiscard]] PatchDepthTarget create_patch_depth_target(
    VkPhysicalDevice physical_device,
    VkDevice         device,
    VkExtent2D       extent) noexcept;

void destroy_patch_depth_target(VkDevice device, PatchDepthTarget& out) noexcept;
void cmd_begin_patch_barriers(
    VkCommandBuffer cmd,
    VkImage         color_image,
    VkImage         depth_image) noexcept;

void cmd_end_patch_present_barrier(
    VkCommandBuffer cmd,
    VkImage         color_image) noexcept;
void record_patch_frame(
    VkCommandBuffer        cmd,
    VkImage                color_image,
    VkImage                depth_image,
    const PatchDrawBatch&  batch,
    const VulkanFramePush& push) noexcept;

struct FrameSync
{
    VkSemaphore image_available{VK_NULL_HANDLE};
    VkFence     in_flight{VK_NULL_HANDLE};
};

[[nodiscard]] FrameSync create_frame_sync(VkDevice device) noexcept;
void                    destroy_frame_sync(VkDevice device, FrameSync& out) noexcept;

[[nodiscard]] VkResult submit_patch_frame(
    VkQueue          queue,
    VkCommandBuffer  cmd,
    const FrameSync& sync,
    VkSemaphore      render_finished) noexcept;
[[nodiscard]] VkResult present_patch_frame(
    VkQueue        present_queue,
    VkSwapchainKHR swapchain,
    uint32_t       image_index,
    VkSemaphore    render_finished) noexcept;

struct PatchFrameTarget
{
    VkDevice           device{VK_NULL_HANDLE};
    VkQueue            graphics_queue{VK_NULL_HANDLE};
    VkQueue            present_queue{VK_NULL_HANDLE};
    VkSwapchainKHR     swapchain{VK_NULL_HANDLE};
    VkCommandBuffer    cmd{VK_NULL_HANDLE};
    const VkImage*     swapchain_images{nullptr};
    const VkImageView* swapchain_views{nullptr};
    const VkSemaphore* render_finished{nullptr};
    uint32_t           swapchain_count{0u};
    VkImage            depth_image{VK_NULL_HANDLE};
    VkImageView        depth_view{VK_NULL_HANDLE};
};

[[nodiscard]] VkResult draw_and_present_patch(
    const PatchFrameTarget& target,
    const FrameSync&        sync,
    PatchDrawBatch          batch,
    const VulkanFramePush&  push) noexcept;

struct PatchCommandPool
{
    VkCommandPool   pool{VK_NULL_HANDLE};
    VkCommandBuffer cmd{VK_NULL_HANDLE};
};

[[nodiscard]] PatchCommandPool create_patch_command_pool(
    VkDevice device,
    uint32_t graphics_queue_family) noexcept;

void destroy_patch_command_pool(
    VkDevice          device,
    PatchCommandPool& out) noexcept;

struct PatchSwapchainViews
{
    std::vector<VkImage>     images{};
    std::vector<VkImageView> views{};
};

[[nodiscard]] PatchSwapchainViews create_patch_swapchain_views(
    VkDevice       device,
    VkSwapchainKHR swapchain,
    VkFormat       color_format);

void destroy_patch_swapchain_views(
    VkDevice             device,
    PatchSwapchainViews& out) noexcept;

struct PatchSwapchain
{
    VkSwapchainKHR           handle{VK_NULL_HANDLE};
    VkFormat                 color_format{VK_FORMAT_B8G8R8A8_SRGB};
    VkExtent2D               extent{};
    PatchSwapchainViews      views{};
    std::vector<VkSemaphore> render_finished{};
    PatchDepthTarget         depth{};
};

[[nodiscard]] PatchSwapchain create_patch_swapchain(
    VkPhysicalDevice physical_device,
    VkDevice         device,
    VkSurfaceKHR     surface,
    VkExtent2D       requested_extent,
    VkSwapchainKHR   old_swapchain = VK_NULL_HANDLE);

void destroy_patch_swapchain(
    VkDevice        device,
    PatchSwapchain& out) noexcept;

struct PatchDevice
{
    VkInstance       instance{VK_NULL_HANDLE};
    VkPhysicalDevice physical_device{VK_NULL_HANDLE};
    VkDevice         device{VK_NULL_HANDLE};
    VkQueue          graphics_queue{VK_NULL_HANDLE};
    uint32_t         graphics_family{UINT32_MAX};
};

[[nodiscard]] VkInstance create_patch_instance(
    const std::vector<const char*>& instance_extensions);

[[nodiscard]] bool init_patch_device(
    PatchDevice& out,
    VkSurfaceKHR surface);

void destroy_patch_device(PatchDevice& out) noexcept;

struct PatchSession
{
    VkSurfaceKHR     surface{VK_NULL_HANDLE};
    PatchDevice      dev{};
    PatchSwapchain   swapchain{};
    PatchCommandPool commands{};
    PatchPipeline    pipeline{};
    PatchGpuBuffers  buffers{};
    FrameSync        sync{};
};

[[nodiscard]] bool init_patch_session(
    PatchSession&                   out,
    VkInstance                      instance,
    VkSurfaceKHR                    surface,
    VkExtent2D                      extent,
    const world::render::PatchMesh& mesh,
    const std::filesystem::path&    vert_spv,
    const std::filesystem::path&    frag_spv);
[[nodiscard]] bool resize_patch_session(
    PatchSession& session,
    VkExtent2D    new_extent);

[[nodiscard]] VkResult draw_patch_session(
    const PatchSession&    session,
    const VulkanFramePush& push) noexcept;

void destroy_patch_session(PatchSession& out) noexcept;

} // namespace world::render::vk
