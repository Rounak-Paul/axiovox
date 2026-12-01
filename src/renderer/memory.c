#include "memory.h"
#include <string.h>
uint32_t ax_memory_type(VkPhysicalDevice physical, uint32_t bits, VkMemoryPropertyFlags required)
{
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & required) == required) return i;
    return UINT32_MAX;
}
bool ax_buffer_create(AxRenderer *r, AxBuffer *buffer, VkDeviceSize size, VkBufferUsageFlags usage, bool mapped)
{
    *buffer = (AxBuffer){0};
    VkBufferCreateInfo create = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateBuffer(r->device, &create, NULL, &buffer->handle) != VK_SUCCESS) goto fail;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(r->device, buffer->handle, &requirements);
    uint32_t type = ax_memory_type(r->physical, requirements.memoryTypeBits, mapped ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) goto fail;
    VkMemoryAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = requirements.size, .memoryTypeIndex = type};
    if (vkAllocateMemory(r->device, &alloc, NULL, &buffer->memory) != VK_SUCCESS || vkBindBufferMemory(r->device, buffer->handle, buffer->memory, 0) != VK_SUCCESS) goto fail;
    if (mapped && vkMapMemory(r->device, buffer->memory, 0, size, 0, &buffer->mapped) != VK_SUCCESS) goto fail;
    return true;
fail:
    ax_buffer_destroy(r, buffer);
    return false;
}
void ax_buffer_destroy(AxRenderer *r, AxBuffer *buffer)
{
    if (buffer->mapped) vkUnmapMemory(r->device, buffer->memory);
    if (buffer->handle) vkDestroyBuffer(r->device, buffer->handle, NULL);
    if (buffer->memory) vkFreeMemory(r->device, buffer->memory, NULL);
    *buffer = (AxBuffer){0};
}
/** Allocates and begins a one-shot transfer command buffer; command stays NULL if allocation fails. */
static bool begin_transfer(AxRenderer *r, VkCommandBuffer *command)
{
    VkCommandBufferAllocateInfo alloc = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = r->command_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    if (vkAllocateCommandBuffers(r->device, &alloc, command) != VK_SUCCESS) { *command = VK_NULL_HANDLE; return false; }
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    return vkBeginCommandBuffer(*command, &begin) == VK_SUCCESS;
}
/** Ends, submits and waits for a recorded transfer. */
static bool submit_transfer(AxRenderer *r, VkCommandBuffer command)
{
    if (vkEndCommandBuffer(command) != VK_SUCCESS) return false;
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &command};
    return vkQueueSubmit(r->graphics_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS && vkQueueWaitIdle(r->graphics_queue) == VK_SUCCESS;
}
bool ax_buffer_upload(AxRenderer *r, AxBuffer *buffer, const void *data, VkDeviceSize size, VkBufferUsageFlags usage)
{
    *buffer = (AxBuffer){0};
    if (!r || !r->device || !data || !size) return false;
    AxBuffer staging = {0};
    VkCommandBuffer command = VK_NULL_HANDLE;
    bool success = false;
    if (!ax_buffer_create(r, &staging, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true) ||
        !ax_buffer_create(r, buffer, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false)) goto cleanup;
    memcpy(staging.mapped, data, (size_t)size);
    if (!begin_transfer(r, &command)) goto cleanup;
    VkBufferCopy copy = {0, 0, size};
    vkCmdCopyBuffer(command, staging.handle, buffer->handle, 1, &copy);
    VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0, 1, &barrier, 0, NULL, 0, NULL);
    success = submit_transfer(r, command);
cleanup:
    if (command) vkFreeCommandBuffers(r->device, r->command_pool, 1, &command);
    ax_buffer_destroy(r, &staging);
    if (!success) ax_buffer_destroy(r, buffer);
    return success;
}
void ax_texture_destroy(AxRenderer *r, AxTexture *texture)
{
    if (texture->view) vkDestroyImageView(r->device, texture->view, NULL);
    if (texture->image) vkDestroyImage(r->device, texture->image, NULL);
    if (texture->memory) vkFreeMemory(r->device, texture->memory, NULL);
    *texture = (AxTexture){0};
}
bool ax_texture_upload(AxRenderer *r, AxTexture *texture, uint32_t size, uint32_t layers, uint32_t levels, const uint32_t *texels)
{
    *texture = (AxTexture){0};
    if (!r || !r->device || !texels || !layers || !levels || levels > 16 || !(size >> (levels - 1))) return false;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(r->physical, &properties);
    if (size > properties.limits.maxImageDimension2D || layers > properties.limits.maxImageArrayLayers) return false;
    VkBufferImageCopy copies[16];
    VkDeviceSize bytes = 0;
    for (uint32_t level = 0; level < levels; ++level) {
        uint32_t side = size >> level;
        copies[level] = (VkBufferImageCopy){.bufferOffset = bytes,
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, layers}, .imageExtent = {side, side, 1}};
        bytes += (VkDeviceSize)side * side * layers * sizeof(*texels);
    }
    AxBuffer staging = {0};
    VkCommandBuffer command = VK_NULL_HANDLE;
    bool success = false;
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {size, size, 1}, .mipLevels = levels, .arrayLayers = layers, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateImage(r->device, &image, NULL, &texture->image) != VK_SUCCESS) goto cleanup;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(r->device, texture->image, &requirements);
    uint32_t type = ax_memory_type(r->physical, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) goto cleanup;
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = requirements.size, .memoryTypeIndex = type};
    if (vkAllocateMemory(r->device, &allocation, NULL, &texture->memory) != VK_SUCCESS ||
        vkBindImageMemory(r->device, texture->image, texture->memory, 0) != VK_SUCCESS) goto cleanup;
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = texture->image, .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
        .format = image.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, layers}};
    if (vkCreateImageView(r->device, &view, NULL, &texture->view) != VK_SUCCESS ||
        !ax_buffer_create(r, &staging, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true)) goto cleanup;
    memcpy(staging.mapped, texels, (size_t)bytes);
    if (!begin_transfer(r, &command)) goto cleanup;
    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = texture->image,
        .subresourceRange = view.subresourceRange};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
    vkCmdCopyBufferToImage(command, staging.handle, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, levels, copies);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
    success = submit_transfer(r, command);
cleanup:
    if (command) vkFreeCommandBuffers(r->device, r->command_pool, 1, &command);
    ax_buffer_destroy(r, &staging);
    if (!success) ax_texture_destroy(r, texture);
    return success;
}
