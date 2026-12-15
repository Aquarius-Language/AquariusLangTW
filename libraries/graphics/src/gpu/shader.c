/* WGSL shaders: the UserUniforms layout (group 1), named textures, samplers and storage buffers (group 2), validation
   through an error scope, and the render pipelines each shader needs (cached by state).

   Group 2: textures at bindings 0..7 and 18..31, the linear clamp-to-edge sampler at 8, the linear repeating sampler
   (mipmapped, 8x anisotropic) at 16 when the shader declares it, read-only storage buffers at 9..15 and 32..39 (more than
   8 in one stage where the adapter allows it).

   Compute shaders (gpu_compute_create: one source with cs_main) use the same groups 1 and 2, and may also declare
   read_write storage buffers at 9..15 and 32..39, storage textures (texture_storage_2d / texture_storage_3d with rgba8unorm,
   rgba16float, r32float or rgba32float, write or read_write) and 3D textures (texture_3d<f32>, also allowed in render
   shaders) at the texture bindings. Group 0 is empty for them.

   A texture the shader only reads texel by texel (textureLoad, textureDimensions, textureNumLevels, textureNumLayers)
   is declared unfilterable, so every format binds to it, 32-bit float ones included. Any other use (sampling) needs a
   filterable format; r32float and rgba32float are not filterable on every GPU, so binding one there fails with an
   error, and every target behaves the same. */
#include "gpu.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FIELD_F32, FIELD_I32, FIELD_U32, FIELD_VECTOR, FIELD_MATRIX, FIELD_MATRIX3, FIELD_ARRAY };
#define TEXTURE_SLOTS 22
#define GROUP_CACHE 128
typedef struct uniform_field { char name[64]; int offset, count, type; } uniform_field;
/* dim: 0 2D, 1 cube, 2 3D. storage: a storage texture (compute), written (and read when read_write). */
typedef struct texture_field { char name[64]; int binding, dim; bool cube, filtered, storage, read_write; WGPUTextureFormat storage_format; gpu_texture *texture; } texture_field;
typedef struct buffer_field { char name[64]; int binding; bool writable; gpu_buffer *buffer; } buffer_field;
typedef struct pipeline_entry {
    int mode, blend, depth, stencil, cull, colors; uint32_t samples; WGPUTextureFormat format; bool vertex_buffer;
    WGPURenderPipeline pipeline;
} pipeline_entry;

struct gpu_shader {
    gpu_resource link;
    WGPUShaderModule vertex, fragment;
    WGPUBindGroupLayout texture_layout;
    WGPUPipelineLayout pipeline_layout;
    WGPUSampler texture_sampler, repeat_sampler;
    bool repeating;                     /* declares the repeating sampler (binding 16) */
    uniform_field fields[128]; int field_count;
    texture_field textures[TEXTURE_SLOTS]; int texture_count;
    buffer_field buffers[15]; int buffer_count;
    uint8_t user[GPU_USER_BYTES];
    int version, user_version;
    uint32_t user_offset, user_generation;
    WGPUBindGroup ring_group;           /* compute shaders: their group 1 over the device's uniform ring */
    /* Group 2 for bindings used before: draw loops switch a shader between the same few sets of buffers and textures
       every frame. Keyed by serial numbers (and buffer lengths); oldest first out. */
    struct { uint64_t key[(TEXTURE_SLOTS + 17) * 2]; int length; WGPUBindGroup group; } group_cache[GROUP_CACHE];
    int group_cache_count, group_cache_next;
    uint64_t group_cache_generation;
    WGPUBuffer user_buffer;
    WGPUBindGroup user_group, texture_group;
    pipeline_entry *pipelines; size_t pipeline_count, pipeline_capacity;
    /* compute shaders */
    bool compute;
    WGPUShaderModule compute_module;
    WGPUComputePipeline compute_pipeline;
    WGPUBindGroupLayout empty_layout, user_layout;   /* group 0 (empty) and a compute-visible group 1 */
    WGPUBindGroup empty_group;
    bool released;
    /* creation */
    gpu_shader_done done; void *done_data;
    volatile bool validated;
    bool waiting, failed;
    char failure[1536];
};

/* ---- Source scanning ---- */

/* The source without comments. */
static char *strip_comments(const char *source) {
    size_t n = strlen(source);
    char *out = malloc(n + 1), *o = out;
    for (size_t i = 0; i < n;) {
        if (source[i] == '/' && source[i + 1] == '*') {
            const char *end = strstr(source + i + 2, "*/");
            i = end ? (size_t)(end - source) + 2 : n;
        } else if (source[i] == '/' && source[i + 1] == '/') {
            while (i < n && source[i] != '\n' && source[i] != '\r') i++;
        } else *o++ = source[i++];
    }
    *o = 0;
    return out;
}

static const char *skip_space(const char *p) { while (isspace((unsigned char)*p)) p++; return p; }
/* Keep UTF-8 identifier bytes together; the WGSL compiler validates the identifier's Unicode characters. */
static bool word_char(char c) { return (unsigned char)c >= 0x80 || isalnum((unsigned char)c) || c == '_'; }
static const char *identifier(const char *p, char *out, size_t size) {
    size_t n = 0;
    while (word_char(*p)) { if (n + 1 < size) out[n++] = *p; p++; }
    out[n] = 0;
    return p;
}
static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = 0;
    return s;
}
static void remove_space(char *s) {
    char *o = s;
    for (; *s; s++) if (!isspace((unsigned char)*s)) *o++ = *s;
    *o = 0;
}

