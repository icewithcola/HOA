/*
 * Copyright (c) 2023-2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "render_context/render_context.h"
#include "render_context/new_render_context/render_context_gl.h"
#include "render_context/new_render_context/render_context_vk.h"
#include <mutex>
#include <sstream>
#include <string>
#include <chrono>
#include <unordered_map>
#include <__config>
#include <sys/resource.h>

#include "EGL/egl.h"
#include "rs_trace.h"

#include "platform/common/rs_log.h"
#if defined(RS_ENABLE_GL) || defined(RS_ENABLE_VK)
#include "platform/common/rs_system_properties.h"
#endif

namespace OHOS {
namespace Rosen {
using GetPlatformDisplayExt = PFNEGLGETPLATFORMDISPLAYEXTPROC;
constexpr int32_t EGL_CONTEXT_CLIENT_VERSION_ES3 = 3;
constexpr int32_t EGL_CONTEXT_CLIENT_VERSION_ES2 = 2;
constexpr char CHARACTER_WHITESPACE = ' ';
constexpr const char* CHARACTER_STRING_WHITESPACE = " ";
constexpr const char* EGL_KHR_SURFACELESS_CONTEXT = "EGL_KHR_surfaceless_context";

constexpr size_t DEFAULT_SKIA_CACHE_SIZE        = 96 * (1 << 20);
constexpr int DEFAULT_SKIA_CACHE_COUNT          = 2 * (1 << 12);

namespace {
struct RenderContextGlState {
    int32_t clientVersion = EGL_CONTEXT_CLIENT_VERSION_ES2;
    int cachedWidth = 0;
    int cachedHeight = 0;
    GraphicColorGamut cachedColorSpace = GraphicColorGamut::GRAPHIC_COLOR_GAMUT_SRGB;
    EGLSurface cachedEglSurface = EGL_NO_SURFACE;
    EGLContext cachedEglContext = EGL_NO_CONTEXT;
    bool surfaceCacheValid = false;
};

std::mutex g_glStateMutex;
std::unordered_map<const RenderContextGL*, RenderContextGlState> g_glStates;

void InvalidateCachedSurface(const RenderContextGL* ctx)
{
    std::lock_guard<std::mutex> lock(g_glStateMutex);
    auto it = g_glStates.find(ctx);
    if (it != g_glStates.end()) {
        it->second.surfaceCacheValid = false;
        it->second.cachedWidth = 0;
        it->second.cachedHeight = 0;
        it->second.cachedEglSurface = EGL_NO_SURFACE;
        it->second.cachedEglContext = EGL_NO_CONTEXT;
    }
}

void EraseGlState(const RenderContextGL* ctx)
{
    std::lock_guard<std::mutex> lock(g_glStateMutex);
    g_glStates.erase(ctx);
}

void SetGlClientVersion(const RenderContextGL* ctx, int32_t version)
{
    std::lock_guard<std::mutex> lock(g_glStateMutex);
    g_glStates[ctx].clientVersion = version;
}

int32_t GetGlClientVersion(const RenderContextGL* ctx)
{
    std::lock_guard<std::mutex> lock(g_glStateMutex);
    auto it = g_glStates.find(ctx);
    return (it != g_glStates.end()) ? it->second.clientVersion : EGL_CONTEXT_CLIENT_VERSION_ES2;
}
} // namespace

std::shared_ptr<RenderContext> RenderContext::Create()
{
#ifdef RS_ENABLE_VK
    if (RSSystemProperties::IsUseVulkan()) {
        ROSEN_LOGE("arkui-x is use vulkan is true, RenderContext::Create() return nullptr!!");
        return std::make_shared<RenderContextVK>();
    }
#endif
    return std::make_shared<RenderContextGL>();
}

// use functor to call gel*KHR API
PFNEGLSETDAMAGEREGIONKHRPROC RenderContextGL::GetEGLSetDamageRegionKHRFunc()
{
    static auto func = reinterpret_cast<PFNEGLSETDAMAGEREGIONKHRPROC>(eglGetProcAddress("eglSetDamageRegionKHR"));
    return func;
}

bool RenderContextGL::CheckEglExtension(const char* extensions, const char* extension)
{
    size_t extlen = strlen(extension);
    const char* end = extensions + strlen(extensions);

    while (extensions < end) {
        size_t n = 0;
        /* Skip whitespaces, if any */
        if (*extensions == CHARACTER_WHITESPACE) {
            extensions++;
            continue;
        }
        n = strcspn(extensions, CHARACTER_STRING_WHITESPACE);
        /* Compare strings */
        if (n == extlen && strncmp(extension, extensions, n) == 0) {
            return true; /* Found */
        }
        extensions += n;
    }
    /* Not found */
    return false;
}

