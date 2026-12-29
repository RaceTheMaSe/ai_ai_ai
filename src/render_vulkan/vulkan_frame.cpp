#include "vulkan_frame.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <utility>
#include <vector>

namespace world::render::vk
{

VulkanFramePush pack_vulkan_push(
    const LocalCamera&    cam,
    const PatchConfig&    patch,
    const LightingConfig& light,
    bool                  is_dragging) noexcept
{
    return to_vulkan_push(pack_frame_view(cam, patch, light, is_dragging), cam);
}

void record_patch_draw(
    VkCommandBuffer        cmd,
    const PatchDrawBatch&  batch,
    const VulkanFramePush& push) noexcept
{
    if (cmd == VK_NULL_HANDLE ||
        batch.layout == VK_NULL_HANDLE ||
        batch.pipeline == VK_NULL_HANDLE ||
        batch.vertex_buffer == VK_NULL_HANDLE ||
        batch.index_buffer == VK_NULL_HANDLE ||
        batch.color_view == VK_NULL_HANDLE ||
        batch.depth_view == VK_NULL_HANDLE ||
        batch.index_count == 0u ||
        batch.extent.width == 0u ||
        batch.extent.height == 0u)
    {
        return;
    }
    const VkRenderingAttachmentInfo color_att =
        make_color_attachment_info(batch.color_view, batch.clear_color);
    const VkRenderingAttachmentInfo depth_att =
        make_depth_attachment_info(batch.depth_view);

    VkRenderingInfo render_info{};
    render_info.sType                = VK_STRUCTURE_TYPE_RENDERING_INFO;
    render_info.renderArea           = {{0, 0}, batch.extent};
    render_info.layerCount           = 1u;
    render_info.colorAttachmentCount = 1u;
    render_info.pColorAttachments    = &color_att;
    render_info.pDepthAttachment     = &depth_att;

    vkCmdBeginRendering(cmd, &render_info);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, batch.pipeline);
    const VkViewport viewport{
        0.0f, 0.0f,
        static_cast<float>(batch.extent.width),
        static_cast<float>(batch.extent.height),
        0.0f, 1.0f};
    const VkRect2D scissor{{0, 0}, batch.extent};
    vkCmdSetViewport(cmd, 0u, 1u, &viewport);
    vkCmdSetScissor(cmd, 0u, 1u, &scissor);

    vkCmdPushConstants(
        cmd, batch.layout, frame_push_range.stageFlags,
        frame_push_range.offset, frame_push_range.size, &push);

    const VkDeviceSize vb_offset{0u};
    vkCmdBindVertexBuffers(cmd, 0u, 1u, &batch.vertex_buffer, &vb_offset);
    vkCmdBindIndexBuffer(cmd, batch.index_buffer, 0u, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, batch.index_count, 1u, 0u, 0, 0u);
    vkCmdEndRendering(cmd);
}

namespace
{

[[nodiscard]] std::vector<uint32_t> read_spv_words(
    const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        return {};
    }
    const auto bytes = static_cast<std::size_t>(file.tellg());
    if (bytes == 0u || (bytes % sizeof(uint32_t)) != 0u)
    {
        return {};
    }
    std::vector<uint32_t> words(bytes / sizeof(uint32_t));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(bytes));
    return file ? words : std::vector<uint32_t>{};
}

[[nodiscard]] VkShaderModule make_shader_module(
    VkDevice                     device,
    const std::vector<uint32_t>& words) noexcept
{
    if (words.empty())
    {
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo info{};
    info.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = words.size() * sizeof(uint32_t);
    info.pCode    = words.data();
    VkShaderModule mod{VK_NULL_HANDLE};
    return vkCreateShaderModule(device, &info, nullptr, &mod) == VK_SUCCESS ? mod : VK_NULL_HANDLE;
}

[[nodiscard]] uint32_t find_host_coherent_memory(
    VkPhysicalDevice physical_device,
    uint32_t         type_filter) noexcept
{
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(physical_device, &props);
    constexpr VkMemoryPropertyFlags wanted =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0u; i < props.memoryTypeCount; ++i)
    {
        const bool type_ok  = (type_filter & (1u << i)) != 0u;
        const bool flags_ok = (props.memoryTypes[i].propertyFlags & wanted) == wanted;
        if (type_ok && flags_ok)
        {
            return i;
        }
    }
    return UINT32_MAX;
}

void destroy_gpu_buffer(VkDevice device, GpuBuffer& buf) noexcept
{
    if (buf.handle != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(device, buf.handle, nullptr);
        buf.handle = VK_NULL_HANDLE;
    }
    if (buf.memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(device, buf.memory, nullptr);
        buf.memory = VK_NULL_HANDLE;
    }
}