static bool parse_uniforms(gpu_shader *s, const char *source, char *error, size_t error_size) {
    const char *p = source;
    while ((p = strstr(p, "struct")) != NULL) {
        if (p != source && word_char(p[-1])) { p += 6; continue; }
        const char *q = p + 6;
        if (!isspace((unsigned char)*q)) { p = q; continue; }
        char name[64];
        q = identifier(skip_space(q), name, sizeof name);
        q = skip_space(q);
        if (strcmp(name, "UserUniforms") != 0 || *q != '{') { p = q; continue; }
        const char *end = strchr(q + 1, '}');
        if (!end) return true; /* no complete declaration: the compiler reports it */
        size_t length = (size_t)(end - q - 1);
        char *body = malloc(length + 1);
        memcpy(body, q + 1, length);
        body[length] = 0;
        int offset = 0;
        bool ok = true;
        /* Fields end at commas outside <...> (array<vec4<f32>, 8> holds one). */
        int depth = 0;
        for (char *c = body; *c; c++) {
            if (*c == '<') depth++;
            else if (*c == '>') depth--;
            else if (*c == ',' && depth == 0) *c = ';';
        }
        for (char *field = strtok(body, ";"); field && ok; field = strtok(NULL, ";")) {
            char *f = trim(field);
            if (!*f) continue;
            char field_name[64], type[64];
            const char *r = identifier(f, field_name, sizeof field_name);
            r = skip_space(r);
            ok = *field_name && *r == ':';
            if (ok) {
                snprintf(type, sizeof type, "%s", r + 1);
                remove_space(type);
                char *t = type;
                int count = 0, kind = 0, elements = 0;
                char closing[4] = {0};
                if (strcmp(t, "f32") == 0) { count = 1; kind = FIELD_F32; }
                else if (strcmp(t, "i32") == 0) { count = 1; kind = FIELD_I32; }
                else if (strcmp(t, "u32") == 0) { count = 1; kind = FIELD_U32; }
                else if (strcmp(t, "vec2<f32>") == 0) { count = 2; kind = FIELD_VECTOR; }
                else if (strcmp(t, "vec3<f32>") == 0) { count = 3; kind = FIELD_VECTOR; }
                else if (strcmp(t, "vec4<f32>") == 0) { count = 4; kind = FIELD_VECTOR; }
                else if (strcmp(t, "mat4x4<f32>") == 0) { count = 16; kind = FIELD_MATRIX; }
                else if (strcmp(t, "mat3x3<f32>") == 0) { count = 12; kind = FIELD_MATRIX3; }
                else if (sscanf(t, "array<vec4<f32>,%d%3s", &elements, closing) == 2 && strcmp(closing, ">") == 0 && elements > 0 && elements <= 256) {
                    count = 4 * elements; kind = FIELD_ARRAY;
                }
                ok = count > 0;
                if (ok) {
                    int alignment = count == 1 ? 4 : count == 2 ? 8 : 16;
                    offset = (offset + alignment - 1) / alignment * alignment;
                    bool duplicate = false;
                    for (int i = 0; i < s->field_count; i++) if (strcmp(s->fields[i].name, field_name) == 0) duplicate = true;
                    if (offset + count * 4 > GPU_USER_BYTES || duplicate || s->field_count == 128) {
                        snprintf(error, error_size, "Duplicate or oversized UserUniforms field.");
                        free(body);
                        return false;
                    }
                    uniform_field *u = &s->fields[s->field_count++];
                    snprintf(u->name, sizeof u->name, "%s", field_name);
                    u->offset = offset; u->count = count; u->type = kind;
                    offset += count * 4;
                }
            }
        }
        free(body);
        if (!ok) { snprintf(error, error_size, "UserUniforms supports f32, i32, u32, vec2/3/4<f32>, mat3x3<f32>, mat4x4<f32> and array<vec4<f32>, N> fields."); return false; }
        return true;
    }
    return true;
}

/* Parses "@group(N)" or "@binding(N)" at p; returns the end or NULL. */
static const char *attribute(const char *p, bool *is_group, int *number) {
    if (*p != '@') return NULL;
    p++;
    if (strncmp(p, "group", 5) == 0 && !word_char(p[5])) { *is_group = true; p += 5; }
    else if (strncmp(p, "binding", 7) == 0 && !word_char(p[7])) { *is_group = false; p += 7; }
    else return NULL;
    p = skip_space(p);
    if (*p != '(') return NULL;
    p = skip_space(p + 1);
    if (!isdigit((unsigned char)*p)) return NULL;
    long n = 0;
    while (isdigit((unsigned char)*p)) { n = n * 10 + (*p - '0'); if (n > 1000000) n = 1000000; p++; }
    p = skip_space(p);
    if (*p != ')') return NULL;
    *number = (int)n;
    return p + 1;
}

/* Whether `name` is used other than as the first argument of a texel read (textureLoad and the size queries). */
static bool sampled(const char *source, const char *name) {
    static const char *const reads[] = {"textureLoad", "textureDimensions", "textureNumLevels", "textureNumLayers"};
    size_t length = strlen(name);
    for (const char *p = strstr(source, name); p; p = strstr(p + 1, name)) {
        if ((p != source && (word_char(p[-1]) || p[-1] == '.')) || word_char(p[length])) continue;
        const char *before = p;
        while (before > source && isspace((unsigned char)before[-1])) before--;
        if (before - source >= 3 && strncmp(before - 3, "var", 3) == 0 && (before - 3 == source || !word_char(before[-4]))) continue;
        const char *after = skip_space(p + length);
        bool read = false;
        if (before > source && before[-1] == '(' && (*after == ',' || *after == ')')) {
            const char *end = before - 1;
            while (end > source && isspace((unsigned char)end[-1])) end--;
            const char *start = end;
            while (start > source && word_char(start[-1])) start--;
            for (size_t i = 0; i < sizeof reads / sizeof *reads; i++)
                if ((size_t)(end - start) == strlen(reads[i]) && strncmp(start, reads[i], strlen(reads[i])) == 0) read = true;
        }
        if (!read) return true;
    }
    return false;
}