EGLDisplay RenderContextGL::GetPlatformEglDisplay(EGLenum platform, void* native_display, const EGLint* attrib_list)
{
    return eglGetDisplay((EGLNativeDisplayType)native_display);
}

RenderContextGL::RenderContextGL()
{
    surface_ = nullptr;
    drGPUContext_ = nullptr;
    nativeWindow_ = nullptr;
    eglDisplay_ = EGL_NO_DISPLAY;
    eglContext_ = EGL_NO_CONTEXT;
    eglSurface_ = EGL_NO_SURFACE;
    config_ = nullptr;
    mHandler_ = nullptr;
}

RenderContextGL::~RenderContextGL()
{
    EraseGlState(this);
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        return;
    }

    eglDestroyContext(eglDisplay_, eglContext_);
    if (pbufferSurface_ != EGL_NO_SURFACE) {
        eglDestroySurface(eglDisplay_, pbufferSurface_);
    }
    eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglTerminate(eglDisplay_);
    eglReleaseThread();

    eglDisplay_ = EGL_NO_DISPLAY;
    eglContext_ = EGL_NO_CONTEXT;
    eglSurface_ = EGL_NO_SURFACE;
    pbufferSurface_ = EGL_NO_SURFACE;
    drGPUContext_ = nullptr;
    surface_ = nullptr;
    mHandler_ = nullptr;
}

void RenderContextGL::CreatePbufferSurface()
{
    const char* extensions = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);

    if ((extensions != nullptr) &&
        (!CheckEglExtension(extensions, EGL_KHR_SURFACELESS_CONTEXT)) &&
        (pbufferSurface_ == EGL_NO_SURFACE)) {
        EGLint attribs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        pbufferSurface_ = eglCreatePbufferSurface(eglDisplay_, config_, attribs);
        if (pbufferSurface_ == EGL_NO_SURFACE) {
            ROSEN_LOGE("Failed to create pbuffer surface");
            return;
        }
    }
}

namespace {
void DumpEglConfigs(EGLDisplay display)
{
    EGLint num_configs = 0;
    if (!eglGetConfigs(display, nullptr, 0, &num_configs) || num_configs == 0) {
        ROSEN_LOGE("eglGetConfigs failed or returned no configs, error: %x", eglGetError());
        return;
    }
    std::vector<EGLConfig> configs(num_configs);
    if (!eglGetConfigs(display, configs.data(), num_configs, &num_configs)) {
        ROSEN_LOGE("eglGetConfigs failed when fetching configs, error: %x", eglGetError());
        return;
    }
    for (int i = 0; i < num_configs; ++i) {
        EGLint red = 0;
        EGLint green = 0;
        EGLint blue = 0;
        EGLint alpha = 0;
        EGLint depth = 0;
        EGLint stencil = 0;
        EGLint renderableType = 0;
        EGLint surfaceType = 0;

        eglGetConfigAttrib(display, configs[i], EGL_RED_SIZE, &red);
        eglGetConfigAttrib(display, configs[i], EGL_GREEN_SIZE, &green);
        eglGetConfigAttrib(display, configs[i], EGL_BLUE_SIZE, &blue);
        eglGetConfigAttrib(display, configs[i], EGL_ALPHA_SIZE, &alpha);
        eglGetConfigAttrib(display, configs[i], EGL_DEPTH_SIZE, &depth);
        eglGetConfigAttrib(display, configs[i], EGL_STENCIL_SIZE, &stencil);
        eglGetConfigAttrib(display, configs[i], EGL_RENDERABLE_TYPE, &renderableType);
        eglGetConfigAttrib(display, configs[i], EGL_SURFACE_TYPE, &surfaceType);

        ROSEN_LOGI("Config[%d]: R%d G%d B%d A%d | Depth=%d Stencil=%d | RenderType=%X SurfaceType=%X", i, red, green,
            blue, alpha, depth, stencil, renderableType, surfaceType);
    }
}
}