[[nodiscard]] GpuBuffer create_uploaded_buffer(
    VkPhysicalDevice   physical_device,
    VkDevice           device,
    VkBufferUsageFlags usage,
    const void*        data,
    std::size_t        byte_size) noexcept
{
    GpuBuffer out{};
    if (data == nullptr || byte_size == 0u)
    {
        return out;
    }
    VkBufferCreateInfo info{};
    info.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size        = static_cast<VkDeviceSize>(byte_size);
    info.usage       = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &info, nullptr, &out.handle) != VK_SUCCESS)
    {
        return out;
    }
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device, out.handle, &req);
    const uint32_t mem_index =
        find_host_coherent_memory(physical_device, req.memoryTypeBits);
    if (mem_index == UINT32_MAX)
    {
        destroy_gpu_buffer(device, out);
        return out;
    }

    VkMemoryAllocateInfo alloc{};
    alloc.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize  = req.size;
    alloc.memoryTypeIndex = mem_index;
    if (vkAllocateMemory(device, &alloc, nullptr, &out.memory) != VK_SUCCESS)
    {
        destroy_gpu_buffer(device, out);
        return out;
    }
    if (vkBindBufferMemory(device, out.handle, out.memory, 0u) != VK_SUCCESS)
    {
        destroy_gpu_buffer(device, out);
        return out;
    }
    void* mapped{nullptr};
    if (vkMapMemory(device, out.memory, 0u, info.size, 0u, &mapped) != VK_SUCCESS)
    {
        destroy_gpu_buffer(device, out);
        return out;
    }
    std::memcpy(mapped, data, byte_size);
    vkUnmapMemory(device, out.memory);
    return out;
}

[[nodiscard]] uint32_t find_memory_with_flags(
    VkPhysicalDevice      physical_device,
    uint32_t              type_filter,
    VkMemoryPropertyFlags wanted) noexcept
{
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(physical_device, &props);
    for (uint32_t i = 0u; i < props.memoryTypeCount; ++i)
    {
        const bool type_ok  = (type_filter & (1u << i)) != 0u;
        const bool flags_ok = (props.memoryTypes[i].propertyFlags & wanted) == wanted;
        if (type_ok && flags_ok)
        {
            return i;
        }
    }
    return UINT32_MAX;
}

[[nodiscard]] VkSurfaceFormatKHR pick_surface_format(
    VkPhysicalDevice physical_device,
    VkSurfaceKHR     surface)
{
    uint32_t count{0u};
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    if (count > 0u)
    {
        vkGetPhysicalDeviceSurfaceFormatsKHR(
            physical_device, surface, &count, formats.data());
    }
    for (const auto& fmt : formats)
    {
        if (fmt.format == VK_FORMAT_B8G8R8A8_SRGB &&
            fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            return fmt;
        }
    }
    return formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats.front();
}

[[nodiscard]] VkExtent2D clamp_surface_extent(
    const VkSurfaceCapabilitiesKHR& caps,
    VkExtent2D                      requested) noexcept
{
    if (caps.currentExtent.width != UINT32_MAX)
    {
        return caps.currentExtent;
    }
    return {
        std::clamp(requested.width, caps.minImageExtent.width, caps.maxImageExtent.width),
        std::clamp(requested.height, caps.minImageExtent.height, caps.maxImageExtent.height)};
}

[[nodiscard]] uint32_t find_graphics_present_family(
    VkPhysicalDevice gpu,
    VkSurfaceKHR     surface)
{
    uint32_t count{0u};
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    if (count > 0u)
    {
        vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
    }
    for (uint32_t i = 0u; i < count; ++i)
    {
        const bool has_gfx = (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u;
        VkBool32   can_present{VK_FALSE};
        vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &can_present);
        if (has_gfx && can_present == VK_TRUE)
        {
            return i;
        }
    }
    return UINT32_MAX;
}
} // namespace

