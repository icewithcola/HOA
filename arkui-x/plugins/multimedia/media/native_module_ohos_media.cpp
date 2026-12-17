/*
 * Copyright (C) 2024 Huawei Device Co., Ltd.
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

#include "native_module_ohos_media.h"
#include "media_log.h"
#include <algorithm>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>
#ifdef ANDROID_PLATFORM
#include "player_jni.h"
#include "recorder_jni.h"
#include "avmetadatahelper_jni.h"
#include "plugin_utils.h"
#endif

namespace {
    constexpr OHOS::HiviewDFX::HiLogLabel LABEL = {LOG_CORE, LOG_DOMAIN_PLAYER, "JSMediaModule"};

struct MediaSourceFnHolder {
    napi_env env = nullptr;
    napi_ref ref = nullptr;
};

static void CleanupMediaSourceFnHolder(void *arg)
{
    auto *holder = static_cast<MediaSourceFnHolder *>(arg);
    if (holder == nullptr) {
        return;
    }
    if (holder->env != nullptr && holder->ref != nullptr) {
        napi_delete_reference(holder->env, holder->ref);
    }
    delete holder;
}

static bool HasMediaExtension(const std::string &name)
{
    auto dotPos = name.rfind('.');
    if (dotPos == std::string::npos) {
        return false;
    }
    std::string ext = name.substr(dotPos + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const char *const kMediaExts[] = {
        "mp3", "flac", "m4a", "aac", "ogg", "opus", "wav", "wma",
        "mp4", "mkv", "webm", "ts", "m3u8", "mov", "3gp", "amr"
    };
    for (const char *candidate : kMediaExts) {
        if (ext == candidate) {
            return true;
        }
    }
    return false;
}

static bool IsMetadataOrTempFile(const std::string &name)
{
    auto dotPos = name.rfind('.');
    if (dotPos == std::string::npos) {
        return false;
    }
    std::string ext = name.substr(dotPos + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == "json" || ext == "tmp" || ext == "part" || ext == "lock" || ext == "txt";
}

static napi_value JsCreateMediaSourceWithDirectory(napi_env env, napi_callback_info info)
{
    napi_value undefinedResult = nullptr;
    napi_get_undefined(env, &undefinedResult);

    size_t argc = 1;
    napi_value args[1] = {nullptr};
    void *data = nullptr;
    if (napi_get_cb_info(env, info, &argc, args, nullptr, &data) != napi_ok || argc < 1) {
        return undefinedResult;
    }
    napi_valuetype valueType = napi_undefined;
    if (napi_typeof(env, args[0], &valueType) != napi_ok || valueType != napi_string) {
        return undefinedResult;
    }

    size_t strLen = 0;
    if (napi_get_value_string_utf8(env, args[0], nullptr, 0, &strLen) != napi_ok || strLen == 0) {
        return undefinedResult;
    }
    std::string dirPath(strLen, '\0');
    if (napi_get_value_string_utf8(env, args[0], dirPath.data(), strLen + 1, &strLen) != napi_ok) {
        return undefinedResult;
    }

    DIR *dir = opendir(dirPath.c_str());
    if (dir == nullptr) {
        return undefinedResult;
    }

    std::string bestMediaFile;
    std::string fallbackFile;
    struct dirent *entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name(entry->d_name);
        if (name.empty() || name[0] == '.') {
            continue;
        }
        std::string fullPath = dirPath;
        if (fullPath.back() != '/') {
            fullPath.push_back('/');
        }
        fullPath += name;

        struct stat st {};
        if (stat(fullPath.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
            continue;
        }
        if (HasMediaExtension(name)) {
            bestMediaFile = fullPath;
            break;
        }
        if (!IsMetadataOrTempFile(name) && fallbackFile.empty()) {
            fallbackFile = fullPath;
        }
    }
    closedir(dir);

    std::string targetPath = !bestMediaFile.empty() ? bestMediaFile : fallbackFile;
    if (targetPath.empty()) {
        return undefinedResult;
    }

    auto *holder = static_cast<MediaSourceFnHolder *>(data);
    if (holder == nullptr || holder->ref == nullptr) {
        return undefinedResult;
    }
    napi_value createWithUrlFn = nullptr;
    if (napi_get_reference_value(env, holder->ref, &createWithUrlFn) != napi_ok || createWithUrlFn == nullptr) {
        return undefinedResult;
    }

    napi_value global = nullptr;
    napi_get_global(env, &global);
    napi_value urlArg = nullptr;
    napi_create_string_utf8(env, targetPath.c_str(), targetPath.size(), &urlArg);
    napi_value mediaSource = nullptr;
    if (napi_call_function(env, global, createWithUrlFn, 1, &urlArg, &mediaSource) != napi_ok ||
        mediaSource == nullptr) {
        return undefinedResult;
    }
    return mediaSource;
}

static napi_value CreateRejectedPromise(napi_env env, int32_t code, const char *message)
{
    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }
    napi_value errObj = nullptr;
    napi_value errMsg = nullptr;
    napi_create_string_utf8(env, message, NAPI_AUTO_LENGTH, &errMsg);
    napi_create_error(env, nullptr, errMsg, &errObj);
    napi_value codeVal = nullptr;
    napi_create_int32(env, code, &codeVal);
    napi_set_named_property(env, errObj, "code", codeVal);
    napi_reject_deferred(env, deferred, errObj);
    return promise;
}

static napi_value CreateResolvedUndefinedPromise(napi_env env)
{
    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    napi_resolve_deferred(env, deferred, undef);
    return promise;
}

static napi_value DownloaderNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

static napi_value DownloaderAddTask(napi_env env, napi_callback_info info)
{
    (void)info;
    return CreateRejectedPromise(env, 5400103, "AVDownloaderManager is not supported on this platform");
}

static napi_value DownloaderGetTaskCacheDirectory(napi_env env, napi_callback_info info)
{
    (void)info;
    return CreateRejectedPromise(env, 5400103, "AVDownloaderManager cache directory is unavailable");
}

static napi_value DownloaderResolveVoid(napi_env env, napi_callback_info info)
{
    (void)info;
    return CreateResolvedUndefinedPromise(env);
}

static napi_value JsCreateAVDownloaderManager(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    napi_value manager = nullptr;
    napi_create_object(env, &manager);
    napi_property_descriptor props[] = {
        DECLARE_NAPI_FUNCTION("onStatusChange", DownloaderNoop),
        DECLARE_NAPI_FUNCTION("offStatusChange", DownloaderNoop),
        DECLARE_NAPI_FUNCTION("addAVDownloadTask", DownloaderAddTask),
        DECLARE_NAPI_FUNCTION("getTaskCacheDirectory", DownloaderGetTaskCacheDirectory),
        DECLARE_NAPI_FUNCTION("pauseAVDownloadTask", DownloaderResolveVoid),
        DECLARE_NAPI_FUNCTION("resumeAVDownloadTask", DownloaderResolveVoid),
        DECLARE_NAPI_FUNCTION("removeAVDownloadTask", DownloaderResolveVoid),
        DECLARE_NAPI_FUNCTION("clearAllAVDownloadTasks", DownloaderResolveVoid),
    };
    napi_define_properties(env, manager, sizeof(props) / sizeof(props[0]), props);
    napi_resolve_deferred(env, deferred, manager);
    return promise;
}
}

/*
 * Function registering all props and functions of ohos.media module
 * which involves player and the recorder
 */