bool RenderContextGL::Init()
{
    if (IsEglContextReady()) {
        return true;
    }

    ROSEN_LOGD("RenderContextGL Creating EGLContext!!!");
    eglDisplay_ = GetPlatformEglDisplay(0, EGL_DEFAULT_DISPLAY, NULL);
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        ROSEN_LOGW("RenderContextGL Failed to create EGLDisplay gl errno : %x", eglGetError());
        return false;
    }

    EGLint major, minor;
    if (eglInitialize(eglDisplay_, &major, &minor) == EGL_FALSE) {
        ROSEN_LOGE("RenderContextGL Failed to initialize EGLDisplay");
        return false;
    }

    if (eglBindAPI(EGL_OPENGL_ES_API) == EGL_FALSE) {
        ROSEN_LOGE("RenderContextGL Failed to bind OpenGL ES API");
        return false;
    }

    EGLint count = 0;
    EGLint config_attribs_ES3[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };

    EGLint config_attribs_ES2[] = { EGL_SURFACE_TYPE,
        EGL_SWAP_BEHAVIOR_PRESERVED_BIT | EGL_PBUFFER_BIT | EGL_PIXMAP_BIT | EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };

    static const EGLint context_attribs_ES3[] = {
        EGL_CONTEXT_CLIENT_VERSION, EGL_CONTEXT_CLIENT_VERSION_ES3, EGL_NONE
    };
    static const EGLint context_attribs_ES2[] = {
        EGL_CONTEXT_CLIENT_VERSION, EGL_CONTEXT_CLIENT_VERSION_ES2, EGL_NONE
    };

    int32_t chosenVersion = EGL_CONTEXT_CLIENT_VERSION_ES2;
    if (eglChooseConfig(eglDisplay_, config_attribs_ES3, &config_, 1, &count) && count >= 1) {
        eglContext_ = eglCreateContext(eglDisplay_, config_, EGL_NO_CONTEXT, context_attribs_ES3);
        if (eglContext_ != EGL_NO_CONTEXT) {
            chosenVersion = EGL_CONTEXT_CLIENT_VERSION_ES3;
        }
    }

    if (eglContext_ == EGL_NO_CONTEXT) {
        count = 0;
        if (!eglChooseConfig(eglDisplay_, config_attribs_ES2, &config_, 1, &count) || count < 1) {
            ROSEN_LOGE("RenderContextGL Failed to eglChooseConfig");
            DumpEglConfigs(eglDisplay_);
            return false;
        }
        eglContext_ = eglCreateContext(eglDisplay_, config_, EGL_NO_CONTEXT, context_attribs_ES2);
        if (eglContext_ == EGL_NO_CONTEXT) {
            ROSEN_LOGE("RenderContextGL Failed to create egl context %x", eglGetError());
            return false;
        }
        chosenVersion = EGL_CONTEXT_CLIENT_VERSION_ES2;
    }

    SetGlClientVersion(this, chosenVersion);
    CreatePbufferSurface();
    if (!eglMakeCurrent(eglDisplay_, pbufferSurface_, pbufferSurface_, eglContext_)) {
        ROSEN_LOGE("RenderContextGL Failed to make current on surface %p, error is %x", pbufferSurface_, eglGetError());
        return false;
    }

    ROSEN_LOGD("RenderContextGL Create EGL context (ES %d) successfully, version %d.%d",
        chosenVersion, major, minor);
    return true;
}

void RenderContextGL::MakeCurrent(EGLSurface surface, EGLContext context)
{
    if (eglDisplay_ == EGL_NO_DISPLAY) {
        return;
    }
    EGLContext targetContext = (surface == EGL_NO_SURFACE)
        ? context
        : ((context != EGL_NO_CONTEXT) ? context : eglContext_);
    if (eglGetCurrentDisplay() == eglDisplay_ &&
        eglGetCurrentContext() == targetContext &&
        eglGetCurrentSurface(EGL_DRAW) == surface &&
        eglGetCurrentSurface(EGL_READ) == surface) {
        return;
    }
    if (!eglMakeCurrent(eglDisplay_, surface, surface, targetContext)) {
        ROSEN_LOGE("Failed to make current on surface %p, error is %x", surface, eglGetError());
    }
}