PatchPipeline create_patch_pipeline(
    VkDevice                     device,
    VkFormat                     color_format,
    const std::filesystem::path& vert_spv,
    const std::filesystem::path& frag_spv)
{
    PatchPipeline        out{};
    const VkShaderModule vert = make_shader_module(device, read_spv_words(vert_spv));
    const VkShaderModule frag = make_shader_module(device, read_spv_words(frag_spv));
    if (vert == VK_NULL_HANDLE || frag == VK_NULL_HANDLE)
    {
        if (vert != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device, vert, nullptr);
        }
        if (frag != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device, frag, nullptr);
        }
        return out;
    }

    const VkPipelineLayoutCreateInfo layout_info = make_patch_pipeline_layout_info();
    if (vkCreatePipelineLayout(device, &layout_info, nullptr, &out.layout) != VK_SUCCESS)
    {
        vkDestroyShaderModule(device, vert, nullptr);
        vkDestroyShaderModule(device, frag, nullptr);
        return out;
    }
    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert;
    stages[0].pName  = "main";
    stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName  = "main";

    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType                         = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1u;
    vertex_input.pVertexBindingDescriptions    = &patch_vertex_binding;
    vertex_input.vertexAttributeDescriptionCount =
        static_cast<uint32_t>(patch_vertex_attributes.size());
    vertex_input.pVertexAttributeDescriptions             = patch_vertex_attributes.data();

    const VkPipelineInputAssemblyStateCreateInfo assembly = make_patch_input_assembly_info();
    const VkPipelineRasterizationStateCreateInfo raster   = make_patch_rasterization_info();
    const VkPipelineDepthStencilStateCreateInfo  depth    = make_patch_depth_stencil_info();

    VkPipelineViewportStateCreateInfo viewport_state{};
    viewport_state.sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = 1u;
    viewport_state.scissorCount  = 1u;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blend_att{};
    blend_att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT

        | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo color_blend{};
    color_blend.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    color_blend.attachmentCount = 1u;
    color_blend.pAttachments    = &blend_att;
    constexpr std::array<VkDynamicState, 2> dyn_states{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic_state{};
    dynamic_state.sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.dynamicStateCount = static_cast<uint32_t>(dyn_states.size());
    dynamic_state.pDynamicStates    = dyn_states.data();

    const VkPipelineRenderingCreateInfo rendering_info =
        make_patch_pipeline_rendering_info(&color_format);

    VkGraphicsPipelineCreateInfo pipe_info{};
    pipe_info.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipe_info.pNext               = &rendering_info;
    pipe_info.stageCount          = static_cast<uint32_t>(stages.size());
    pipe_info.pStages             = stages.data();
    pipe_info.pVertexInputState   = &vertex_input;
    pipe_info.pInputAssemblyState = &assembly;
    pipe_info.pViewportState      = &viewport_state;
    pipe_info.pRasterizationState = &raster;
    pipe_info.pMultisampleState   = &multisample;
    pipe_info.pDepthStencilState  = &depth;
    pipe_info.pColorBlendState    = &color_blend;
    pipe_info.pDynamicState       = &dynamic_state;
    pipe_info.layout              = out.layout;
    const VkResult res            = vkCreateGraphicsPipelines(
        device, VK_NULL_HANDLE, 1u, &pipe_info, nullptr, &out.pipeline);
    vkDestroyShaderModule(device, vert, nullptr);
    vkDestroyShaderModule(device, frag, nullptr);
    if (res != VK_SUCCESS)
    {
        destroy_patch_pipeline(device, out);
    }
    return out;
}

void destroy_patch_pipeline(VkDevice device, PatchPipeline& out) noexcept
{
    if (out.pipeline != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(device, out.pipeline, nullptr);
        out.pipeline = VK_NULL_HANDLE;
    }
    if (out.layout != VK_NULL_HANDLE)
    {
        vkDestroyPipelineLayout(device, out.layout, nullptr);
        out.layout = VK_NULL_HANDLE;
    }
}

PatchGpuBuffers upload_patch_buffers(
    VkPhysicalDevice                physical_device,
    VkDevice                        device,
    const world::render::PatchMesh& mesh) noexcept
{
    PatchGpuBuffers out{};
    if (mesh.vertices.empty() || mesh.indices.empty())
    {
        return out;
    }
    out.vertex = create_uploaded_buffer(
        physical_device, device, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        mesh.vertices.data(),
        mesh.vertices.size() * sizeof(world::render::PatchVertex));
    out.index = create_uploaded_buffer(
        physical_device, device, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        mesh.indices.data(),
        mesh.indices.size() * sizeof(uint32_t));
    if (out.vertex.handle == VK_NULL_HANDLE || out.index.handle == VK_NULL_HANDLE)
    {
        destroy_patch_buffers(device, out);
        return out;
    }
    out.index_count = static_cast<uint32_t>(mesh.indices.size());
    return out;
}

void destroy_patch_buffers(VkDevice device, PatchGpuBuffers& out) noexcept
{
    destroy_gpu_buffer(device, out.index);
    destroy_gpu_buffer(device, out.vertex);
    out.index_count = 0u;
}