static bool parse_bindings(gpu_shader *s, const char *source, char *error, size_t error_size) {
    bool used[64] = {0};
    for (const char *p = strchr(source, '@'); p; p = strchr(p + 1, '@')) {
        bool first_group, second_group;
        int first, second;
        const char *q = attribute(p, &first_group, &first);
        if (!q) continue;
        q = skip_space(q);
        q = attribute(q, &second_group, &second);
        if (!q || first_group == second_group) continue;
        q = skip_space(q);
        if (strncmp(q, "var", 3) != 0 || word_char(q[3])) continue;
        q += 3;
        int group = first_group ? first : second, binding = first_group ? second : first;
        const char *after = skip_space(q);
        if (*after == '<') {
            const char *close = strchr(after, '>');
            if (!close) continue;
            char space[64];
            size_t n = (size_t)(close - after - 1) < sizeof space - 1 ? (size_t)(close - after - 1) : sizeof space - 1;
            memcpy(space, after + 1, n); space[n] = 0;
            remove_space(space);
            char name[64];
            const char *r = identifier(skip_space(close + 1), name, sizeof name);
            if (!*name || *skip_space(r) != ':') continue;
            if (group != 2) continue;
            bool writable = strcmp(space, "storage,read_write") == 0;
            /* read_write also in render shaders: those buffers are visible to the fragment stage only (atomics into
               per-pixel buffers, as a visibility buffer's hardware path does); the vertex stage cannot write storage. */
            if (!((binding >= 9 && binding <= 15) || (binding >= 32 && binding <= 39)) || (strcmp(space, "storage") != 0 && strcmp(space, "storage,read") != 0 && !writable)) {
                snprintf(error, error_size, "Group 2 storage buffers must be var<storage, read> or var<storage, read_write> at bindings 9..15 and 32..39.");
                return false;
            }
            /* The vertex and fragment sources are joined: a buffer both stages declare (same binding, same name) is one. */
            bool again = false;
            for (int i = 0; i < s->buffer_count; i++) if (s->buffers[i].binding == binding && strcmp(s->buffers[i].name, name) == 0) again = true;
            if (again) continue;
            if (used[binding]) { snprintf(error, error_size, "Duplicate texture group binding."); return false; }
            used[binding] = true;
            for (int i = 0; i < s->buffer_count; i++)
                if (strcmp(s->buffers[i].name, name) == 0) { snprintf(error, error_size, "Duplicate storage buffer name."); return false; }
            buffer_field *b = &s->buffers[s->buffer_count++];
            snprintf(b->name, sizeof b->name, "%s", name);
            b->binding = binding; b->writable = writable;
        } else if (after != q) {
            char name[64];
            const char *r = identifier(after, name, sizeof name);
            r = skip_space(r);
            if (!*name || *r != ':') continue;
            const char *semicolon = strchr(r + 1, ';');
            if (!semicolon) continue;
            char type[128];
            size_t n = (size_t)(semicolon - r - 1) < sizeof type - 1 ? (size_t)(semicolon - r - 1) : sizeof type - 1;
            memcpy(type, r + 1, n); type[n] = 0;
            remove_space(type);
            if (group != 2) continue;
            /* Declared by both stages (same binding and name, or the same sampler): one binding. */
            if (binding < 64 && used[binding]) {
                bool again = (binding == 8 || binding == 16) && strcmp(type, "sampler") == 0;
                for (int i = 0; i < s->texture_count; i++) if (s->textures[i].binding == binding && strcmp(s->textures[i].name, name) == 0) again = true;
                if (again) continue;
            }
            if (binding < 64 && used[binding]) { snprintf(error, error_size, "Duplicate texture group binding."); return false; }
            if (binding < 64) used[binding] = true;
            if (binding == 8 && strcmp(type, "sampler") == 0) continue;
            if (binding == 16 && strcmp(type, "sampler") == 0) { s->repeating = true; continue; }
            bool cube = strcmp(type, "texture_cube<f32>") == 0;
            int dim = cube ? 1 : strcmp(type, "texture_3d<f32>") == 0 ? 2 : 0;
            bool storage = false, read_write = false;
            WGPUTextureFormat storage_format = WGPUTextureFormat_Undefined;
            if (strncmp(type, "texture_storage_2d<", 19) == 0 || strncmp(type, "texture_storage_3d<", 19) == 0) {
                if (!s->compute) { snprintf(error, error_size, "Storage textures are for compute shaders."); return false; }
                storage = true; dim = type[16] == '3' ? 2 : 0;
                char inner[64];
                const char *open = type + 19, *close = strchr(open, '>');
                size_t m = close ? (size_t)(close - open) : 0;
                if (m >= sizeof inner) m = sizeof inner - 1;
                memcpy(inner, open, m); inner[m] = 0;
                char *comma = strchr(inner, ',');
                const char *access = comma ? comma + 1 : "write";
                if (comma) *comma = 0;
                if (strcmp(inner, "rgba8unorm") == 0) storage_format = WGPUTextureFormat_RGBA8Unorm;
                else if (strcmp(inner, "rgba16float") == 0) storage_format = WGPUTextureFormat_RGBA16Float;
                else if (strcmp(inner, "r32float") == 0) storage_format = WGPUTextureFormat_R32Float;
                else if (strcmp(inner, "rgba32float") == 0) storage_format = WGPUTextureFormat_RGBA32Float;
                else { snprintf(error, error_size, "Storage texture %s: format must be rgba8unorm, rgba16float, r32float or rgba32float.", name); return false; }
                if (strcmp(access, "write") == 0) read_write = false;
                else if (strcmp(access, "read_write") == 0) read_write = true;
                else { snprintf(error, error_size, "Storage texture %s: access must be write or read_write.", name); return false; }
            }
            if (binding < 0 || (binding > 7 && binding < 18) || binding > 31 || (!cube && !storage && dim != 2 && strcmp(type, "texture_2d<f32>") != 0)) {
                snprintf(error, error_size, "Group 2 supports 2D, cube and 3D float textures (and storage textures in compute shaders) at 0..7 and 18..31 and samplers at 8 and 16.");
                return false;
            }
            for (int i = 0; i < s->texture_count; i++)
                if (strcmp(s->textures[i].name, name) == 0) { snprintf(error, error_size, "Duplicate texture name."); return false; }
            texture_field *t = &s->textures[s->texture_count++];
            snprintf(t->name, sizeof t->name, "%s", name);
            t->binding = binding; t->cube = cube; t->dim = dim; t->storage = storage; t->read_write = read_write; t->storage_format = storage_format;
            t->filtered = storage ? false : sampled(source, name);
        }
    }
    return true;
}

/* ---- Creation ---- */

static void create_layouts(gpu_shader *s, gpu_device *device) {
    WGPUBindGroupLayoutEntry entries[TEXTURE_SLOTS + 17];
    int n = 0;
    WGPUShaderStage stages = s->compute ? WGPUShaderStage_Compute : (WGPUShaderStage_Vertex | WGPUShaderStage_Fragment);
    for (int i = 0; i < s->texture_count; i++) {
        texture_field *f = &s->textures[i];
        WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        e.binding = (uint32_t)f->binding;
        e.visibility = stages;
        WGPUTextureViewDimension dimension = f->dim == 1 ? WGPUTextureViewDimension_Cube : f->dim == 2 ? WGPUTextureViewDimension_3D : WGPUTextureViewDimension_2D;
        if (f->storage) {
            e.storageTexture.access = f->read_write ? WGPUStorageTextureAccess_ReadWrite : WGPUStorageTextureAccess_WriteOnly;
            e.storageTexture.format = f->storage_format;
            e.storageTexture.viewDimension = dimension;
        } else {
            e.texture.sampleType = f->filtered ? WGPUTextureSampleType_Float : WGPUTextureSampleType_UnfilterableFloat;
            e.texture.viewDimension = dimension;
        }
        entries[n++] = e;
    }
    for (int i = 0; i < s->buffer_count; i++) {
        WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        e.binding = (uint32_t)s->buffers[i].binding;
        e.visibility = s->buffers[i].writable && !s->compute ? WGPUShaderStage_Fragment : stages;
        e.buffer.type = s->buffers[i].writable ? WGPUBufferBindingType_Storage : WGPUBufferBindingType_ReadOnlyStorage;
        entries[n++] = e;
    }
    WGPUBindGroupLayoutEntry sampler = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    sampler.binding = 8;
    sampler.visibility = stages;
    sampler.sampler.type = WGPUSamplerBindingType_Filtering;
    entries[n++] = sampler;
    if (s->repeating) { sampler.binding = 16; entries[n++] = sampler; }
    WGPUBindGroupLayoutDescriptor layout = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    layout.entryCount = (size_t)n; layout.entries = entries;
    s->texture_layout = wgpuDeviceCreateBindGroupLayout(gpu_device_handle(device), &layout);
    WGPUBindGroupLayout layouts[3] = {gpu_device_drawing_layout(device), gpu_device_user_layout(device), s->texture_layout};
    if (s->compute) {
        WGPUBindGroupLayoutDescriptor empty = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        s->empty_layout = wgpuDeviceCreateBindGroupLayout(gpu_device_handle(device), &empty);
        WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        group.layout = s->empty_layout;
        s->empty_group = wgpuDeviceCreateBindGroup(gpu_device_handle(device), &group);
        WGPUBindGroupLayoutEntry user = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        user.binding = 0; user.visibility = WGPUShaderStage_Compute;
        user.buffer.type = WGPUBufferBindingType_Uniform; user.buffer.minBindingSize = GPU_USER_BYTES; user.buffer.hasDynamicOffset = true;
        WGPUBindGroupLayoutDescriptor userLayout = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        userLayout.entryCount = 1; userLayout.entries = &user;
        s->user_layout = wgpuDeviceCreateBindGroupLayout(gpu_device_handle(device), &userLayout);
        layouts[0] = s->empty_layout; layouts[1] = s->user_layout;
    }
    WGPUPipelineLayoutDescriptor pipeline = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pipeline.bindGroupLayoutCount = 3; pipeline.bindGroupLayouts = layouts;
    s->pipeline_layout = wgpuDeviceCreatePipelineLayout(gpu_device_handle(device), &pipeline);
    WGPUSamplerDescriptor descriptor = WGPU_SAMPLER_DESCRIPTOR_INIT;
    descriptor.addressModeU = descriptor.addressModeV = descriptor.addressModeW = WGPUAddressMode_ClampToEdge;
    descriptor.magFilter = WGPUFilterMode_Linear; descriptor.minFilter = WGPUFilterMode_Linear;
    descriptor.mipmapFilter = WGPUMipmapFilterMode_Linear;
    descriptor.lodMaxClamp = 32; descriptor.maxAnisotropy = 1;
    s->texture_sampler = wgpuDeviceCreateSampler(gpu_device_handle(device), &descriptor);
    if (s->repeating) {
        descriptor.addressModeU = descriptor.addressModeV = descriptor.addressModeW = WGPUAddressMode_Repeat;
        descriptor.maxAnisotropy = 8;
        s->repeat_sampler = wgpuDeviceCreateSampler(gpu_device_handle(device), &descriptor);
    }
}

