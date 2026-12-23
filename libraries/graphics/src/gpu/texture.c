/* Textures: sampled textures from bytes (any mip/layer layout of the portable descriptor), RGBA8 image textures and
   render-target attachments. */
#include "gpu.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gpu_texture {
    gpu_resource link;
    WGPUTexture handle;
    WGPUTextureView view, attachment_view; /* attachment_view: mip 0 of a mipmapped attachment, else NULL */
    WGPUTextureFormat format;
    int width, height, depth, mip_levels;
    bool cube, volume, sampled_rgba;
    gpu_target *source;
    uint64_t serial;
};
uint64_t gpu_texture_serial(const gpu_texture *t) { return t ? t->serial : 0; }

static int bytes_per_pixel(gpu_format format) { return format == GPU_RGBA16FLOAT ? 8 : format == GPU_R8UNORM ? 1 : 4; }
static WGPUTextureFormat wgpu_format(gpu_format format) {
    switch (format) {
    case GPU_R8UNORM: return WGPUTextureFormat_R8Unorm;
    case GPU_RGBA16FLOAT: return WGPUTextureFormat_RGBA16Float;
    case GPU_RGBA8UNORM_SRGB: return WGPUTextureFormat_RGBA8UnormSrgb;
    default: return WGPUTextureFormat_RGBA8Unorm;
    }
}

bool gpu_format_parse(const char *name, gpu_format *format) {
    if (strcmp(name, "r8unorm") == 0) *format = GPU_R8UNORM;
    else if (strcmp(name, "rgba8unorm") == 0) *format = GPU_RGBA8UNORM;
    else if (strcmp(name, "rgba8unorm-srgb") == 0) *format = GPU_RGBA8UNORM_SRGB;
    else if (strcmp(name, "rgba16float") == 0) *format = GPU_RGBA16FLOAT;
    else return false;
    return true;
}

size_t gpu_texture_bytes(const gpu_texture_desc *d, char *error, size_t error_size) {
    int largest = d->width > d->height ? d->width : d->height;
    int maximum_mips = 1;
    for (int size = largest; size > 1; size >>= 1) maximum_mips++;
    if (d->width < 1 || d->width > 8192 || d->height < 1 || d->height > 8192 || (d->cube && d->width != d->height) ||
        d->mip_levels < 1 || d->mip_levels > maximum_mips) {
        snprintf(error, error_size, "Invalid texture dimensions, format, dimension or mip count.");
        return 0;
    }
    uint64_t total = 0;
    int layers = d->cube ? 6 : 1;
    for (int mip = 0; mip < d->mip_levels; mip++) {
        uint64_t w = (uint64_t)(d->width >> mip > 1 ? d->width >> mip : 1), h = (uint64_t)(d->height >> mip > 1 ? d->height >> mip : 1);
        total += w * h * (uint64_t)layers * (uint64_t)bytes_per_pixel(d->format);
    }
    if (total > 128u * 1024 * 1024) { snprintf(error, error_size, "Texture data exceeds 128 MiB."); return 0; }
    return (size_t)total;
}

static gpu_texture *create(gpu_device *device, const WGPUTextureDescriptor *descriptor, const WGPUTextureViewDescriptor *view) {
    gpu_texture *t = calloc(1, sizeof *t);
    t->link.next = t->link.previous = &t->link;
    t->serial = gpu_next_serial();
    t->handle = wgpuDeviceCreateTexture(gpu_device_handle(device), descriptor);
    if (!t->handle) { free(t); return NULL; }
    t->view = wgpuTextureCreateView(t->handle, view);
    t->width = (int)descriptor->size.width;
    t->height = (int)descriptor->size.height;
    t->depth = descriptor->dimension == WGPUTextureDimension_3D ? (int)descriptor->size.depthOrArrayLayers : 1;
    t->volume = descriptor->dimension == WGPUTextureDimension_3D;
    t->format = descriptor->format;
    t->mip_levels = (int)descriptor->mipLevelCount;
    gpu_device_link(device, &t->link, GPU_TEXTURE);
    return t;
}