PatchDepthTarget create_patch_depth_target(
    VkPhysicalDevice physical_device,
    VkDevice         device,
    VkExtent2D       extent) noexcept
{
    PatchDepthTarget out{};
    if (extent.width == 0u || extent.height == 0u)
    {
        return out;
    }
    VkImageCreateInfo img{};
    img.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    img.imageType     = VK_IMAGE_TYPE_2D;
    img.format        = depth_format;
    img.extent        = {extent.width, extent.height, 1u};
    img.mipLevels     = 1u;
    img.arrayLayers   = 1u;
    img.samples       = VK_SAMPLE_COUNT_1_BIT;
    img.tiling        = VK_IMAGE_TILING_OPTIMAL;
    img.usage         = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    img.sharingMode   = VK_SHARING_MODE_EXCLUSIVE;
    img.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &img, nullptr, &out.image) != VK_SUCCESS)
    {
        return out;
    }
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device, out.image, &req);
    const uint32_t mem_index = find_memory_with_flags(
        physical_device, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mem_index == UINT32_MAX)
    {
        destroy_patch_depth_target(device, out);
        return out;
    }
    VkMemoryAllocateInfo alloc{};
    alloc.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize  = req.size;
    alloc.memoryTypeIndex = mem_index;
    if (vkAllocateMemory(device, &alloc, nullptr, &out.memory) != VK_SUCCESS)
    {
        destroy_patch_depth_target(device, out);
        return out;
    }
    if (vkBindImageMemory(device, out.image, out.memory, 0u) != VK_SUCCESS)
    {
        destroy_patch_depth_target(device, out);
        return out;
    }
    VkImageViewCreateInfo view_info{};
    view_info.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image            = out.image;
    view_info.viewType         = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format           = depth_format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0u, 1u, 0u, 1u};
    if (vkCreateImageView(device, &view_info, nullptr, &out.view) != VK_SUCCESS)
    {
        destroy_patch_depth_target(device, out);
        return out;
    }
    out.extent = extent;
    return out;
}

void destroy_patch_depth_target(VkDevice device, PatchDepthTarget& out) noexcept
{
    if (out.view != VK_NULL_HANDLE)
    {
        vkDestroyImageView(device, out.view, nullptr);
        out.view = VK_NULL_HANDLE;
    }
    if (out.image != VK_NULL_HANDLE)
    {
        vkDestroyImage(device, out.image, nullptr);
        out.image = VK_NULL_HANDLE;
    }
    if (out.memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(device, out.memory, nullptr);
        out.memory = VK_NULL_HANDLE;
    }
    out.extent = {};
}

void cmd_begin_patch_barriers(
    VkCommandBuffer cmd,
    VkImage         color_image,
    VkImage         depth_image) noexcept
{
    std::array<VkImageMemoryBarrier2, 2> barriers{};

    barriers[0].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barriers[0].srcStageMask        = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    barriers[0].srcAccessMask       = VK_ACCESS_2_NONE;
    barriers[0].dstStageMask        = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barriers[0].dstAccessMask       = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barriers[0].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[0].newLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[0].image               = color_image;
    barriers[0].subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};
    barriers[1].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barriers[1].srcStageMask        = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    barriers[1].srcAccessMask       = VK_ACCESS_2_NONE;
    barriers[1].dstStageMask        = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    barriers[1].dstAccessMask       = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    barriers[1].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    barriers[1].newLayout           = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barriers[1].image               = depth_image;
    barriers[1].subresourceRange    = {VK_IMAGE_ASPECT_DEPTH_BIT, 0u, 1u, 0u, 1u};

    VkDependencyInfo dep{};
    dep.sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.imageMemoryBarrierCount = static_cast<uint32_t>(barriers.size());
    dep.pImageMemoryBarriers    = barriers.data();
    vkCmdPipelineBarrier2(cmd, &dep);
}

void cmd_end_patch_present_barrier(
    VkCommandBuffer cmd,
    VkImage         color_image) noexcept
{
    VkImageMemoryBarrier2 barrier{};
    barrier.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask        = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.srcAccessMask       = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstStageMask        = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
    barrier.dstAccessMask       = VK_ACCESS_2_NONE;
    barrier.oldLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout           = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image               = color_image;
    barrier.subresourceRange    = {VK_IMAGE_ASPECT_COLOR_BIT, 0u, 1u, 0u, 1u};

    VkDependencyInfo dep{};
    dep.sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.imageMemoryBarrierCount = 1u;
    dep.pImageMemoryBarriers    = &barrier;
    vkCmdPipelineBarrier2(cmd, &dep);
}