static WGPUShaderModule module(gpu_device *device, const char *source) {
    size_t a = strlen(gpu_wgsl_header), b = strlen(source);
    char *text = malloc(a + b + 1);
    memcpy(text, gpu_wgsl_header, a);
    memcpy(text + a, source, b + 1);
    WGPUShaderModule m = gpu_device_shader_module(device, text, a + b);
    free(text);
    return m;
}

static void complete(gpu_shader *s, const char *failure) {
    gpu_shader_done done = s->done;
    void *data = s->done_data;
    s->done = NULL;
    if (failure || (s->compute ? !s->compute_pipeline : (!s->vertex || !s->fragment))) {
        char message[2048];
        snprintf(message, sizeof message, "Shader compile failed: %s", failure ? failure : "wgpu did not complete validation.");
        gpu_shader_free(s);
        if (done) done(NULL, message, data);
        return;
    }
    if (done) done(s, NULL, data);
}

/* Records the validation result; a synchronous wait (native) completes after it returns, the web completes here. */
static void finish(gpu_shader *s, const char *failure) {
    if (s->validated) return;
    s->validated = true;
    if (failure) snprintf(s->failure, sizeof s->failure, "%s", failure);
    s->failed = failure != NULL;
    if (!s->waiting) complete(s, s->failed ? s->failure : NULL);
}

static void on_scope(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *user, void *unused) {
    (void)unused;
    gpu_shader *s = user;
    if (status != WGPUPopErrorScopeStatus_Success) { finish(s, "wgpu did not complete validation."); return; }
    if (type != WGPUErrorType_NoError) {
        char failure[1536];
        int length = message.data ? (int)(message.length == WGPU_STRLEN ? strlen(message.data) : message.length) : 0;
        snprintf(failure, sizeof failure, "%.*s", length, message.data ? message.data : "");
        finish(s, failure);
        return;
    }
    finish(s, NULL);
}

void gpu_shader_create(gpu_device *device, const char *vertex, const char *fragment, gpu_shader_done done, void *data) {
    gpu_shader *s = calloc(1, sizeof *s);
    s->link.next = s->link.previous = &s->link;
    s->user_version = -1;
    s->done = done; s->done_data = data;
    char error[512];
    size_t a = strlen(vertex), b = strlen(fragment);
    char *joined = malloc(a + b + 2);
    memcpy(joined, vertex, a); joined[a] = '\n'; memcpy(joined + a + 1, fragment, b + 1);
    char *clean = strip_comments(joined);
    free(joined);
    bool parsed = parse_uniforms(s, clean, error, sizeof error) && parse_bindings(s, clean, error, sizeof error);
    free(clean);
    if (!parsed) { free(s); done(NULL, error, data); return; }
    gpu_device_link(device, &s->link, GPU_SHADER);
    create_layouts(s, device);
    WGPUDevice handle = gpu_device_handle(device);
    wgpuDevicePushErrorScope(handle, WGPUErrorFilter_Validation);
    s->vertex = module(device, vertex);
    s->fragment = module(device, fragment);
    WGPUPopErrorScopeCallbackInfo callback = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    callback.mode = GPU_CALLBACK_MODE; callback.callback = on_scope; callback.userdata1 = s;
#if defined(AQUA_OS_WEB)
    wgpuDevicePopErrorScope(handle, callback);
#else
    s->waiting = true;
    wgpuDevicePopErrorScope(handle, callback);
    gpu_device_wait(device, &s->validated);
    s->waiting = false;
    if (!s->validated) { s->validated = true; s->failed = true; snprintf(s->failure, sizeof s->failure, "wgpu did not complete validation."); }
    complete(s, s->failed ? s->failure : NULL);
#endif
}

void gpu_shader_release_handles(gpu_shader *s) {
    for (size_t i = 0; i < s->pipeline_count; i++) wgpuRenderPipelineRelease(s->pipelines[i].pipeline);
    s->pipeline_count = 0;
    if (s->link.device && !gpu_device_disposed(s->link.device)) {
        gpu_device_retire_group(s->link.device, s->user_group);
        gpu_device_retire_group(s->link.device, s->ring_group);
        gpu_device_retire_buffer(s->link.device, s->user_buffer);
        for (int i = 0; i < s->group_cache_count; i++) gpu_device_retire_group(s->link.device, s->group_cache[i].group);
    } else {
        if (s->user_group) wgpuBindGroupRelease(s->user_group);
        if (s->ring_group) wgpuBindGroupRelease(s->ring_group);
        if (s->user_buffer) wgpuBufferRelease(s->user_buffer);
        for (int i = 0; i < s->group_cache_count; i++) if (s->group_cache[i].group) wgpuBindGroupRelease(s->group_cache[i].group);
    }
    s->user_group = NULL; s->user_buffer = NULL; s->texture_group = NULL; s->ring_group = NULL; s->group_cache_count = 0; s->group_cache_next = 0;
    if (s->vertex) wgpuShaderModuleRelease(s->vertex);
    if (s->fragment) wgpuShaderModuleRelease(s->fragment);
    if (s->compute_pipeline) wgpuComputePipelineRelease(s->compute_pipeline);
    if (s->compute_module) wgpuShaderModuleRelease(s->compute_module);
    if (s->empty_group) wgpuBindGroupRelease(s->empty_group);
    if (s->empty_layout) wgpuBindGroupLayoutRelease(s->empty_layout);
    if (s->user_layout) wgpuBindGroupLayoutRelease(s->user_layout);
    s->compute_pipeline = NULL; s->compute_module = NULL; s->empty_group = NULL; s->empty_layout = NULL; s->user_layout = NULL;
    if (s->pipeline_layout) wgpuPipelineLayoutRelease(s->pipeline_layout);
    if (s->texture_layout) wgpuBindGroupLayoutRelease(s->texture_layout);
    if (s->texture_sampler) wgpuSamplerRelease(s->texture_sampler);
    if (s->repeat_sampler) wgpuSamplerRelease(s->repeat_sampler);
    s->vertex = s->fragment = NULL; s->pipeline_layout = NULL; s->texture_layout = NULL; s->texture_sampler = s->repeat_sampler = NULL;
    s->released = true;
}