gpu_texture *gpu_texture_create(gpu_device *device, const gpu_texture_desc *d, const uint8_t *bytes, char *error, size_t error_size) {
    if (!gpu_texture_bytes(d, error, error_size)) return NULL;
    int layers = d->cube ? 6 : 1, pixel = bytes_per_pixel(d->format);
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.dimension = WGPUTextureDimension_2D;
    descriptor.size.width = (uint32_t)d->width; descriptor.size.height = (uint32_t)d->height;
    descriptor.size.depthOrArrayLayers = (uint32_t)layers;
    descriptor.format = wgpu_format(d->format);
    descriptor.mipLevelCount = (uint32_t)d->mip_levels;
    descriptor.sampleCount = 1;
    descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    WGPUTextureViewDescriptor view = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    view.format = descriptor.format;
    view.dimension = d->cube ? WGPUTextureViewDimension_Cube : WGPUTextureViewDimension_2D;
    view.mipLevelCount = descriptor.mipLevelCount;
    view.arrayLayerCount = (uint32_t)layers;
    view.aspect = WGPUTextureAspect_All;
    gpu_texture *t = create(device, &descriptor, &view);
    if (!t) { snprintf(error, error_size, "wgpu texture creation failed."); return NULL; }
    t->cube = d->cube;
    size_t offset = 0;
    for (int mip = 0; mip < d->mip_levels; mip++) {
        uint32_t w = (uint32_t)(d->width >> mip > 1 ? d->width >> mip : 1), h = (uint32_t)(d->height >> mip > 1 ? d->height >> mip : 1);
        size_t size = (size_t)w * h * (size_t)layers * (size_t)pixel;
        WGPUTexelCopyTextureInfo copy = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        copy.texture = t->handle; copy.mipLevel = (uint32_t)mip; copy.aspect = WGPUTextureAspect_All;
        WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        layout.bytesPerRow = w * (uint32_t)pixel; layout.rowsPerImage = h;
        WGPUExtent3D extent = {w, h, (uint32_t)layers};
        wgpuQueueWriteTexture(gpu_device_queue(device), &copy, bytes + offset, size, &layout, &extent);
        offset += size;
        gpu_counters.texture_writes++; gpu_counters.texture_write_bytes += size;
    }
    const char *failure = gpu_device_take_error(device);
    if (failure) { snprintf(error, error_size, "%s", failure); gpu_texture_free(t); return NULL; }
    return t;
}

gpu_texture *gpu_texture_rgba(gpu_device *device, int width, int height) {
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.dimension = WGPUTextureDimension_2D;
    descriptor.size.width = (uint32_t)width; descriptor.size.height = (uint32_t)height; descriptor.size.depthOrArrayLayers = 1;
    descriptor.format = WGPUTextureFormat_RGBA8Unorm;
    descriptor.mipLevelCount = 1; descriptor.sampleCount = 1;
    descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    gpu_texture *t = create(device, &descriptor, NULL);
    if (t) t->sampled_rgba = true;
    return t;
}

bool gpu_target_format_parse(const char *name, WGPUTextureFormat *format) {
    static const struct { const char *name; WGPUTextureFormat format; } formats[] = {
        {"rgba8unorm", WGPUTextureFormat_RGBA8Unorm}, {"rgba16float", WGPUTextureFormat_RGBA16Float},
        {"r16float", WGPUTextureFormat_R16Float}, {"r32float", WGPUTextureFormat_R32Float}, {"rgba32float", WGPUTextureFormat_RGBA32Float},
    };
    for (size_t i = 0; i < sizeof formats / sizeof *formats; i++)
        if (strcmp(name, formats[i].name) == 0) { *format = formats[i].format; return true; }
    return false;
}

