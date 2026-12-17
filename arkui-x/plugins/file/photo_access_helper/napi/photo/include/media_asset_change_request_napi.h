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

#ifndef INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_ASSET_CHANGE_REQUEST_NAPI_H_
#define INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_ASSET_CHANGE_REQUEST_NAPI_H_

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "file_asset.h"
#include "napi/native_api.h"
#include "napi/native_node_api.h"
#include "napi_error.h"

namespace OHOS {
namespace Media {
#define EXPORT __attribute__ ((visibility ("default")))

struct MediaAssetChangeRequestData {
    std::mutex mutex;
    int32_t photoType = MEDIA_TYPE_IMAGE;
    std::string extension;
    std::string title;
    std::string createdUri;
    std::vector<uint8_t> resourceBytes;
    std::string resourceFileUri;
    bool hasBytes = false;
    bool hasFileUri = false;
    std::shared_ptr<FileAsset> fileAsset;
};

class MediaAssetChangeRequestNapi {
public:
    EXPORT MediaAssetChangeRequestNapi();
    EXPORT ~MediaAssetChangeRequestNapi();

    EXPORT static napi_value Init(napi_env env, napi_value exports);
    std::shared_ptr<MediaAssetChangeRequestData> GetRequestData() const;
    static bool ApplyChangesSync(const std::shared_ptr<MediaAssetChangeRequestData> &data, int32_t &errCode);

private:
    static void Destructor(napi_env env, void *nativeObject, void *finalizeHint);
    static napi_value Constructor(napi_env env, napi_callback_info info);

    static napi_value JSCreateAssetRequest(napi_env env, napi_callback_info info);
    static napi_value JSCreateImageAssetRequest(napi_env env, napi_callback_info info);
    static napi_value JSCreateVideoAssetRequest(napi_env env, napi_callback_info info);
    static napi_value JSDeleteAssets(napi_env env, napi_callback_info info);

    static napi_value JSGetAsset(napi_env env, napi_callback_info info);
    static napi_value JSSetTitle(napi_env env, napi_callback_info info);
    static napi_value JSAddResource(napi_env env, napi_callback_info info);
    static napi_value JSGetWriteCacheHandler(napi_env env, napi_callback_info info);
    static napi_value JSSaveCameraPhoto(napi_env env, napi_callback_info info);
    static napi_value JSDiscardCameraPhoto(napi_env env, napi_callback_info info);
    static napi_value JSNoopVoid(napi_env env, napi_callback_info info);

    static napi_value CreateRequestObject(napi_env env, int32_t photoType, const std::string &extension,
        const std::string &title, const std::string &fileUri);

    static thread_local napi_ref constructor_;
    std::shared_ptr<MediaAssetChangeRequestData> data_;
};
} // namespace Media
} // namespace OHOS

#endif // INTERFACES_KITS_JS_MEDIALIBRARY_INCLUDE_MEDIA_ASSET_CHANGE_REQUEST_NAPI_H_