void gpu_shader_free(gpu_shader *s) {
    if (!s) return;
    if (s->link.device && !gpu_device_disposed(s->link.device) && !s->released) gpu_device_flush(s->link.device);
    gpu_shader_release_handles(s);
    gpu_device_unlink(&s->link);
    free(s->pipelines);
    free(s);
}

bool gpu_shader_released(const gpu_shader *s) { return !s || s->released; }
gpu_device *gpu_shader_device(const gpu_shader *s) { return s->link.device; }

/* ---- Uniforms, textures and buffers ---- */

static uniform_field *field(gpu_shader *s, const char *name) {
    for (int i = 0; i < s->field_count; i++) if (strcmp(s->fields[i].name, name) == 0) return &s->fields[i];
    return NULL;
}

bool gpu_shader_set(gpu_shader *s, const char *name, const float *values, int count, char *error, size_t error_size) {
    uniform_field *f = field(s, name);
    if (!f) { snprintf(error, error_size, "Unknown UserUniforms field: %s", name); return false; }
    int needed = f->type == FIELD_MATRIX3 ? 9 : f->count;
    if (count != needed) { snprintf(error, error_size, "Uniform %s needs %d values.", name, needed); return false; }
    if (f->type == FIELD_I32 || f->type == FIELD_U32) { snprintf(error, error_size, "Uniform %s requires setInt().", name); return false; }
    if (f->type == FIELD_MATRIX3) for (int c = 0; c < 3; c++) memcpy(s->user + f->offset + c * 16, values + c * 3, 12); /* columns in vec4 slots */
    else memcpy(s->user + f->offset, values, (size_t)count * 4);
    s->version++;
    return true;
}

bool gpu_shader_set_int(gpu_shader *s, const char *name, int32_t value, char *error, size_t error_size) {
    uniform_field *f = field(s, name);
    if (!f) { snprintf(error, error_size, "Unknown UserUniforms field: %s", name); return false; }
    if (f->count != 1) { snprintf(error, error_size, "Uniform %s needs %d values.", name, f->count); return false; }
    if (f->type != FIELD_I32 && f->type != FIELD_U32) { snprintf(error, error_size, "Uniform %s requires set().", name); return false; }
    if (f->type == FIELD_U32 && value < 0) { snprintf(error, error_size, "u32 uniform must be nonnegative."); return false; }
    memcpy(s->user + f->offset, &value, 4);
    s->version++;
    return true;
}

static void forget_texture_group(gpu_shader *s) {
    /* The group stays in the cache (released when it falls out). */
    s->texture_group = NULL;
}

bool gpu_shader_set_texture(gpu_shader *s, const char *name, gpu_texture *texture, char *error, size_t error_size) {
    if (s->released || gpu_texture_released(texture)) { snprintf(error, error_size, "Shader or texture is disposed."); return false; }
    for (int i = 0; i < s->texture_count; i++) {
        texture_field *t = &s->textures[i];
        if (strcmp(t->name, name) != 0) continue;
        int dim = gpu_texture_volume_kind(texture) ? 2 : gpu_texture_cube(texture) ? 1 : 0;
        if (t->storage) { snprintf(error, error_size, "%s is a storage texture: bind it with SetStorage.", name); return false; }
        if (gpu_texture_device(texture) != s->link.device || t->dim != dim) break;
        if (t->filtered && !gpu_format_filterable(gpu_texture_format(texture))) {
            snprintf(error, error_size, "Texture %s is sampled, and 32-bit float textures cannot be filtered on every GPU: read it with textureLoad or use rgba16float.", name);
            return false;
        }
        t->texture = texture;
        forget_texture_group(s);
        return true;
    }
    snprintf(error, error_size, "Unknown texture name, foreign device or incompatible texture dimension.");
    return false;
}

bool gpu_shader_set_buffer(gpu_shader *s, const char *name, gpu_buffer *buffer, char *error, size_t error_size) {
    if (s->released) { snprintf(error, error_size, "Shader is disposed."); return false; }
    if (gpu_buffer_released(buffer)) { snprintf(error, error_size, "wgpu buffer has been disposed."); return false; }
    for (int i = 0; i < s->buffer_count; i++) {
        buffer_field *b = &s->buffers[i];
        if (strcmp(b->name, name) != 0 || gpu_buffer_device(buffer) != s->link.device) continue;
        b->buffer = buffer;
        forget_texture_group(s);
        return true;
    }
    snprintf(error, error_size, "Unknown storage buffer name or foreign device.");
    return false;
}

/* A storage texture of a compute shader: a render target's color texture (one mip, a storage format) or a volume. */
bool gpu_shader_set_storage(gpu_shader *s, const char *name, gpu_texture *texture, char *error, size_t error_size) {
    if (s->released || gpu_texture_released(texture)) { snprintf(error, error_size, "Shader or texture is disposed."); return false; }
    for (int i = 0; i < s->texture_count; i++) {
        texture_field *t = &s->textures[i];
        if (strcmp(t->name, name) != 0) continue;
        if (!t->storage) { snprintf(error, error_size, "%s is not a storage texture: bind it with SetTexture.", name); return false; }
        int dim = gpu_texture_volume_kind(texture) ? 2 : gpu_texture_cube(texture) ? 1 : 0;
        if (gpu_texture_device(texture) != s->link.device || dim != t->dim) { snprintf(error, error_size, "%s: foreign device or the wrong dimension (2D or 3D).", name); return false; }
        if (gpu_texture_format(texture) != t->storage_format) { snprintf(error, error_size, "%s: the texture's format differs from the shader's.", name); return false; }
        if (!gpu_texture_volume_kind(texture) && gpu_texture_mip_levels(texture) != 1) { snprintf(error, error_size, "%s: render targets with mip levels cannot be storage textures.", name); return false; }
        t->texture = texture;
        forget_texture_group(s);
        return true;
    }
    snprintf(error, error_size, "Unknown storage texture name.");
    return false;
}

bool gpu_shader_is_compute(const gpu_shader *s) { return s && s->compute; }