void record_patch_frame(
    VkCommandBuffer        cmd,
    VkImage                color_image,
    VkImage                depth_image,
    const PatchDrawBatch&  batch,
    const VulkanFramePush& push) noexcept
{
    cmd_begin_patch_barriers(cmd, color_image, depth_image);
    record_patch_draw(cmd, batch, push);
    cmd_end_patch_present_barrier(cmd, color_image);
}

FrameSync create_frame_sync(VkDevice device) noexcept
{
    FrameSync             out{};
    VkSemaphoreCreateInfo sem{};
    sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    if (vkCreateSemaphore(device, &sem, nullptr, &out.image_available) != VK_SUCCESS ||
        vkCreateFence(device, &fence, nullptr, &out.in_flight) != VK_SUCCESS)
    {
        destroy_frame_sync(device, out);
    }
    return out;
}

void destroy_frame_sync(VkDevice device, FrameSync& out) noexcept
{
    if (out.in_flight != VK_NULL_HANDLE)
    {
        vkDestroyFence(device, out.in_flight, nullptr);
        out.in_flight = VK_NULL_HANDLE;
    }
    if (out.image_available != VK_NULL_HANDLE)
    {
        vkDestroySemaphore(device, out.image_available, nullptr);
        out.image_available = VK_NULL_HANDLE;
    }
}

VkResult submit_patch_frame(
    VkQueue          queue,
    VkCommandBuffer  cmd,
    const FrameSync& sync,
    VkSemaphore      render_finished) noexcept
{
    VkSemaphoreSubmitInfo wait_sem{};
    wait_sem.sType     = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait_sem.semaphore = sync.image_available;
    wait_sem.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSemaphoreSubmitInfo sig_sem{};
    sig_sem.sType     = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    sig_sem.semaphore = render_finished;
    sig_sem.stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;

    VkCommandBufferSubmitInfo cmd_info{};
    cmd_info.sType         = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    cmd_info.commandBuffer = cmd;

    VkSubmitInfo2 submit{};
    submit.sType                    = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount   = 1u;
    submit.pWaitSemaphoreInfos      = &wait_sem;
    submit.commandBufferInfoCount   = 1u;
    submit.pCommandBufferInfos      = &cmd_info;
    submit.signalSemaphoreInfoCount = 1u;
    submit.pSignalSemaphoreInfos    = &sig_sem;
    return vkQueueSubmit2(queue, 1u, &submit, sync.in_flight);
}

VkResult present_patch_frame(
    VkQueue        present_queue,
    VkSwapchainKHR swapchain,
    uint32_t       image_index,
    VkSemaphore    render_finished) noexcept
{
    VkPresentInfoKHR present{};
    present.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1u;
    present.pWaitSemaphores    = &render_finished;
    present.swapchainCount     = 1u;
    present.pSwapchains        = &swapchain;
    present.pImageIndices      = &image_index;
    return vkQueuePresentKHR(present_queue, &present);
}

VkResult draw_and_present_patch(
    const PatchFrameTarget& target,
    const FrameSync&        sync,
    PatchDrawBatch          batch,
    const VulkanFramePush&  push) noexcept
{
    VkResult res = vkWaitForFences(
        target.device, 1u, &sync.in_flight, VK_TRUE, UINT64_MAX);
    if (res != VK_SUCCESS)
    {
        return res;
    }

    uint32_t image_index{0u};
    res = vkAcquireNextImageKHR(
        target.device, target.swapchain, UINT64_MAX,
        sync.image_available, VK_NULL_HANDLE, &image_index);
    if (res == VK_ERROR_OUT_OF_DATE_KHR)
    {
        return res;
    }
    if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR)
    {
        return res;
    }
    if (image_index >= target.swapchain_count || target.render_finished == nullptr)
    {
        return VK_ERROR_UNKNOWN;
    }
    res = vkResetFences(target.device, 1u, &sync.in_flight);
    if (res != VK_SUCCESS)
    {
        return res;
    }
    res = vkResetCommandBuffer(target.cmd, 0u);
    if (res != VK_SUCCESS)
    {
        return res;
    }

    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    res         = vkBeginCommandBuffer(target.cmd, &begin);
    if (res != VK_SUCCESS)
    {
        return res;
    }

    batch.color_view = target.swapchain_views[image_index];
    batch.depth_view = target.depth_view;
    record_patch_frame(
        target.cmd, target.swapchain_images[image_index],
        target.depth_image, batch, push);
    res = vkEndCommandBuffer(target.cmd);
    if (res != VK_SUCCESS)
    {
        return res;
    }
    const VkSemaphore render_finished = target.render_finished[image_index];
    res                               = submit_patch_frame(
        target.graphics_queue, target.cmd, sync, render_finished);
    if (res != VK_SUCCESS)
    {
        return res;
    }
    return present_patch_frame(
        target.present_queue, target.swapchain, image_index, render_finished);
}

