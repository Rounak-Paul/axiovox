#pragma once
#include "renderer.h"
typedef struct { VkBuffer handle; VkDeviceMemory memory; void *mapped; } AxBuffer;
/** Finds a memory type matching required flags; UINT32_MAX if none exists. */
uint32_t ax_memory_type(VkPhysicalDevice physical, uint32_t bits, VkMemoryPropertyFlags required);
/** Allocates/binds a buffer and optionally maps host-coherent memory; cleans up on failure. */
bool ax_buffer_create(AxRenderer *renderer, AxBuffer *buffer, VkDeviceSize size, VkBufferUsageFlags usage, bool mapped);
/** Unmaps and frees an owned buffer; accepts zero state. */
void ax_buffer_destroy(AxRenderer *renderer, AxBuffer *buffer);
/**
 * Creates a device-local buffer and fills it through a staging copy, waiting for completion.
 * @param usage Final usage flags; transfer destination is added automatically.
 * @param data,size Source bytes; size must be non-zero.
 */
bool ax_buffer_upload(AxRenderer *renderer, AxBuffer *buffer, const void *data, VkDeviceSize size, VkBufferUsageFlags usage);
/** Sampled RGBA8 2D array image with its view over every level and layer. */
typedef struct { VkImage image; VkDeviceMemory memory; VkImageView view; } AxTexture;
/**
 * Creates a device-local texture array and fills every mip level through a staging copy, waiting for completion.
 * @param size Level 0 edge in texels; size>>(levels-1) must be non-zero.
 * @param texels Tightly packed by level, then layer, then row.
 */
bool ax_texture_upload(AxRenderer *renderer, AxTexture *texture, uint32_t size, uint32_t layers, uint32_t levels, const uint32_t *texels);
/** Frees an owned texture; accepts zero state. The device must no longer use it. */
void ax_texture_destroy(AxRenderer *renderer, AxTexture *texture);