gpu_texture *gpu_texture_attachment(gpu_device *device, int width, int height, WGPUTextureFormat format, uint32_t samples, int mip_levels) {
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.dimension = WGPUTextureDimension_2D;
    descriptor.size.width = (uint32_t)width; descriptor.size.height = (uint32_t)height; descriptor.size.depthOrArrayLayers = 1;
    descriptor.format = format;
    descriptor.mipLevelCount = (uint32_t)mip_levels; descriptor.sampleCount = samples;
    descriptor.usage = WGPUTextureUsage_RenderAttachment;
    bool color = format != WGPUTextureFormat_Depth24PlusStencil8;
    if (samples == 1 && color) descriptor.usage |= WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst;
    /* Compute shaders write these formats as storage textures (WebGPU core allows storage for exactly them). */
    if (samples == 1 && color && mip_levels == 1 && gpu_format_storage(format)) descriptor.usage |= WGPUTextureUsage_StorageBinding;
    gpu_texture *t = create(device, &descriptor, NULL);
    if (t && mip_levels > 1) {
        WGPUTextureViewDescriptor view = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        view.format = format; view.dimension = WGPUTextureViewDimension_2D;
        view.mipLevelCount = 1; view.arrayLayerCount = 1; view.aspect = WGPUTextureAspect_All;
        t->attachment_view = wgpuTextureCreateView(t->handle, &view);
    }
    return t;
}

bool gpu_format_storage(WGPUTextureFormat format) {
    return format == WGPUTextureFormat_RGBA8Unorm || format == WGPUTextureFormat_RGBA16Float || format == WGPUTextureFormat_R32Float ||
           format == WGPUTextureFormat_RGBA32Float;
}

/* A 3D texture for compute work (written as a storage texture, sampled as texture_3d<f32>); zero-filled. */
gpu_texture *gpu_texture_volume(gpu_device *device, int width, int height, int depth, WGPUTextureFormat format, char *error, size_t error_size) {
    if (width < 1 || height < 1 || depth < 1 || width > 2048 || height > 2048 || depth > 2048) {
        snprintf(error, error_size, "Volume sizes must be 1..2048."); return NULL;
    }
    if (!gpu_format_storage(format)) { snprintf(error, error_size, "Volume format must be rgba8unorm, rgba16float, r32float or rgba32float."); return NULL; }
    uint64_t bytes = (uint64_t)width * height * depth * (format == WGPUTextureFormat_RGBA32Float ? 16 : format == WGPUTextureFormat_RGBA16Float ? 8 : 4);
    if (bytes > 512u * 1024 * 1024) { snprintf(error, error_size, "Volume exceeds 512 MiB."); return NULL; }
    WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
    descriptor.dimension = WGPUTextureDimension_3D;
    descriptor.size.width = (uint32_t)width; descriptor.size.height = (uint32_t)height; descriptor.size.depthOrArrayLayers = (uint32_t)depth;
    descriptor.format = format; descriptor.mipLevelCount = 1; descriptor.sampleCount = 1;
    descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    gpu_texture *t = create(device, &descriptor, NULL);
    if (!t) { snprintf(error, error_size, "wgpu volume creation failed."); return NULL; }
    const char *failure = gpu_device_take_error(device);
    if (failure) { snprintf(error, error_size, "%s", failure); gpu_texture_free(t); return NULL; }
    return t;
}
int gpu_texture_depth(const gpu_texture *t) { return t->depth; }
bool gpu_texture_volume_kind(const gpu_texture *t) { return t->volume; }

bool gpu_format_filterable(WGPUTextureFormat format) {
    return format != WGPUTextureFormat_R32Float && format != WGPUTextureFormat_RGBA32Float;
}

