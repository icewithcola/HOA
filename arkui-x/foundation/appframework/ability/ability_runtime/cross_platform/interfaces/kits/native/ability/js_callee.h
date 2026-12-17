/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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

#ifndef FOUNDATION_ABILITY_RUNTIME_CROSS_PLATFORM_INTERFACES_KITS_NATIVE_ABILITY_JS_CALLEE_H
#define FOUNDATION_ABILITY_RUNTIME_CROSS_PLATFORM_INTERFACES_KITS_NATIVE_ABILITY_JS_CALLEE_H

#include <map>
#include <memory>
#include <string>

#include "napi/native_api.h"

namespace OHOS {
namespace AbilityRuntime {
namespace Platform {

class JsCallee final : public std::enable_shared_from_this<JsCallee> {
public:
    JsCallee() = default;
    ~JsCallee() = default;

    static void Finalizer(napi_env env, void* data, void* hint);
    static napi_value On(napi_env env, napi_callback_info info);
    static napi_value Off(napi_env env, napi_callback_info info);

    bool HasMethod(const std::string& method) const;
    bool Dispatch(napi_env env, const std::string& method, const std::string& payload,
        std::string* replyPayload = nullptr);
    void Clear(napi_env env);

private:
    napi_value OnRegister(napi_env env, napi_callback_info info);
    napi_value OnUnregister(napi_env env, napi_callback_info info);

    std::map<std::string, napi_ref> callbacks_;
};

napi_value CreateJsCallee(napi_env env, const std::shared_ptr<JsCallee>& callee);
napi_value CreateJsCalleeMessageSequence(napi_env env, const std::string& initialPayload = "");

} // namespace Platform
} // namespace AbilityRuntime
} // namespace OHOS
#endif // FOUNDATION_ABILITY_RUNTIME_CROSS_PLATFORM_INTERFACES_KITS_NATIVE_ABILITY_JS_CALLEE_H