void RenderContextGL::CreateShareContext()
{
    std::unique_lock<std::mutex> lock(shareContextMutex_);
    const int32_t clientVer = GetGlClientVersion(this);
    const EGLint context_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, clientVer, EGL_NONE };
    eglShareContext_ = eglCreateContext(eglDisplay_, config_, eglContext_, context_attribs);
    if (eglShareContext_ == EGL_NO_CONTEXT) {
        ROSEN_LOGE("eglShareContext_ is EGL_NO_CONTEXT");
        return;
    }
}

bool RenderContextGL::SwapBuffers(EGLSurface surface) const
{
    RS_TRACE_FUNC();
    if (!eglSwapBuffers(eglDisplay_, surface)) {
        ROSEN_LOGE("Failed to SwapBuffers on surface %p, error is %x", surface, eglGetError());
        return false;
    } else {
        ROSEN_LOGD("SwapBuffers successfully, surface is %p", surface);
        return true;
    }
}

void RenderContextGL::AddSurface()
{
    int32_t count = surface_count_.fetch_add(1, std::memory_order_relaxed) + 1;
    ROSEN_LOGE("AddSurface: surface_count_ = %{public}d", count);
}
 	 
void RenderContextGL::DeleteSurface()
{
    int32_t count = surface_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    ROSEN_LOGE("DeleteSurface: surface_count_ = %{public}d", count);

    if (cleanUpHelper_ != nullptr && count <= 0) {
        ROSEN_LOGE("DeleteSurface: All surfaces destroyed, calling cleanUpHelper_");
        cleanUpHelper_();
    }
}
 	 
void RenderContextGL::SetCleanUpHelper(std::function<void()> func)
{
    cleanUpHelper_ = func;
}

void RenderContextGL::DestroySharedSource()
{
    int32_t count = surface_count_.load(std::memory_order_acquire);
    ROSEN_LOGE("DestroySharedSource: surface_count_= %{public}d", count);
    if (count > 0) {
        return;
    }

    if (drGPUContext_) {
        ROSEN_LOGE("DestroySharedSource: Cleaning GPUContext resources");
        drGPUContext_->PurgeUnlockedResources(false);
        drGPUContext_->FreeGpuResources();
        drGPUContext_->PerformDeferredCleanup(std::chrono::milliseconds(0));
        drGPUContext_ = nullptr;
    }

    if (eglContext_ != EGL_NO_CONTEXT) {
        ROSEN_LOGE("DestroySharedSource: eglContext_ is not null");
        if (!eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, eglContext_)) {
            ROSEN_LOGE("DestroySharedSource: eglMakeCurrent failed");
        }
        glFinish();
        eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }

    InvalidateCachedSurface(this);
    surface_ = nullptr;
}

void RenderContextGL::DestroyEGLSurface(EGLSurface surface)
{
    if (surface == eglSurface_) {
        InvalidateCachedSurface(this);
        surface_ = nullptr;
        eglSurface_ = EGL_NO_SURFACE;
    }
    if (!eglDestroySurface(eglDisplay_, surface)) {
        ROSEN_LOGE("Failed to DestroyEGLSurface surface %p, error is %x", surface, eglGetError());
    }
    DeleteSurface();
}

EGLSurface RenderContextGL::CreateEGLSurface(EGLNativeWindowType eglNativeWindow)
{
    if (!IsEglContextReady()) {
        ROSEN_LOGE("EGL context has not initialized");
        return EGL_NO_SURFACE;
    }
    nativeWindow_ = eglNativeWindow;

    eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

    EGLSurface surface = eglCreateWindowSurface(eglDisplay_, config_, nativeWindow_, NULL);
    if (surface == EGL_NO_SURFACE) {
        ROSEN_LOGW("Failed to create eglsurface!!! %x", eglGetError());
        return EGL_NO_SURFACE;
    }

    ROSEN_LOGD("CreateEGLSurface: %p", surface);

    InvalidateCachedSurface(this);
    surface_ = nullptr;
    eglSurface_ = surface;
    return surface;
}