PatchCommandPool create_patch_command_pool(
    VkDevice device,
    uint32_t graphics_queue_family) noexcept
{
    PatchCommandPool        out{};
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags            = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = graphics_queue_family;
    if (vkCreateCommandPool(device, &pool_info, nullptr, &out.pool) != VK_SUCCESS)
    {
        return out;
    }

    VkCommandBufferAllocateInfo alloc{};
    alloc.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc.commandPool        = out.pool;
    alloc.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = 1u;
    if (vkAllocateCommandBuffers(device, &alloc, &out.cmd) != VK_SUCCESS)
    {
        destroy_patch_command_pool(device, out);
    }
    return out;
}

void destroy_patch_command_pool(
    VkDevice          device,
    PatchCommandPool& out) noexcept
{
    if (out.pool != VK_NULL_HANDLE)
    {
        vkDestroyCommandPool(device, out.pool, nullptr);
        out.pool = VK_NULL_HANDLE;
    }
    out.cmd = VK_NULL_HANDLE;
}

PatchSwapchainViews create_patch_swapchain_views(
    VkDevice       device,
    VkSwapchainKHR swapchain,
    VkFormat       color_format)
{
    PatchSwapchainViews out{};
    uint32_t            count{0u};
    if (vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr) != VK_SUCCESS ||
        count == 0u)
    {
        return out;
    }
    out.images.resize(count);
    if (vkGetSwapchainImagesKHR(device, swapchain, &count, out.images.data()) != VK_SUCCESS)
    {
        out.images.clear();
        return out;
    }
    out.views.reserve(count);
    constexpr uint32_t           swapchain_mip_levels{1u};
    constexpr uint32_t           swapchain_array_layers{1u};
    constexpr VkComponentMapping identity_components{
        VK_COMPONENT_SWIZZLE_IDENTITY,
        VK_COMPONENT_SWIZZLE_IDENTITY,
        VK_COMPONENT_SWIZZLE_IDENTITY,
        VK_COMPONENT_SWIZZLE_IDENTITY};
    for (VkImage img : out.images)
    {
        VkImageViewCreateInfo info{};
        info.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        info.image            = img;
        info.viewType         = VK_IMAGE_VIEW_TYPE_2D;
        info.format           = color_format;
        info.components       = identity_components;
        info.subresourceRange = {
            VK_IMAGE_ASPECT_COLOR_BIT,
            0u, swapchain_mip_levels,
            0u, swapchain_array_layers};
        VkImageView view{VK_NULL_HANDLE};
        if (vkCreateImageView(device, &info, nullptr, &view) != VK_SUCCESS)
        {
            destroy_patch_swapchain_views(device, out);
            return out;
        }
        out.views.push_back(view);
    }

    return out;
}

void destroy_patch_swapchain_views(
    VkDevice             device,
    PatchSwapchainViews& out) noexcept
{
    for (VkImageView view : out.views)
    {
        if (view != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device, view, nullptr);
        }
    }
    out.views.clear();
    out.images.clear();
}