void gpu_compute_create(gpu_device *device, const char *source, gpu_shader_done done, void *data) {
    gpu_shader *s = calloc(1, sizeof *s);
    s->link.next = s->link.previous = &s->link;
    s->user_version = -1;
    s->compute = true;
    s->done = done; s->done_data = data;
    char error[512];
    char *clean = strip_comments(source);
    bool parsed = parse_uniforms(s, clean, error, sizeof error) && parse_bindings(s, clean, error, sizeof error);
    free(clean);
    if (!parsed) { free(s); done(NULL, error, data); return; }
    gpu_device_link(device, &s->link, GPU_SHADER);
    create_layouts(s, device);
    WGPUDevice handle = gpu_device_handle(device);
    wgpuDevicePushErrorScope(handle, WGPUErrorFilter_Validation);
    s->compute_module = gpu_device_shader_module(device, source, strlen(source));
    WGPUComputePipelineDescriptor descriptor = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
    descriptor.layout = s->pipeline_layout; descriptor.compute.module = s->compute_module; descriptor.compute.entryPoint = gpu_text("cs_main");
    s->compute_pipeline = wgpuDeviceCreateComputePipeline(handle, &descriptor);
    WGPUPopErrorScopeCallbackInfo callback = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    callback.mode = GPU_CALLBACK_MODE; callback.callback = on_scope; callback.userdata1 = s;
#if defined(AQUA_OS_WEB)
    wgpuDevicePopErrorScope(handle, callback);
#else
    s->waiting = true;
    wgpuDevicePopErrorScope(handle, callback);
    gpu_device_wait(device, &s->validated);
    s->waiting = false;
    if (!s->validated) { s->validated = true; s->failed = true; snprintf(s->failure, sizeof s->failure, "wgpu did not complete validation."); }
    complete(s, s->failed ? s->failure : NULL);
#endif
}

/* Runs cs_main over x * y * z workgroups with the shader's uniforms, textures, storage textures and buffers. Earlier
   draws into targets it reads or writes are submitted first; its writes are visible to everything recorded later. */
