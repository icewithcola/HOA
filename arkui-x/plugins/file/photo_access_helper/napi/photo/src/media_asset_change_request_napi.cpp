/*
 * Copyright (C) 2025 Huawei Device Co., Ltd.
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

#define MLOG_TAG "MediaAssetChangeRequestNapi"

#include "media_asset_change_request_napi.h"

#include <algorithm>
#include <cstring>

#include "file_asset_napi.h"
#include "log.h"
#include "medialibrary_client_errno.h"
#include "medialibrary_errno.h"
#include "medialibrary_napi_utils.h"
#include "photo_picker_napi.h"
#include "userfile_client.h"

namespace OHOS {
namespace Media {
namespace {
struct WriteCacheHandlerAsyncContext {
    napi_async_work work = nullptr;
    napi_deferred deferred = nullptr;
    std::shared_ptr<MediaAssetChangeRequestData> requestData;
    int32_t fd = -1;
    int32_t errorCode = 0;
};

static std::string ExtractExtension(const std::string &pathOrName, const std::string &fallback)
{
    auto slashPos = pathOrName.rfind('/');
    std::string base = (slashPos != std::string::npos) ? pathOrName.substr(slashPos + 1) : pathOrName;
    auto dotPos = base.rfind('.');
    if (dotPos == std::string::npos || dotPos + 1 >= base.size()) {
        return fallback;
    }
    return base.substr(dotPos + 1);
}

static std::string ExtractTitle(const std::string &displayName)
{
    auto slashPos = displayName.rfind('/');
    std::string base = (slashPos != std::string::npos) ? displayName.substr(slashPos + 1) : displayName;
    auto dotPos = base.rfind('.');
    if (dotPos == std::string::npos) {
        return base;
    }
    return base.substr(0, dotPos);
}

static void EnsureUserFileClientInitialized(napi_env env, napi_callback_info info)
{
    std::unique_lock<std::mutex> helperLock(PhotoPickerNapi::sUserFileClientMutex_);
    if (!UserFileClient::IsValid()) {
        UserFileClient::Init(env, info);
    }
}
} // namespace

thread_local napi_ref MediaAssetChangeRequestNapi::constructor_ = nullptr;

MediaAssetChangeRequestNapi::MediaAssetChangeRequestNapi()
    : data_(std::make_shared<MediaAssetChangeRequestData>())
{}

MediaAssetChangeRequestNapi::~MediaAssetChangeRequestNapi() = default;

void MediaAssetChangeRequestNapi::Destructor(napi_env env, void *nativeObject, void *finalizeHint)
{
    (void)env;
    (void)finalizeHint;
    auto *obj = reinterpret_cast<MediaAssetChangeRequestNapi *>(nativeObject);
    delete obj;
}

napi_value MediaAssetChangeRequestNapi::Constructor(napi_env env, napi_callback_info info)
{
    napi_value thisVar = nullptr;
    napi_status status = napi_get_cb_info(env, info, nullptr, nullptr, &thisVar, nullptr);
    if (status != napi_ok || thisVar == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    auto *obj = new (std::nothrow) MediaAssetChangeRequestNapi();
    if (obj == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    status = napi_wrap(env, thisVar, obj, MediaAssetChangeRequestNapi::Destructor, nullptr, nullptr);
    if (status != napi_ok) {
        delete obj;
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }
    return thisVar;
}

napi_value MediaAssetChangeRequestNapi::Init(napi_env env, napi_value exports)
{
    napi_property_descriptor properties[] = {
        DECLARE_NAPI_FUNCTION("getAsset", JSGetAsset),
        DECLARE_NAPI_FUNCTION("setTitle", JSSetTitle),
        DECLARE_NAPI_FUNCTION("addResource", JSAddResource),
        DECLARE_NAPI_FUNCTION("getWriteCacheHandler", JSGetWriteCacheHandler),
        DECLARE_NAPI_FUNCTION("saveCameraPhoto", JSSaveCameraPhoto),
        DECLARE_NAPI_FUNCTION("discardCameraPhoto", JSDiscardCameraPhoto),
        DECLARE_NAPI_FUNCTION("setOrientation", JSNoopVoid),
        DECLARE_NAPI_FUNCTION("setFavorite", JSNoopVoid),
        DECLARE_NAPI_FUNCTION("setHidden", JSNoopVoid),
        DECLARE_NAPI_FUNCTION("setUserComment", JSNoopVoid),
        DECLARE_NAPI_FUNCTION("setLocation", JSNoopVoid),
        DECLARE_NAPI_STATIC_FUNCTION("createAssetRequest", JSCreateAssetRequest),
        DECLARE_NAPI_STATIC_FUNCTION("createImageAssetRequest", JSCreateImageAssetRequest),
        DECLARE_NAPI_STATIC_FUNCTION("createVideoAssetRequest", JSCreateVideoAssetRequest),
        DECLARE_NAPI_STATIC_FUNCTION("deleteAssets", JSDeleteAssets),
    };

    napi_value ctor = nullptr;
    napi_status status = napi_define_class(env, "MediaAssetChangeRequest", NAPI_AUTO_LENGTH, Constructor, nullptr,
        sizeof(properties) / sizeof(properties[0]), properties, &ctor);
    if (status != napi_ok) {
        LOGE("Failed to define MediaAssetChangeRequest class");
        return exports;
    }

    status = napi_create_reference(env, ctor, 1, &constructor_);
    if (status != napi_ok) {
        LOGE("Failed to create MediaAssetChangeRequest constructor reference");
        return exports;
    }

    napi_set_named_property(env, exports, "MediaAssetChangeRequest", ctor);
    return exports;
}

std::shared_ptr<MediaAssetChangeRequestData> MediaAssetChangeRequestNapi::GetRequestData() const
{
    return data_;
}

napi_value MediaAssetChangeRequestNapi::CreateRequestObject(napi_env env, int32_t photoType,
    const std::string &extension, const std::string &title, const std::string &fileUri)
{
    napi_value ctor = nullptr;
    if (constructor_ == nullptr || napi_get_reference_value(env, constructor_, &ctor) != napi_ok || ctor == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    napi_value instance = nullptr;
    if (napi_new_instance(env, ctor, 0, nullptr, &instance) != napi_ok || instance == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    MediaAssetChangeRequestNapi *reqObj = nullptr;
    if (napi_unwrap(env, instance, reinterpret_cast<void **>(&reqObj)) != napi_ok || reqObj == nullptr ||
        reqObj->data_ == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    reqObj->data_->photoType = photoType;
    reqObj->data_->extension = extension;
    reqObj->data_->title = title;
    if (!fileUri.empty()) {
        reqObj->data_->resourceFileUri = fileUri;
        reqObj->data_->hasFileUri = true;
    }

    auto asset = std::make_shared<FileAsset>();
    asset->SetResultNapiType(ResultNapiType::TYPE_PHOTOACCESS_HELPER);
    asset->SetMediaType(static_cast<MediaType>(photoType));
    if (!title.empty() && !extension.empty()) {
        asset->SetTitle(title);
        asset->SetDisplayName(title + "." + extension);
    }
    reqObj->data_->fileAsset = asset;
    return instance;
}

napi_value MediaAssetChangeRequestNapi::JSCreateAssetRequest(napi_env env, napi_callback_info info)
{
    size_t argc = ARGS_FOUR;
    napi_value argv[ARGS_FOUR] = {nullptr};
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));
    NAPI_ASSERT(env, argc >= static_cast<size_t>(ARGS_TWO), "createAssetRequest requires at least 2 arguments");

    EnsureUserFileClientInitialized(env, info);

    int32_t photoType = MEDIA_TYPE_IMAGE;
    std::string extension;
    std::string title;
    size_t optionsIdx = static_cast<size_t>(ARGS_THREE);

    napi_valuetype arg1Type = napi_undefined;
    NAPI_CALL(env, napi_typeof(env, argv[ARGS_ONE], &arg1Type));
    if (arg1Type == napi_number) {
        NAPI_ASSERT(env, argc >= static_cast<size_t>(ARGS_THREE),
            "createAssetRequest(context, photoType, extension) requires 3 arguments");
        napi_get_value_int32(env, argv[ARGS_ONE], &photoType);
        MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_TWO], extension);
        optionsIdx = static_cast<size_t>(ARGS_THREE);
    } else if (arg1Type == napi_string) {
        std::string displayName;
        MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_ONE], displayName);
        extension = ExtractExtension(displayName, "png");
        title = ExtractTitle(displayName);
        optionsIdx = static_cast<size_t>(ARGS_TWO);
    } else {
        NAPI_ASSERT(env, false, "Invalid argument type for createAssetRequest");
    }

    if (argc > optionsIdx) {
        napi_valuetype optType = napi_undefined;
        if (napi_typeof(env, argv[optionsIdx], &optType) == napi_ok && optType == napi_object) {
            bool hasTitleProp = false;
            if (napi_has_named_property(env, argv[optionsIdx], "title", &hasTitleProp) == napi_ok && hasTitleProp) {
                napi_value titleVal = nullptr;
                napi_get_named_property(env, argv[optionsIdx], "title", &titleVal);
                MediaLibraryNapiUtils::GetParamStringPathMax(env, titleVal, title);
            }
        }
    }

    if (extension.empty()) {
        extension = (photoType == MEDIA_TYPE_VIDEO) ? "mp4" : "png";
    }
    return CreateRequestObject(env, photoType, extension, title, "");
}

napi_value MediaAssetChangeRequestNapi::JSCreateImageAssetRequest(napi_env env, napi_callback_info info)
{
    size_t argc = ARGS_TWO;
    napi_value argv[ARGS_TWO] = {nullptr};
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));
    NAPI_ASSERT(env, argc >= static_cast<size_t>(ARGS_TWO), "createImageAssetRequest requires 2 arguments");

    EnsureUserFileClientInitialized(env, info);

    std::string fileUri;
    MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_ONE], fileUri);
    std::string ext = ExtractExtension(fileUri, "jpg");
    return CreateRequestObject(env, MEDIA_TYPE_IMAGE, ext, "", fileUri);
}

napi_value MediaAssetChangeRequestNapi::JSCreateVideoAssetRequest(napi_env env, napi_callback_info info)
{
    size_t argc = ARGS_TWO;
    napi_value argv[ARGS_TWO] = {nullptr};
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));
    NAPI_ASSERT(env, argc >= static_cast<size_t>(ARGS_TWO), "createVideoAssetRequest requires 2 arguments");

    EnsureUserFileClientInitialized(env, info);

    std::string fileUri;
    MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_ONE], fileUri);
    std::string ext = ExtractExtension(fileUri, "mp4");
    return CreateRequestObject(env, MEDIA_TYPE_VIDEO, ext, "", fileUri);
}

napi_value MediaAssetChangeRequestNapi::JSDeleteAssets(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_deferred deferred = nullptr;
    napi_value promise = nullptr;
    NAPI_CALL(env, napi_create_promise(env, &deferred, &promise));
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    napi_resolve_deferred(env, deferred, undef);
    return promise;
}

napi_value MediaAssetChangeRequestNapi::JSGetAsset(napi_env env, napi_callback_info info)
{
    napi_value thisVar = nullptr;
    NAPI_CALL(env, napi_get_cb_info(env, info, nullptr, nullptr, &thisVar, nullptr));

    MediaAssetChangeRequestNapi *reqObj = nullptr;
    napi_status status = napi_unwrap(env, thisVar, reinterpret_cast<void **>(&reqObj));
    if (status != napi_ok || reqObj == nullptr || reqObj->data_ == nullptr || reqObj->data_->fileAsset == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }

    std::shared_ptr<FileAsset> asset = reqObj->data_->fileAsset;
    napi_value jsAsset = FileAssetNapi::CreatePhotoAsset(env, asset);
    if (jsAsset == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }
    return jsAsset;
}

napi_value MediaAssetChangeRequestNapi::JSSetTitle(napi_env env, napi_callback_info info)
{
    size_t argc = ARGS_ONE;
    napi_value argv[ARGS_ONE] = {nullptr};
    napi_value thisVar = nullptr;
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, &thisVar, nullptr));

    MediaAssetChangeRequestNapi *reqObj = nullptr;
    if (napi_unwrap(env, thisVar, reinterpret_cast<void **>(&reqObj)) == napi_ok &&
        reqObj != nullptr && reqObj->data_ != nullptr && argc >= static_cast<size_t>(ARGS_ONE)) {
        std::string title;
        MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_ZERO], title);
        std::lock_guard<std::mutex> lock(reqObj->data_->mutex);
        reqObj->data_->title = title;
        if (reqObj->data_->fileAsset != nullptr) {
            reqObj->data_->fileAsset->SetTitle(title);
            if (!reqObj->data_->extension.empty()) {
                reqObj->data_->fileAsset->SetDisplayName(title + "." + reqObj->data_->extension);
            }
        }
    }

    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

napi_value MediaAssetChangeRequestNapi::JSAddResource(napi_env env, napi_callback_info info)
{
    size_t argc = ARGS_TWO;
    napi_value argv[ARGS_TWO] = {nullptr};
    napi_value thisVar = nullptr;
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, &thisVar, nullptr));
    NAPI_ASSERT(env, argc >= static_cast<size_t>(ARGS_TWO), "addResource requires 2 arguments");

    MediaAssetChangeRequestNapi *reqObj = nullptr;
    NAPI_ASSERT(env, napi_unwrap(env, thisVar, reinterpret_cast<void **>(&reqObj)) == napi_ok &&
        reqObj != nullptr && reqObj->data_ != nullptr, "Failed to unwrap MediaAssetChangeRequest");

    napi_valuetype dataType = napi_undefined;
    NAPI_CALL(env, napi_typeof(env, argv[ARGS_ONE], &dataType));

    std::lock_guard<std::mutex> lock(reqObj->data_->mutex);
    if (dataType == napi_string) {
        std::string fileUri;
        MediaLibraryNapiUtils::GetParamStringPathMax(env, argv[ARGS_ONE], fileUri);
        reqObj->data_->resourceFileUri = fileUri;
        reqObj->data_->hasFileUri = true;
        reqObj->data_->hasBytes = false;
        reqObj->data_->resourceBytes.clear();
    } else {
        bool isArrayBuffer = false;
        bool isTypedArray = false;
        napi_is_arraybuffer(env, argv[ARGS_ONE], &isArrayBuffer);
        napi_is_typedarray(env, argv[ARGS_ONE], &isTypedArray);
        if (isArrayBuffer) {
            void *raw = nullptr;
            size_t len = 0;
            NAPI_CALL(env, napi_get_arraybuffer_info(env, argv[ARGS_ONE], &raw, &len));
            reqObj->data_->resourceBytes.resize(len);
            if (len > 0 && raw != nullptr) {
                std::memcpy(reqObj->data_->resourceBytes.data(), raw, len);
            }
            reqObj->data_->hasBytes = true;
            reqObj->data_->hasFileUri = false;
            reqObj->data_->resourceFileUri.clear();
        } else if (isTypedArray) {
            napi_typedarray_type taType;
            size_t length = 0;
            void *raw = nullptr;
            napi_value arrayBuf = nullptr;
            size_t byteOffset = 0;
            NAPI_CALL(env, napi_get_typedarray_info(env, argv[ARGS_ONE], &taType, &length, &raw,
                &arrayBuf, &byteOffset));
            size_t byteLength = 0;
            void *bufPtr = nullptr;
            if (arrayBuf != nullptr &&
                napi_get_arraybuffer_info(env, arrayBuf, &bufPtr, &byteLength) == napi_ok &&
                bufPtr != nullptr && raw != nullptr) {
                size_t copyLen = (byteOffset <= byteLength) ? std::min(length, byteLength - byteOffset) : 0;
                if (taType == napi_uint16_array || taType == napi_int16_array) {
                    copyLen = std::min(length * 2, byteLength - byteOffset);
                } else if (taType == napi_uint32_array || taType == napi_int32_array || taType == napi_float32_array) {
                    copyLen = std::min(length * 4, byteLength - byteOffset);
                } else if (taType == napi_float64_array || taType == napi_bigint64_array ||
                    taType == napi_biguint64_array) {
                    copyLen = std::min(length * 8, byteLength - byteOffset);
                }
                reqObj->data_->resourceBytes.resize(copyLen);
                if (copyLen > 0) {
                    std::memcpy(reqObj->data_->resourceBytes.data(), raw, copyLen);
                }
                reqObj->data_->hasBytes = true;
                reqObj->data_->hasFileUri = false;
                reqObj->data_->resourceFileUri.clear();
            }
        } else {
            NAPI_ASSERT(env, false, "Unsupported resource data type");
        }
    }

    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

napi_value MediaAssetChangeRequestNapi::JSGetWriteCacheHandler(napi_env env, napi_callback_info info)
{
    napi_value thisVar = nullptr;
    NAPI_CALL(env, napi_get_cb_info(env, info, nullptr, nullptr, &thisVar, nullptr));

    MediaAssetChangeRequestNapi *reqObj = nullptr;
    NAPI_ASSERT(env, napi_unwrap(env, thisVar, reinterpret_cast<void **>(&reqObj)) == napi_ok &&
        reqObj != nullptr && reqObj->data_ != nullptr, "Failed to unwrap MediaAssetChangeRequest");

    EnsureUserFileClientInitialized(env, info);

    auto *ctx = new (std::nothrow) WriteCacheHandlerAsyncContext();
    if (ctx == nullptr) {
        napi_value undef = nullptr;
        napi_get_undefined(env, &undef);
        return undef;
    }
    ctx->requestData = reqObj->data_;

    napi_value promise = nullptr;
    NAPI_CALL(env, napi_create_promise(env, &ctx->deferred, &promise));

    napi_value resourceName = nullptr;
    napi_create_string_utf8(env, "getWriteCacheHandler", NAPI_AUTO_LENGTH, &resourceName);
    napi_create_async_work(
        env, nullptr, resourceName,
        [](napi_env, void *raw) {
            auto *c = static_cast<WriteCacheHandlerAsyncContext *>(raw);
            if (c == nullptr || c->requestData == nullptr) {
                return;
            }
            std::lock_guard<std::mutex> lock(c->requestData->mutex);
            if (c->requestData->createdUri.empty()) {
                int32_t errCode = 0;
                std::string uri = UserFileClient::InsertExt(c->requestData->photoType,
                    c->requestData->extension, c->requestData->title, errCode);
                if (uri.empty()) {
                    c->errorCode = (errCode == E_PERMISSION_DENIED) ? OHOS_PERMISSION_DENIED_CODE : JS_INNER_FAIL;
                    return;
                }
                c->requestData->createdUri = uri;
                if (c->requestData->fileAsset != nullptr) {
                    c->requestData->fileAsset->SetUri(uri);
                }
            }
            c->fd = UserFileClient::OpenAssetWriteFd(c->requestData->createdUri);
            if (c->fd < 0) {
                c->errorCode = JS_INNER_FAIL;
            }
        },
        [](napi_env env, napi_status, void *raw) {
            auto *c = static_cast<WriteCacheHandlerAsyncContext *>(raw);
            if (c == nullptr) {
                return;
            }
            if (c->fd >= 0 && c->errorCode == 0) {
                napi_value fdVal = nullptr;
                napi_create_int32(env, c->fd, &fdVal);
                napi_resolve_deferred(env, c->deferred, fdVal);
            } else {
                napi_value errObj = nullptr;
                MediaLibraryNapiUtils::CreateNapiErrorObject(env, errObj,
                    c->errorCode != 0 ? c->errorCode : JS_INNER_FAIL, "Failed to open write cache handler");
                napi_reject_deferred(env, c->deferred, errObj);
            }
            if (c->work != nullptr) {
                napi_delete_async_work(env, c->work);
            }
            delete c;
        },
        ctx, &ctx->work);
    napi_queue_async_work(env, ctx->work);
    return promise;
}

napi_value MediaAssetChangeRequestNapi::JSSaveCameraPhoto(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

napi_value MediaAssetChangeRequestNapi::JSDiscardCameraPhoto(napi_env env, napi_callback_info info)
{
    napi_value thisVar = nullptr;
    NAPI_CALL(env, napi_get_cb_info(env, info, nullptr, nullptr, &thisVar, nullptr));
    MediaAssetChangeRequestNapi *reqObj = nullptr;
    if (napi_unwrap(env, thisVar, reinterpret_cast<void **>(&reqObj)) == napi_ok &&
        reqObj != nullptr && reqObj->data_ != nullptr) {
        std::lock_guard<std::mutex> lock(reqObj->data_->mutex);
        reqObj->data_->resourceBytes.clear();
        reqObj->data_->resourceFileUri.clear();
        reqObj->data_->hasBytes = false;
        reqObj->data_->hasFileUri = false;
    }
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

napi_value MediaAssetChangeRequestNapi::JSNoopVoid(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undef = nullptr;
    napi_get_undefined(env, &undef);
    return undef;
}

bool MediaAssetChangeRequestNapi::ApplyChangesSync(const std::shared_ptr<MediaAssetChangeRequestData> &data,
    int32_t &errCode)
{
    if (data == nullptr) {
        errCode = JS_INNER_FAIL;
        return false;
    }
    std::lock_guard<std::mutex> lock(data->mutex);

    if (data->createdUri.empty()) {
        int32_t insertErr = 0;
        std::string uri = UserFileClient::InsertExt(data->photoType, data->extension, data->title, insertErr);
        if (uri.empty()) {
            errCode = (insertErr == E_PERMISSION_DENIED) ? OHOS_PERMISSION_DENIED_CODE : JS_INNER_FAIL;
            return false;
        }
        data->createdUri = uri;
        if (data->fileAsset != nullptr) {
            data->fileAsset->SetUri(uri);
        }
    }

    if (data->hasBytes) {
        if (!UserFileClient::WriteAssetBytes(data->createdUri, data->resourceBytes.data(),
            data->resourceBytes.size())) {
            errCode = JS_INNER_FAIL;
            return false;
        }
    } else if (data->hasFileUri) {
        if (!UserFileClient::WriteAssetFromFile(data->createdUri, data->resourceFileUri)) {
            errCode = JS_INNER_FAIL;
            return false;
        }
    }
    return true;
}
} // namespace Media
} // namespace OHOS