/* Each mip is the previous one drawn at half size through the device's linear sampler: a 2x2 box filter. */
bool gpu_texture_generate_mipmaps(gpu_texture *t) {
    if (!gpu_format_filterable(t->format)) return false;
    if (!t->handle || t->mip_levels < 2) return true;
    gpu_device *device = t->link.device;
    if (t->source) gpu_target_flush(t->source);
    WGPUTextureView previous = t->attachment_view;
    for (int level = 1; level < t->mip_levels; level++) {
        WGPUTextureViewDescriptor descriptor = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        descriptor.format = t->format; descriptor.dimension = WGPUTextureViewDimension_2D;
        descriptor.baseMipLevel = (uint32_t)level; descriptor.mipLevelCount = 1; descriptor.arrayLayerCount = 1;
        descriptor.aspect = WGPUTextureAspect_All;
        WGPUTextureView view = wgpuTextureCreateView(t->handle, &descriptor);
        gpu_device_blit(device, previous, view, t->format, 1);
        if (previous != t->attachment_view) wgpuTextureViewRelease(previous);
        previous = view;
    }
    if (previous != t->attachment_view) wgpuTextureViewRelease(previous);
    return true;
}

static void write_rgba(gpu_texture *t, const uint8_t *rgba, int x, int y, int width, int height) {
    WGPUTexelCopyTextureInfo copy = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    copy.texture = t->handle; copy.aspect = WGPUTextureAspect_All;
    copy.origin.x = (uint32_t)x; copy.origin.y = (uint32_t)y;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = (uint32_t)width * 4; layout.rowsPerImage = (uint32_t)height;
    WGPUExtent3D extent = {(uint32_t)width, (uint32_t)height, 1};
    size_t size = (size_t)width * (size_t)height * 4;
    wgpuQueueWriteTexture(gpu_device_queue(t->link.device), &copy, rgba, size, &layout, &extent);
    gpu_counters.texture_writes++; gpu_counters.texture_write_bytes += size;
}

void gpu_texture_upload(gpu_texture *t, const uint8_t *rgba, bool unused) {
    if (!t->handle) return;
    /* Queue writes run before the next submission: submit recorded draws first so they keep the old pixels. */
    if (!unused) gpu_device_flush(t->link.device);
    write_rgba(t, rgba, 0, 0, t->width, t->height);
}

bool gpu_texture_write(gpu_texture *t, const uint8_t *rgba, int x, int y, int width, int height) {
    if (!t->handle || t->format != WGPUTextureFormat_RGBA8Unorm || t->cube || t->volume) return false;
    if (x < 0 || y < 0 || width < 1 || height < 1 || width > t->width - x || height > t->height - y) return false;
    gpu_device_flush(t->link.device);
    write_rgba(t, rgba, x, y, width, height);
    return true;
}

void gpu_texture_release_handles(gpu_texture *t) {
    if (t->handle) gpu_note_release();
    if (t->view) wgpuTextureViewRelease(t->view);
    if (t->attachment_view) wgpuTextureViewRelease(t->attachment_view);
    if (t->handle) wgpuTextureRelease(t->handle);
    t->view = NULL; t->attachment_view = NULL; t->handle = NULL;
}

void gpu_texture_free(gpu_texture *t) {
    if (!t) return;
    if (t->link.device && !gpu_device_disposed(t->link.device) && t->handle) gpu_device_flush(t->link.device);
    gpu_texture_release_handles(t);
    gpu_device_unlink(&t->link);
    free(t);
}

bool gpu_texture_released(const gpu_texture *t) { return !t || !t->handle; }
int gpu_texture_width(const gpu_texture *t) { return t->width; }
int gpu_texture_height(const gpu_texture *t) { return t->height; }
bool gpu_texture_cube(const gpu_texture *t) { return t->cube; }
WGPUTextureFormat gpu_texture_format(const gpu_texture *t) { return t->format; }
WGPUTextureView gpu_texture_view(const gpu_texture *t) { return t->view; }
WGPUTextureView gpu_texture_attachment_view(const gpu_texture *t) { return t->attachment_view ? t->attachment_view : t->view; }
int gpu_texture_mip_levels(const gpu_texture *t) { return t->mip_levels; }
WGPUTexture gpu_texture_handle(const gpu_texture *t) { return t->handle; }
gpu_device *gpu_texture_device(const gpu_texture *t) { return t->link.device; }
gpu_target *gpu_texture_source(const gpu_texture *t) { return t->source; }
void gpu_texture_set_source(gpu_texture *t, gpu_target *target) { t->source = target; }