bool RenderContextGL::SetUpGpuContext(std::shared_ptr<Drawing::GPUContext> drawingContext)
{
    if (drGPUContext_ != nullptr) {
        return true;
    }
    Drawing::GPUContextOptions options;
    auto drGPUContext = std::make_shared<Drawing::GPUContext>();
    if (!drGPUContext->BuildFromGL(options)) {
        ROSEN_LOGE("SetUpGpuContext drGPUContext is null");
        return false;
    }
    int maxResources = 0;
    size_t maxResourcesSize = 0;
    drGPUContext->GetResourceCacheLimits(&maxResources, &maxResourcesSize);
    if (maxResourcesSize > 0) {
        int cacheLimitsTimes = 2;
        drGPUContext->SetResourceCacheLimits(cacheLimitsTimes * maxResources, cacheLimitsTimes *
            std::fmin(maxResourcesSize, DEFAULT_SKIA_CACHE_SIZE));
    } else {
        drGPUContext->SetResourceCacheLimits(DEFAULT_SKIA_CACHE_COUNT, DEFAULT_SKIA_CACHE_SIZE);
    }
    drGPUContext_ = std::move(drGPUContext);
    return true;
}

std::shared_ptr<Drawing::Surface> RenderContextGL::AcquireSurface(int width, int height)
{
    if (width <= 0 || height <= 0) {
        return nullptr;
    }
    if (!SetUpGpuContext()) {
        ROSEN_LOGE("GPUContext is not ready!!!");
        return nullptr;
    }
    if (surface_ != nullptr) {
        std::lock_guard<std::mutex> lock(g_glStateMutex);
        auto it = g_glStates.find(this);
        if (it != g_glStates.end() &&
            it->second.surfaceCacheValid &&
            it->second.cachedWidth == width &&
            it->second.cachedHeight == height &&
            it->second.cachedColorSpace == colorSpace_ &&
            it->second.cachedEglSurface == eglSurface_ &&
            it->second.cachedEglContext == eglContext_) {
            return surface_;
        }
    }
    std::shared_ptr<Drawing::ColorSpace> colorSpace = nullptr;
    struct Drawing::FrameBuffer bufferInfo;
    bufferInfo.width = width;
    bufferInfo.height = height;
    bufferInfo.FBOID = 0;
    bufferInfo.Format = GL_RGBA8;
    bufferInfo.gpuContext = drGPUContext_;
    bufferInfo.colorType = Drawing::COLORTYPE_RGBA_8888;
    switch (colorSpace_) {
        // [planning] in order to stay consistant with the colorspace used before, we disabled
        // COLOR_GAMUT_SRGB to let the branch to default, then skColorSpace is set to nullptr
        case GRAPHIC_COLOR_GAMUT_DISPLAY_P3:
        case GRAPHIC_COLOR_GAMUT_DCI_P3:
            colorSpace = Drawing::ColorSpace::CreateRGB(Drawing::CMSTransferFuncType::SRGB,
                Drawing::CMSMatrixType::DCIP3);
            bufferInfo.Format = GL_RGBA16F;
            bufferInfo.colorType = Drawing::COLORTYPE_RGBA_F16;
            break;
        default:
            break;
    }

    bufferInfo.colorSpace = colorSpace;
    surface_ = std::make_shared<Drawing::Surface>();
    if (!surface_->Bind(bufferInfo)) {
        ROSEN_LOGW("Drawing::Surface surface_ is nullptr");
        InvalidateCachedSurface(this);
        surface_ = nullptr;
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(g_glStateMutex);
        auto& state = g_glStates[this];
        state.cachedWidth = width;
        state.cachedHeight = height;
        state.cachedColorSpace = colorSpace_;
        state.cachedEglSurface = eglSurface_;
        state.cachedEglContext = eglContext_;
        state.surfaceCacheValid = true;
    }

    ROSEN_LOGD("CreateCanvas successfully!!!");
    return surface_;
}

void RenderContextGL::RenderFrame()
{
    RS_TRACE_FUNC();
    // flush commands
    if (surface_ != nullptr && surface_->GetCanvas() != nullptr) {
        surface_->GetCanvas()->Flush();
    } else {
        ROSEN_LOGW("canvas is nullptr!!!");
    }
}