static napi_value Export(napi_env env, napi_value exports)
{
    MEDIA_LOGD("Export() is called");

    OHOS::Media::MediaEnumNapi::Init(env, exports);

#ifdef SUPPORT_METADATA
    OHOS::Media::AVMetadataExtractorNapi::Init(env, exports);
#endif
#ifdef SUPPORT_PLAYER_API9
    OHOS::Media::AVPlayerNapi::Init(env, exports);
#endif
#ifdef SUPPORT_RECORDER_API9
    OHOS::Media::AVRecorderNapi::Init(env, exports);
#endif
    OHOS::Media::MediaSourceNapi::Init(env, exports);

    MediaSourceFnHolder *holder = nullptr;
    napi_value createWithUrlFn = nullptr;
    if (napi_get_named_property(env, exports, "createMediaSourceWithUrl", &createWithUrlFn) == napi_ok &&
        createWithUrlFn != nullptr) {
        holder = new (std::nothrow) MediaSourceFnHolder();
        if (holder != nullptr) {
            holder->env = env;
            if (napi_create_reference(env, createWithUrlFn, 1, &holder->ref) == napi_ok) {
                napi_add_env_cleanup_hook(env, CleanupMediaSourceFnHolder, holder);
            } else {
                delete holder;
                holder = nullptr;
            }
        }
    }

    napi_property_descriptor extraProps[] = {
        {"createMediaSourceWithDirectory", nullptr, JsCreateMediaSourceWithDirectory,
            nullptr, nullptr, nullptr, napi_writable, holder},
        {"createAVDownloaderManager", nullptr, JsCreateAVDownloaderManager,
            nullptr, nullptr, nullptr, napi_writable, nullptr},
    };
    napi_define_properties(env, exports, sizeof(extraProps) / sizeof(extraProps[0]), extraProps);

    return exports;
}

/*
 * module define
 */
static napi_module g_module = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = Export,
    .nm_modname = "multimedia.media",
    .nm_priv = (reinterpret_cast<void*>(0)),
    .reserved = {0}
};

#ifdef ANDROID_PLATFORM
static void MediaJniRegister()
{
    const char player_className[] = "ohos.ace.plugin.playerplugin.PlayerPlugin";
    const char recorder_className[] = "ohos.ace.plugin.recorderplugin.RecorderPlugin";
    const char helper_className[] = "ohos.ace.plugin.avmetadatahelperplugin.AVMetadataHelperPlugin";
    ARKUI_X_Plugin_RegisterJavaPlugin(&OHOS::Plugin::PlayerJni::Register, player_className);
    ARKUI_X_Plugin_RegisterJavaPlugin(&OHOS::Plugin::RecorderJni::Register, recorder_className);
    ARKUI_X_Plugin_RegisterJavaPlugin(&OHOS::Plugin::AVMetadataHelperJni::Register, helper_className);
}
#endif

/*
 * module register
 */
extern "C" __attribute__((constructor)) void RegisterModule(void)
{
#ifdef ANDROID_PLATFORM
    MediaJniRegister();
#endif
    MEDIA_LOGD("RegisterModule() is called");
    napi_module_register(&g_module);
}