PatchSwapchain create_patch_swapchain(
    VkPhysicalDevice physical_device,
    VkDevice         device,
    VkSurfaceKHR     surface,
    VkExtent2D       requested_extent,
    VkSwapchainKHR   old_swapchain)
{
    PatchSwapchain           out{};
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
            physical_device, surface, &caps) != VK_SUCCESS)
    {
        return out;
    }
    const VkExtent2D extent = clamp_surface_extent(caps, requested_extent);
    if (extent.width == 0u || extent.height == 0u)
    {
        return out;
    }
    const VkSurfaceFormatKHR surface_fmt = pick_surface_format(physical_device, surface);
    uint32_t                 image_count = caps.minImageCount + 1u;
    if (caps.maxImageCount > 0u && image_count > caps.maxImageCount)
    {
        image_count = caps.maxImageCount;
    }
    VkSwapchainCreateInfoKHR info{};
    info.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface          = surface;
    info.minImageCount    = image_count;
    info.imageFormat      = surface_fmt.format;
    info.imageColorSpace  = surface_fmt.colorSpace;
    info.imageExtent      = extent;
    info.imageArrayLayers = 1u;
    info.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform     = caps.currentTransform;
    info.compositeAlpha   = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode      = VK_PRESENT_MODE_FIFO_KHR;
    info.clipped          = VK_TRUE;
    info.oldSwapchain     = old_swapchain;
    if (vkCreateSwapchainKHR(device, &info, nullptr, &out.handle) != VK_SUCCESS)
    {
        return out;
    }
    out.color_format = surface_fmt.format;
    out.extent       = extent;
    out.views        = create_patch_swapchain_views(device, out.handle, out.color_format);
    out.depth        = create_patch_depth_target(physical_device, device, extent);
    out.render_finished.resize(out.views.images.size(), VK_NULL_HANDLE);
    VkSemaphoreCreateInfo sem{};
    sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    bool sems_ok{!out.render_finished.empty()};
    for (VkSemaphore& finished : out.render_finished)
    {
        if (vkCreateSemaphore(device, &sem, nullptr, &finished) != VK_SUCCESS)
        {
            sems_ok = false;
            break;
        }
    }
    if (!sems_ok || out.views.views.empty() || out.depth.view == VK_NULL_HANDLE)
    {
        destroy_patch_swapchain(device, out);
    }
    return out;
}

void destroy_patch_swapchain(
    VkDevice        device,
    PatchSwapchain& out) noexcept
{
    for (VkSemaphore finished : out.render_finished)
    {
        if (finished != VK_NULL_HANDLE)
        {
            vkDestroySemaphore(device, finished, nullptr);
        }
    }
    out.render_finished.clear();
    destroy_patch_depth_target(device, out.depth);
    destroy_patch_swapchain_views(device, out.views);
    if (out.handle != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(device, out.handle, nullptr);
        out.handle = VK_NULL_HANDLE;
    }
    out.extent = {};
}

VkInstance create_patch_instance(
    const std::vector<const char*>& instance_extensions)
{
    VkApplicationInfo app{};
    app.sType            = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "world_sim";
    app.apiVersion       = VK_API_VERSION_1_3;

    VkInstanceCreateInfo info{};
    info.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo        = &app;
    info.enabledExtensionCount   = static_cast<uint32_t>(instance_extensions.size());
    info.ppEnabledExtensionNames = instance_extensions.data();

    VkInstance instance{VK_NULL_HANDLE};
    return vkCreateInstance(&info, nullptr, &instance) == VK_SUCCESS ? instance : VK_NULL_HANDLE;
}