EGLint RenderContextGL::QueryEglBufferAge()
{
    if ((eglDisplay_ == nullptr) || (eglSurface_ == nullptr)) {
        ROSEN_LOGE("eglDisplay or eglSurface is nullptr");
        return EGL_UNKNOWN;
    }
    EGLint bufferAge = EGL_UNKNOWN;
    EGLBoolean ret = eglQuerySurface(eglDisplay_, eglSurface_, EGL_BUFFER_AGE_KHR, &bufferAge);
    if (ret == EGL_FALSE) {
        ROSEN_LOGE("eglQuerySurface is failed");
        return EGL_UNKNOWN;
    }
    return bufferAge;
}

void RenderContextGL::DamageFrame(const std::vector<RectI> &rects)
{
    if ((eglDisplay_ == EGL_NO_DISPLAY) || (eglSurface_ == EGL_NO_SURFACE)) {
        ROSEN_LOGE("eglDisplay or eglSurface is nullptr");
        return;
    }
    RS_TRACE_FUNC();

    auto setDamageRegionFunc = GetEGLSetDamageRegionKHRFunc();
    if (setDamageRegionFunc == nullptr) {
        return;
    }

    size_t size = rects.size();
    if (size == 0) {
        ROSEN_LOGD("invalid rects size");
        return;
    }

    std::vector<EGLint> eglRect(size * 4); // 4 is size of RectI.
    size_t index = 0;
    for (const RectI& rect : rects) {
        eglRect[index * 4] = rect.left_; // 4 is size of RectI.
        eglRect[index * 4 + 1] = rect.top_; // 4 is size of RectI.
        eglRect[index * 4 + 2] = rect.width_; // 4 is size of RectI, 2 is the index of the width_ subscript.
        eglRect[index * 4 + 3] = rect.height_; // 4 is size of RectI, 3 is the index of the height_ subscript.
        index++;
    }

    EGLBoolean ret = setDamageRegionFunc(eglDisplay_, eglSurface_, eglRect.data(), static_cast<EGLint>(size));
    if (ret == EGL_FALSE) {
        ROSEN_LOGE("eglSetDamageRegionKHR is failed");
    }
}

void RenderContextGL::ClearRedundantResources()
{
    RS_TRACE_FUNC();
    if (drGPUContext_ != nullptr) {
        ROSEN_LOGD("grContext clear redundant resources");
        drGPUContext_->Flush();
        // GPU resources that haven't been used in the past 10 seconds
        drGPUContext_->PerformDeferredCleanup(std::chrono::seconds(10));
    }
}

bool RenderContextGL::AbandonContext()
{
    InvalidateCachedSurface(this);
    surface_ = nullptr;
    if (eglDisplay_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(eglDisplay_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    return true;
}

void RenderContextGL::DestroyShareContext()
{
    eglDestroyContext(GetEGLDisplay(), eglShareContext_);
    eglShareContext_ = EGL_NO_CONTEXT;
    eglMakeCurrent(GetEGLDisplay(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

std::string RenderContextGL::GetShaderCacheSize() const
{
    return "";
}

std::string RenderContextGL::CleanAllShaderCache() const
{
    return "";
}

bool RenderContextGL::QueryMaxGpuBufferSize(uint32_t& maxWidth, uint32_t& maxHeight)
{
    ROSEN_LOGI("RenderContextGL::QueryMaxGpuBufferSize: using OpenGL backend");
    GLint maxTextureSize = 0;
    GLint maxRenderBufferSize = 0;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &maxRenderBufferSize);

    if (maxTextureSize <= 0 || maxRenderBufferSize <= 0) {
        ROSEN_LOGE("RenderContextGL::QueryMaxGpuBufferSize: failed to get GPU buffer size");
        return false;
    }

    maxWidth = static_cast<uint32_t>(std::min(maxTextureSize, maxRenderBufferSize));
    maxHeight = static_cast<uint32_t>(std::min(maxTextureSize, maxRenderBufferSize));

    ROSEN_LOGI("RenderContextGL::QueryMaxGpuBufferSize: GL_MAX_TEXTURE_SIZE = %{public}d,"
        "GL_MAX_RENDERBUFFER_SIZE = %{public}d, result = %{public}u",
        maxTextureSize, maxRenderBufferSize, maxWidth);
    return true;
}
} // namespace Rosen
} // namespace OHOS