bool gpu_shader_dispatch(gpu_shader *s, uint32_t x, uint32_t y, uint32_t z, char *error, size_t error_size) {
    if (!s->compute || s->released || !s->compute_pipeline) { snprintf(error, error_size, "Not a live compute shader."); return false; }
    gpu_device *d = s->link.device;
    WGPUBindGroup textures = gpu_shader_texture_group(s, NULL, error, error_size);
    if (!textures) return false;
    uint32_t user_offset = 0;
    WGPUBindGroup user = gpu_shader_user_group(s, &user_offset);
    /* Earlier draws into targets are submitted first; this dispatch joins the pending compute encoder. */
    gpu_device_flush_targets(d);
    gpu_counters.dispatches++;
    WGPUComputePassEncoder pass = gpu_device_compute_pass(d);
    wgpuComputePassEncoderSetPipeline(pass, s->compute_pipeline);
    wgpuComputePassEncoderSetBindGroup(pass, 0, s->empty_group, 0, NULL);
    wgpuComputePassEncoderSetBindGroup(pass, 1, user, 1, &user_offset);
    wgpuComputePassEncoderSetBindGroup(pass, 2, textures, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(pass, x, y, z);
    (void)pass;
    const char *failure = gpu_device_take_error(d);
    if (failure) { snprintf(error, error_size, "%s", failure); return false; }
    return true;
}

/* Like gpu_shader_dispatch with the workgroup counts read by the GPU from `arguments` at byte offset `offset`
   (three u32, written by an earlier dispatch). */
bool gpu_shader_dispatch_indirect(gpu_shader *s, gpu_buffer *arguments, uint64_t offset, char *error, size_t error_size) {
    if (!s->compute || s->released || !s->compute_pipeline) { snprintf(error, error_size, "Not a live compute shader."); return false; }
    gpu_device *d = s->link.device;
    if (!gpu_device_indirect(d)) { snprintf(error, error_size, "This GPU cannot dispatch with indirect arguments (DispatchIndirect)."); return false; }
    WGPUBindGroup textures = gpu_shader_texture_group(s, NULL, error, error_size);
    if (!textures) return false;
    uint32_t user_offset = 0;
    WGPUBindGroup user = gpu_shader_user_group(s, &user_offset);
    /* Earlier draws into targets are submitted first; this dispatch joins the pending compute encoder. */
    gpu_device_flush_targets(d);
    gpu_counters.dispatches++;
    WGPUComputePassEncoder pass = gpu_device_compute_pass(d);
    wgpuComputePassEncoderSetPipeline(pass, s->compute_pipeline);
    wgpuComputePassEncoderSetBindGroup(pass, 0, s->empty_group, 0, NULL);
    wgpuComputePassEncoderSetBindGroup(pass, 1, user, 1, &user_offset);
    wgpuComputePassEncoderSetBindGroup(pass, 2, textures, 0, NULL);
    gpu_buffer_mark_used(arguments);
    wgpuComputePassEncoderDispatchWorkgroupsIndirect(pass, gpu_buffer_handle(arguments), offset);
    (void)pass;
    const char *failure = gpu_device_take_error(d);
    if (failure) { snprintf(error, error_size, "%s", failure); return false; }
    return true;
}

/* User uniforms: each Set version is copied once into the device's uniform ring (until the ring starts over) and
   bound with its dynamic offset. */
WGPUBindGroup gpu_shader_user_group(gpu_shader *s, uint32_t *offset) {
    gpu_device *d = s->link.device;
    if (s->user_version != s->version || s->user_generation != gpu_device_ring_generation(d) || !gpu_device_ring_buffer(d)) {
        s->user_offset = gpu_device_ring_push(d, s->user, GPU_USER_BYTES);
        s->user_generation = gpu_device_ring_generation(d);
        s->user_version = s->version;
    }
    *offset = s->user_offset;
    if (!s->user_layout) return gpu_device_ring_group(d);
    if (!s->ring_group) {
        WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
        entry.binding = 0; entry.buffer = gpu_device_ring_buffer(d); entry.size = GPU_USER_BYTES;
        WGPUBindGroupDescriptor descriptor = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        descriptor.layout = s->user_layout; descriptor.entryCount = 1; descriptor.entries = &entry;
        s->ring_group = wgpuDeviceCreateBindGroup(gpu_device_handle(d), &descriptor);
        gpu_counters.bind_groups++;
    }
    return s->ring_group;
}

WGPUBindGroup gpu_shader_texture_group(gpu_shader *s, gpu_target *destination, char *error, size_t error_size) {
    for (int i = 0; i < s->texture_count; i++) {
        texture_field *t = &s->textures[i];
        if (!t->texture || gpu_texture_released(t->texture)) { snprintf(error, error_size, "Missing or disposed shader texture: %s", t->name); return NULL; }
        gpu_target *source = gpu_texture_source(t->texture);
        if (source) {
            if (source == destination) { snprintf(error, error_size, "A render target cannot sample its own color attachment."); return NULL; }
            gpu_target_flush(source);
        }
    }
    for (int i = 0; i < s->buffer_count; i++) {
        buffer_field *b = &s->buffers[i];
        if (!b->buffer || gpu_buffer_released(b->buffer)) { snprintf(error, error_size, "Missing or disposed shader storage buffer: %s", b->name); return NULL; }
        gpu_buffer_mark_used(b->buffer);
    }
    if (s->texture_group) return s->texture_group;
    WGPUBindGroupEntry entries[TEXTURE_SLOTS + 17];
    int n = 0;
    for (int i = 0; i < s->texture_count; i++) {
        WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
        e.binding = (uint32_t)s->textures[i].binding;
        e.textureView = s->textures[i].storage ? gpu_texture_attachment_view(s->textures[i].texture) : gpu_texture_view(s->textures[i].texture);
        entries[n++] = e;
    }
    for (int i = 0; i < s->buffer_count; i++) {
        WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
        e.binding = (uint32_t)s->buffers[i].binding; e.buffer = gpu_buffer_handle(s->buffers[i].buffer);
        e.size = (uint64_t)gpu_buffer_length(s->buffers[i].buffer) * 4;
        entries[n++] = e;
    }
    WGPUBindGroupEntry sampler = WGPU_BIND_GROUP_ENTRY_INIT;
    sampler.binding = 8; sampler.sampler = s->texture_sampler;
    entries[n++] = sampler;
    if (s->repeating) { sampler.binding = 16; sampler.sampler = s->repeat_sampler; entries[n++] = sampler; }
    WGPUBindGroupDescriptor descriptor = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    descriptor.layout = s->texture_layout; descriptor.entryCount = (size_t)n; descriptor.entries = entries;
    /* A buffer or texture was released since: the cached groups could hold it; they go. */
    if (s->group_cache_generation != gpu_release_generation()) {
        for (int i = 0; i < s->group_cache_count; i++) if (s->group_cache[i].group) gpu_device_retire_group(s->link.device, s->group_cache[i].group);
        s->group_cache_count = 0; s->group_cache_next = 0;
        s->group_cache_generation = gpu_release_generation();
    }
    uint64_t key[(TEXTURE_SLOTS + 17) * 2]; int length = 0;
    for (int i = 0; i < s->texture_count; i++) { key[length++] = gpu_texture_serial(s->textures[i].texture) * 2 + (s->textures[i].storage ? 1 : 0); key[length++] = 0; }
    for (int i = 0; i < s->buffer_count; i++) { key[length++] = gpu_buffer_serial(s->buffers[i].buffer); key[length++] = (uint64_t)gpu_buffer_length(s->buffers[i].buffer); }
    for (int i = 0; i < s->group_cache_count; i++) {
        if (s->group_cache[i].length == length && memcmp(s->group_cache[i].key, key, (size_t)length * sizeof *key) == 0) {
            s->texture_group = s->group_cache[i].group;
            return s->texture_group;
        }
    }
    s->texture_group = wgpuDeviceCreateBindGroup(gpu_device_handle(s->link.device), &descriptor);
    gpu_counters.bind_groups++;
    int slot = s->group_cache_count < GROUP_CACHE ? s->group_cache_count++ : s->group_cache_next;
    if (s->group_cache_count == GROUP_CACHE && slot == s->group_cache_next) {
        if (s->group_cache[slot].group) gpu_device_retire_group(s->link.device, s->group_cache[slot].group);
        s->group_cache_next = (s->group_cache_next + 1) % GROUP_CACHE;
    }
    memcpy(s->group_cache[slot].key, key, (size_t)length * sizeof *key);
    s->group_cache[slot].length = length; s->group_cache[slot].group = s->texture_group;
    return s->texture_group;
}

/* ---- Pipelines ---- */

static WGPURenderPipeline cached(gpu_shader *s, const pipeline_entry *k) {
    for (size_t i = 0; i < s->pipeline_count; i++) {
        pipeline_entry *e = &s->pipelines[i];
        if (e->mode == k->mode && e->blend == k->blend && e->depth == k->depth && e->samples == k->samples && e->stencil == k->stencil &&
            e->format == k->format && e->colors == k->colors && e->cull == k->cull && e->vertex_buffer == k->vertex_buffer) return e->pipeline;
    }
    return NULL;
}

static void remember(gpu_shader *s, const pipeline_entry *k, WGPURenderPipeline pipeline) {
    if (s->pipeline_count == s->pipeline_capacity) {
        s->pipeline_capacity = s->pipeline_capacity ? s->pipeline_capacity * 2 : 8;
        s->pipelines = realloc(s->pipelines, s->pipeline_capacity * sizeof *s->pipelines);
    }
    s->pipelines[s->pipeline_count] = *k;
    s->pipelines[s->pipeline_count++].pipeline = pipeline;
}

typedef struct prepare {
    gpu_shader *shader;
    pipeline_entry key;
    gpu_prepare_done done;
    void *data;
} prepare;

static void on_pipeline(WGPUCreatePipelineAsyncStatus status, WGPURenderPipeline pipeline, WGPUStringView message, void *user, void *unused) {
    (void)unused;
    prepare *p = user;
    if (status == WGPUCreatePipelineAsyncStatus_Success && pipeline) {
        if (!p->shader->released && !cached(p->shader, &p->key)) remember(p->shader, &p->key, pipeline);
        else wgpuRenderPipelineRelease(pipeline);
        p->done(p->data, NULL);
    } else {
        char failure[1536];
        int length = message.data ? (int)(message.length == WGPU_STRLEN ? strlen(message.data) : message.length) : 0;
        snprintf(failure, sizeof failure, "%.*s", length, length ? message.data : "wgpu render pipeline creation failed.");
        p->done(p->data, failure);
    }
    free(p);
}

/* Builds the pipeline for key `k`: synchronously (returned), or, with `async`, through the asynchronous call, which
   compiles off the browser's GPU thread (a large shader can take longer than the GPU process may block). */
static WGPURenderPipeline build(gpu_shader *s, const pipeline_entry *k, prepare *async) {
    int mode = k->mode, blend = k->blend, depth_mode = k->depth, stencil = k->stencil, cull = k->cull, colors = k->colors;
    uint32_t samples = k->samples;
    WGPUTextureFormat format = k->format;
    bool vertex_buffer = k->vertex_buffer;
    gpu_device *d = s->link.device;
    bool depth = depth_mode != 0, stencil_write = stencil == 1 || stencil == 2;
    WGPUVertexAttribute attributes[4] = {WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT};
    static const WGPUVertexFormat formats[4] = {WGPUVertexFormat_Float32x3, WGPUVertexFormat_Float32x3, WGPUVertexFormat_Float32x2, WGPUVertexFormat_Float32x4};
    static const uint64_t offsets[4] = {0, 12, 24, 32};
    for (int i = 0; i < 4; i++) { attributes[i].shaderLocation = (uint32_t)i; attributes[i].offset = offsets[i]; attributes[i].format = formats[i]; }
    WGPUVertexBufferLayout buffer = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    buffer.arrayStride = 48; buffer.stepMode = WGPUVertexStepMode_Vertex; buffer.attributeCount = 4; buffer.attributes = attributes;
    WGPUBlendState blending = WGPU_BLEND_STATE_INIT;
    blending.color.operation = WGPUBlendOperation_Add;
    blending.color.srcFactor = blend == 2 ? WGPUBlendFactor_Dst : (blend >= 3 && blend <= 5) ? WGPUBlendFactor_One : WGPUBlendFactor_SrcAlpha;
    blending.color.dstFactor = blend == 1 ? WGPUBlendFactor_One : (blend == 2 || blend == 4) ? WGPUBlendFactor_Zero :
                               blend == 3 ? WGPUBlendFactor_OneMinusSrc : WGPUBlendFactor_OneMinusSrcAlpha;
    blending.alpha.operation = WGPUBlendOperation_Add;
    blending.alpha.srcFactor = WGPUBlendFactor_One;
    blending.alpha.dstFactor = blend == 1 ? WGPUBlendFactor_One : blend == 4 ? WGPUBlendFactor_Zero : WGPUBlendFactor_OneMinusSrcAlpha;
    /* 6 subtract (destination minus source), 7 lightest and 8 darkest (per channel), 9 exclusion, as Processing's
       OpenGL renderers set them; min/max ignore factors, which WebGPU requires to be one. */
    if (blend == 6) {
        blending.color.operation = WGPUBlendOperation_ReverseSubtract;
        blending.color.srcFactor = WGPUBlendFactor_SrcAlpha; blending.color.dstFactor = WGPUBlendFactor_One;
        blending.alpha.dstFactor = WGPUBlendFactor_One;
    } else if (blend == 7 || blend == 8) {
        blending.color.operation = blend == 7 ? WGPUBlendOperation_Max : WGPUBlendOperation_Min;
        blending.color.srcFactor = blending.color.dstFactor = WGPUBlendFactor_One;
        blending.alpha.operation = WGPUBlendOperation_Max;
        blending.alpha.srcFactor = blending.alpha.dstFactor = WGPUBlendFactor_One;
    } else if (blend == 9) {
        blending.color.srcFactor = WGPUBlendFactor_OneMinusDst; blending.color.dstFactor = WGPUBlendFactor_OneMinusSrc;
        blending.alpha.dstFactor = WGPUBlendFactor_One;
    }
    /* Replacing needs no blend state, which also lets it write formats that cannot blend (32-bit floats). */
    WGPUColorTargetState color[4];
    for (int i = 0; i < colors; i++) {
        color[i] = (WGPUColorTargetState)WGPU_COLOR_TARGET_STATE_INIT;
        color[i].format = format;
        color[i].writeMask = stencil_write ? WGPUColorWriteMask_None : WGPUColorWriteMask_All;
        color[i].blend = blend == 4 ? NULL : &blending;
    }
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = s->fragment; fragment.entryPoint = gpu_text("fs_main");
    fragment.targetCount = (size_t)colors; fragment.targets = color;
    WGPUStencilFaceState face = WGPU_STENCIL_FACE_STATE_INIT;
    face.compare = stencil == 3 ? WGPUCompareFunction_Equal : WGPUCompareFunction_Always;
    face.failOp = WGPUStencilOperation_Keep; face.depthFailOp = WGPUStencilOperation_Keep;
    face.passOp = stencil_write ? WGPUStencilOperation_Replace : WGPUStencilOperation_Keep;
    WGPUDepthStencilState depth_state = WGPU_DEPTH_STENCIL_STATE_INIT;
    depth_state.format = WGPUTextureFormat_Depth24PlusStencil8;
    depth_state.depthWriteEnabled = depth_mode == 1 && !stencil_write ? WGPUOptionalBool_True : WGPUOptionalBool_False;
    depth_state.depthCompare = depth && !stencil_write ? WGPUCompareFunction_LessEqual : WGPUCompareFunction_Always;
    depth_state.stencilFront = face; depth_state.stencilBack = face;
    depth_state.stencilReadMask = 255; depth_state.stencilWriteMask = stencil_write ? 255u : 0u;
    WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    descriptor.layout = s->pipeline_layout;
    descriptor.vertex.module = s->vertex; descriptor.vertex.entryPoint = gpu_text("vs_main");
    descriptor.vertex.bufferCount = vertex_buffer ? 1 : 0; descriptor.vertex.buffers = vertex_buffer ? &buffer : NULL;
    descriptor.fragment = &fragment;
    descriptor.primitive.topology = mode == 0 ? WGPUPrimitiveTopology_PointList : mode == 1 ? WGPUPrimitiveTopology_LineList :
                                    mode == 5 ? WGPUPrimitiveTopology_TriangleStrip : WGPUPrimitiveTopology_TriangleList;
    descriptor.primitive.frontFace = WGPUFrontFace_CCW;
    descriptor.primitive.cullMode = cull == 1 ? WGPUCullMode_Back : cull == 2 ? WGPUCullMode_Front : WGPUCullMode_None;
    descriptor.depthStencil = &depth_state;
    descriptor.multisample.count = samples; descriptor.multisample.mask = 0xFFFFFFFFu;
    if (async) {
        WGPUCreateRenderPipelineAsyncCallbackInfo callback = WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
        callback.mode = GPU_CALLBACK_MODE; callback.callback = on_pipeline; callback.userdata1 = async;
        wgpuDeviceCreateRenderPipelineAsync(gpu_device_handle(d), &descriptor, callback);
        return NULL;
    }
    return wgpuDeviceCreateRenderPipeline(gpu_device_handle(d), &descriptor);
}

WGPURenderPipeline gpu_shader_pipeline(gpu_shader *s, int mode, int blend, int depth_mode, uint32_t samples, int stencil,
                                       WGPUTextureFormat format, int colors, int cull, bool vertex_buffer, char *error, size_t error_size) {
    if (s->released) { snprintf(error, error_size, "wgpu shader has been disposed."); return NULL; }
    pipeline_entry key = {mode, blend, depth_mode, stencil, cull, colors, samples, format, vertex_buffer, NULL};
    WGPURenderPipeline pipeline = cached(s, &key);
    if (pipeline) return pipeline;
    gpu_device *d = s->link.device;
    double building = gpu_clock_ms();
    pipeline = build(s, &key, NULL);
    gpu_counters.pipelines++; gpu_counters.pipeline_ms += gpu_clock_ms() - building;
    const char *failure = gpu_device_take_error(d);
    if (failure || !pipeline) {
        if (pipeline) wgpuRenderPipelineRelease(pipeline);
        snprintf(error, error_size, "%s", failure ? failure : "wgpu render pipeline creation failed.");
        return NULL;
    }
    remember(s, &key, pipeline);
    return pipeline;
}

void gpu_shader_prepare(gpu_shader *s, int mode, int blend, int depth_mode, uint32_t samples, int stencil, WGPUTextureFormat format,
                        int colors, int cull, bool vertex_buffer, gpu_prepare_done done, void *data) {
    if (s->released) { done(data, "wgpu shader has been disposed."); return; }
    pipeline_entry key = {mode, blend, depth_mode, stencil, cull, colors, samples, format, vertex_buffer, NULL};
    if (cached(s, &key)) { done(data, NULL); return; }
#if defined(AQUA_OS_WEB)
    prepare *p = calloc(1, sizeof *p);
    p->shader = s; p->key = key; p->done = done; p->data = data;
    build(s, &key, p);
#else
    /* Native builds compile on the calling thread without a watchdog: the synchronous path is the same pipeline. */
    char error[1536];
    if (gpu_shader_pipeline(s, mode, blend, depth_mode, samples, stencil, format, colors, cull, vertex_buffer, error, sizeof error)) done(data, NULL);
    else done(data, error);
#endif
}