bool init_patch_device(
    PatchDevice& out,
    VkSurfaceKHR surface)
{
    if (out.instance == VK_NULL_HANDLE || surface == VK_NULL_HANDLE)
    {
        return false;
    }

    uint32_t gpu_count{0u};
    vkEnumeratePhysicalDevices(out.instance, &gpu_count, nullptr);
    std::vector<VkPhysicalDevice> gpus(gpu_count);
    if (gpu_count == 0u ||
        vkEnumeratePhysicalDevices(out.instance, &gpu_count, gpus.data()) != VK_SUCCESS)
    {
        return false;
    }
    for (VkPhysicalDevice gpu : gpus)
    {
        const uint32_t family = find_graphics_present_family(gpu, surface);
        if (family != UINT32_MAX)
        {
            out.physical_device = gpu;
            out.graphics_family = family;
            break;
        }
    }
    if (out.physical_device == VK_NULL_HANDLE)
    {
        return false;
    }
    constexpr float         queue_priority{1.0f};
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = out.graphics_family;
    queue_info.queueCount       = 1u;
    queue_info.pQueuePriorities = &queue_priority;

    VkPhysicalDeviceVulkan13Features vk13{};
    vk13.sType            = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    vk13.synchronization2 = VK_TRUE;
    vk13.dynamicRendering = VK_TRUE;

    constexpr std::array<const char*, 1> device_extensions{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dev_info{};
    dev_info.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dev_info.pNext                   = &vk13;
    dev_info.queueCreateInfoCount    = 1u;
    dev_info.pQueueCreateInfos       = &queue_info;
    dev_info.enabledExtensionCount   = static_cast<uint32_t>(device_extensions.size());
    dev_info.ppEnabledExtensionNames = device_extensions.data();
    if (vkCreateDevice(out.physical_device, &dev_info, nullptr, &out.device) != VK_SUCCESS)
    {
        out.physical_device = VK_NULL_HANDLE;
        out.graphics_family = UINT32_MAX;
        return false;
    }
    vkGetDeviceQueue(out.device, out.graphics_family, 0u, &out.graphics_queue);

    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(out.physical_device, &props);
    std::fprintf(stderr, "GPU: %s (Vulkan %u.%u)\n",
                 props.deviceName,
                 VK_VERSION_MAJOR(props.apiVersion),
                 VK_VERSION_MINOR(props.apiVersion));

    return true;
}

void destroy_patch_device(PatchDevice& out) noexcept
{
    if (out.device != VK_NULL_HANDLE)
    {
        vkDestroyDevice(out.device, nullptr);
        out.device = VK_NULL_HANDLE;
    }
    out.graphics_queue  = VK_NULL_HANDLE;
    out.physical_device = VK_NULL_HANDLE;
    out.graphics_family = UINT32_MAX;
    if (out.instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(out.instance, nullptr);
        out.instance = VK_NULL_HANDLE;
    }
}

bool init_patch_session(
    PatchSession&                   out,
    VkInstance                      instance,
    VkSurfaceKHR                    surface,
    VkExtent2D                      extent,
    const world::render::PatchMesh& mesh,
    const std::filesystem::path&    vert_spv,
    const std::filesystem::path&    frag_spv)
{
    out.surface      = surface;
    out.dev.instance = instance;
    if (!init_patch_device(out.dev, surface))
    {
        return false;
    }
    out.swapchain = create_patch_swapchain(
        out.dev.physical_device, out.dev.device, surface, extent);
    out.commands = create_patch_command_pool(
        out.dev.device, out.dev.graphics_family);
    out.pipeline = create_patch_pipeline(
        out.dev.device, out.swapchain.color_format, vert_spv, frag_spv);
    out.buffers = upload_patch_buffers(
        out.dev.physical_device, out.dev.device, mesh);
    out.sync = create_frame_sync(out.dev.device);
    const bool ok =
        out.swapchain.handle != VK_NULL_HANDLE &&
        out.commands.cmd != VK_NULL_HANDLE &&
        out.pipeline.pipeline != VK_NULL_HANDLE &&
        out.buffers.index_count > 0u &&
        out.sync.in_flight != VK_NULL_HANDLE;
    if (!ok)
    {
        destroy_patch_session(out);
    }
    return ok;
}

bool resize_patch_session(
    PatchSession& session,
    VkExtent2D    new_extent)
{
    if (session.dev.device == VK_NULL_HANDLE ||
        new_extent.width == 0u || new_extent.height == 0u)
    {
        return false;
    }
    vkDeviceWaitIdle(session.dev.device);
    PatchSwapchain old = std::move(session.swapchain);
    session.swapchain  = create_patch_swapchain(
        session.dev.physical_device, session.dev.device,
        session.surface, new_extent, old.handle);
    destroy_patch_swapchain(session.dev.device, old);
    return session.swapchain.handle != VK_NULL_HANDLE;
}

VkResult draw_patch_session(
    const PatchSession&    session,
    const VulkanFramePush& push) noexcept
{
    const PatchFrameTarget target{
        session.dev.device,
        session.dev.graphics_queue,
        session.dev.graphics_queue,
        session.swapchain.handle,
        session.commands.cmd,
        session.swapchain.views.images.data(),
        session.swapchain.views.views.data(),
        session.swapchain.render_finished.data(),
        static_cast<uint32_t>(session.swapchain.views.views.size()),
        session.swapchain.depth.image,
        session.swapchain.depth.view};

    PatchDrawBatch batch{};
    batch.layout        = session.pipeline.layout;
    batch.pipeline      = session.pipeline.pipeline;
    batch.vertex_buffer = session.buffers.vertex.handle;
    batch.index_buffer  = session.buffers.index.handle;
    batch.index_count   = session.buffers.index_count;
    batch.extent        = session.swapchain.extent;
    return draw_and_present_patch(target, session.sync, batch, push);
}

void destroy_patch_session(PatchSession& out) noexcept
{
    if (out.dev.device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(out.dev.device);
        destroy_frame_sync(out.dev.device, out.sync);
        destroy_patch_buffers(out.dev.device, out.buffers);
        destroy_patch_pipeline(out.dev.device, out.pipeline);
        destroy_patch_command_pool(out.dev.device, out.commands);
        destroy_patch_swapchain(out.dev.device, out.swapchain);
    }
    if (out.surface != VK_NULL_HANDLE && out.dev.instance != VK_NULL_HANDLE)
    {
        vkDestroySurfaceKHR(out.dev.instance, out.surface, nullptr);
        out.surface = VK_NULL_HANDLE;
    }
    destroy_patch_device(out.dev);
}

} // namespace world::render::vk
