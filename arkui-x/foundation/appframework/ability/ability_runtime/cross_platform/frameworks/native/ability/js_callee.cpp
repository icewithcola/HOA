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

#include "js_callee.h"

#include <cstdint>
#include <vector>

#include "ability_business_error.h"
#include "hilog.h"
#include "js_error_utils.h"
#include "js_runtime_utils.h"
#include "napi/native_common.h"

namespace OHOS {
namespace AbilityRuntime {
namespace Platform {
namespace {
constexpr size_t ARGC_ONE = 1;
constexpr size_t ARGC_TWO = 2;
constexpr int32_t DEFAULT_PARCEL_CAPACITY = 204800;

struct ParcelItem {
    enum class Kind {
        STRING,
        INT,
        DOUBLE,
        BOOLEAN,
        STRING_ARRAY,
    };
    Kind kind = Kind::STRING;
    std::string strVal;
    int64_t intVal = 0;
    double doubleVal = 0.0;
    bool boolVal = false;
    std::vector<std::string> strArrayVal;
};

struct JsMessageSequenceState {
    std::vector<ParcelItem> items;
    size_t readIndex = 0;
    int32_t capacity = DEFAULT_PARCEL_CAPACITY;
};

void FinalizeMessageSequence(napi_env env, void* data, void* hint)
{
    (void)env;
    (void)hint;
    delete static_cast<JsMessageSequenceState*>(data);
}

JsMessageSequenceState* UnwrapMessageSequence(napi_env env, napi_callback_info info, size_t* argc = nullptr,
    napi_value* argv = nullptr, napi_value* thisOut = nullptr)
{
    napi_value thisVar = nullptr;
    if (napi_get_cb_info(env, info, argc, argv, &thisVar, nullptr) != napi_ok || thisVar == nullptr) {
        return nullptr;
    }
    if (thisOut != nullptr) {
        *thisOut = thisVar;
    }
    void* data = nullptr;
    if (napi_unwrap(env, thisVar, &data) != napi_ok) {
        return nullptr;
    }
    return static_cast<JsMessageSequenceState*>(data);
}

napi_value MsgSeqWriteString(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    std::string val;
    bool ok = state != nullptr && argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], val);
    if (ok) {
        ParcelItem item;
        item.kind = ParcelItem::Kind::STRING;
        item.strVal = std::move(val);
        state->items.push_back(std::move(item));
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReadString(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state == nullptr) {
        return CreateJsValue(env, std::string());
    }
    while (state->readIndex < state->items.size()) {
        const auto& item = state->items[state->readIndex++];
        if (item.kind == ParcelItem::Kind::STRING) {
            return CreateJsValue(env, item.strVal);
        }
    }
    return CreateJsValue(env, std::string());
}

napi_value MsgSeqWriteInt(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    int64_t val = 0;
    bool ok = state != nullptr && argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], val);
    if (ok) {
        ParcelItem item;
        item.kind = ParcelItem::Kind::INT;
        item.intVal = val;
        state->items.push_back(std::move(item));
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReadInt(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state == nullptr) {
        return CreateJsValue(env, int32_t(0));
    }
    while (state->readIndex < state->items.size()) {
        const auto& item = state->items[state->readIndex++];
        if (item.kind == ParcelItem::Kind::INT) {
            return CreateJsValue(env, static_cast<int32_t>(item.intVal));
        }
    }
    return CreateJsValue(env, int32_t(0));
}

napi_value MsgSeqReadLong(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state == nullptr) {
        return CreateJsValue(env, int64_t(0));
    }
    while (state->readIndex < state->items.size()) {
        const auto& item = state->items[state->readIndex++];
        if (item.kind == ParcelItem::Kind::INT) {
            return CreateJsValue(env, item.intVal);
        }
    }
    return CreateJsValue(env, int64_t(0));
}

napi_value MsgSeqWriteDouble(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    double val = 0.0;
    bool ok = state != nullptr && argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], val);
    if (ok) {
        ParcelItem item;
        item.kind = ParcelItem::Kind::DOUBLE;
        item.doubleVal = val;
        state->items.push_back(std::move(item));
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReadDouble(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state == nullptr) {
        return CreateJsValue(env, 0.0);
    }
    while (state->readIndex < state->items.size()) {
        const auto& item = state->items[state->readIndex++];
        if (item.kind == ParcelItem::Kind::DOUBLE) {
            return CreateJsValue(env, item.doubleVal);
        }
    }
    return CreateJsValue(env, 0.0);
}

napi_value MsgSeqWriteBoolean(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    bool val = false;
    bool ok = state != nullptr && argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], val);
    if (ok) {
        ParcelItem item;
        item.kind = ParcelItem::Kind::BOOLEAN;
        item.boolVal = val;
        state->items.push_back(std::move(item));
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReadBoolean(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state == nullptr) {
        return CreateJsValue(env, false);
    }
    while (state->readIndex < state->items.size()) {
        const auto& item = state->items[state->readIndex++];
        if (item.kind == ParcelItem::Kind::BOOLEAN) {
            return CreateJsValue(env, item.boolVal);
        }
    }
    return CreateJsValue(env, false);
}

napi_value MsgSeqWriteStringArray(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    bool isArray = false;
    if (state == nullptr || argc < ARGC_ONE || napi_is_array(env, argv[0], &isArray) != napi_ok || !isArray) {
        return CreateJsValue(env, false);
    }
    uint32_t len = 0;
    napi_get_array_length(env, argv[0], &len);
    ParcelItem item;
    item.kind = ParcelItem::Kind::STRING_ARRAY;
    item.strArrayVal.reserve(len);
    for (uint32_t i = 0; i < len; ++i) {
        napi_value elem = nullptr;
        std::string s;
        if (napi_get_element(env, argv[0], i, &elem) == napi_ok && ConvertFromJsValue(env, elem, s)) {
            item.strArrayVal.push_back(std::move(s));
        } else {
            item.strArrayVal.emplace_back();
        }
    }
    state->items.push_back(std::move(item));
    return CreateJsValue(env, true);
}

napi_value MsgSeqReadStringArray(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state != nullptr) {
        while (state->readIndex < state->items.size()) {
            const auto& item = state->items[state->readIndex++];
            if (item.kind == ParcelItem::Kind::STRING_ARRAY) {
                return CreateNativeArray(env, item.strArrayVal);
            }
        }
    }
    napi_value empty = nullptr;
    napi_create_array_with_length(env, 0, &empty);
    return empty;
}

napi_value MsgSeqWriteParcelable(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    napi_value thisVar = nullptr;
    auto* state = UnwrapMessageSequence(env, info, &argc, argv, &thisVar);
    if (state == nullptr || argc < ARGC_ONE || !CheckTypeForNapiValue(env, argv[0], napi_object)) {
        return CreateJsValue(env, false);
    }
    napi_value fn = nullptr;
    if (napi_get_named_property(env, argv[0], "marshalling", &fn) != napi_ok ||
        !CheckTypeForNapiValue(env, fn, napi_function)) {
        return CreateJsValue(env, false);
    }
    napi_value ret = nullptr;
    if (napi_call_function(env, argv[0], fn, 1, &thisVar, &ret) != napi_ok) {
        return CreateJsValue(env, false);
    }
    bool ok = true;
    if (ret != nullptr && CheckTypeForNapiValue(env, ret, napi_boolean)) {
        ConvertFromJsValue(env, ret, ok);
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReadParcelable(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    napi_value thisVar = nullptr;
    auto* state = UnwrapMessageSequence(env, info, &argc, argv, &thisVar);
    if (state == nullptr || argc < ARGC_ONE || !CheckTypeForNapiValue(env, argv[0], napi_object)) {
        return CreateJsValue(env, false);
    }
    napi_value fn = nullptr;
    if (napi_get_named_property(env, argv[0], "unmarshalling", &fn) != napi_ok ||
        !CheckTypeForNapiValue(env, fn, napi_function)) {
        return CreateJsValue(env, false);
    }
    napi_value ret = nullptr;
    if (napi_call_function(env, argv[0], fn, 1, &thisVar, &ret) != napi_ok) {
        return CreateJsValue(env, false);
    }
    bool ok = true;
    if (ret != nullptr && CheckTypeForNapiValue(env, ret, napi_boolean)) {
        ConvertFromJsValue(env, ret, ok);
    }
    return CreateJsValue(env, ok);
}

napi_value MsgSeqReclaim(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    if (state != nullptr) {
        state->items.clear();
        state->readIndex = 0;
    }
    return CreateJsUndefined(env);
}

napi_value MsgSeqGetSize(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    return CreateJsValue(env, state != nullptr ? static_cast<int32_t>(state->items.size()) : 0);
}

napi_value MsgSeqGetCapacity(napi_env env, napi_callback_info info)
{
    auto* state = UnwrapMessageSequence(env, info);
    return CreateJsValue(env, state != nullptr ? state->capacity : DEFAULT_PARCEL_CAPACITY);
}

napi_value MsgSeqSetCapacity(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    int32_t cap = DEFAULT_PARCEL_CAPACITY;
    if (state != nullptr && argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], cap) && cap > 0) {
        state->capacity = cap;
    }
    return CreateJsUndefined(env);
}

napi_value MsgSeqRewindRead(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_ONE;
    napi_value argv[ARGC_ONE] = { nullptr };
    auto* state = UnwrapMessageSequence(env, info, &argc, argv);
    int32_t pos = 0;
    if (state != nullptr) {
        if (argc >= ARGC_ONE && ConvertFromJsValue(env, argv[0], pos) && pos >= 0) {
            state->readIndex = static_cast<size_t>(pos);
        } else {
            state->readIndex = 0;
        }
    }
    return CreateJsUndefined(env);
}
} // namespace

void JsCallee::Finalizer(napi_env env, void* data, void* hint)
{
    (void)hint;
    HILOG_DEBUG("JsCallee::Finalizer is called");
    auto* weakCallee = static_cast<std::weak_ptr<JsCallee>*>(data);
    if (weakCallee != nullptr) {
        if (auto callee = weakCallee->lock()) {
            callee->Clear(env);
        }
        delete weakCallee;
    }
}

napi_value JsCallee::On(napi_env env, napi_callback_info info)
{
    auto* weakCallee = CheckParamsAndGetThis<std::weak_ptr<JsCallee>>(env, info);
    auto me = (weakCallee != nullptr) ? weakCallee->lock() : nullptr;
    if (me == nullptr) {
        HILOG_ERROR("JsCallee::On invalid callee instance");
        ThrowError(env, AbilityErrorCode::ERROR_CODE_INNER);
        return CreateJsUndefined(env);
    }
    return me->OnRegister(env, info);
}

napi_value JsCallee::Off(napi_env env, napi_callback_info info)
{
    auto* weakCallee = CheckParamsAndGetThis<std::weak_ptr<JsCallee>>(env, info);
    auto me = (weakCallee != nullptr) ? weakCallee->lock() : nullptr;
    if (me == nullptr) {
        HILOG_ERROR("JsCallee::Off invalid callee instance");
        ThrowError(env, AbilityErrorCode::ERROR_CODE_INNER);
        return CreateJsUndefined(env);
    }
    return me->OnUnregister(env, info);
}

napi_value JsCallee::OnRegister(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_MAX_COUNT;
    napi_value argv[ARGC_MAX_COUNT] = { nullptr };
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));

    if (argc < ARGC_TWO) {
        HILOG_ERROR("JsCallee::OnRegister too few parameters");
        ThrowTooFewParametersError(env);
        return CreateJsUndefined(env);
    }

    if (!CheckTypeForNapiValue(env, argv[0], napi_string)) {
        HILOG_ERROR("JsCallee::OnRegister method is not a string");
        ThrowInvalidParamError(env, "Parameter error. The type of method must be string.");
        return CreateJsUndefined(env);
    }

    std::string method;
    if (!ConvertFromJsValue(env, argv[0], method) || method.empty()) {
        HILOG_ERROR("JsCallee::OnRegister method is empty");
        ThrowInvalidParamError(env, "Parameter error. Method must be a non-empty string.");
        return CreateJsUndefined(env);
    }

    if (!CheckTypeForNapiValue(env, argv[1], napi_function)) {
        HILOG_ERROR("JsCallee::OnRegister callback is not a function");
        ThrowInvalidParamError(env, "Parameter error. The type of callback must be function.");
        return CreateJsUndefined(env);
    }

    auto it = callbacks_.find(method);
    if (it != callbacks_.end()) {
        if (it->second != nullptr) {
            napi_delete_reference(env, it->second);
        }
        callbacks_.erase(it);
    }

    napi_ref callbackRef = nullptr;
    napi_status status = napi_create_reference(env, argv[1], 1, &callbackRef);
    if (status != napi_ok || callbackRef == nullptr) {
        HILOG_ERROR("JsCallee::OnRegister failed to create reference for method %{public}s", method.c_str());
        ThrowError(env, AbilityErrorCode::ERROR_CODE_INNER);
        return CreateJsUndefined(env);
    }

    callbacks_.emplace(method, callbackRef);
    HILOG_INFO("JsCallee::OnRegister registered method: %{public}s", method.c_str());
    return CreateJsUndefined(env);
}

napi_value JsCallee::OnUnregister(napi_env env, napi_callback_info info)
{
    size_t argc = ARGC_MAX_COUNT;
    napi_value argv[ARGC_MAX_COUNT] = { nullptr };
    NAPI_CALL(env, napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr));

    if (argc < ARGC_ONE) {
        HILOG_ERROR("JsCallee::OnUnregister too few parameters");
        ThrowTooFewParametersError(env);
        return CreateJsUndefined(env);
    }

    if (!CheckTypeForNapiValue(env, argv[0], napi_string)) {
        HILOG_ERROR("JsCallee::OnUnregister method is not a string");
        ThrowInvalidParamError(env, "Parameter error. The type of method must be string.");
        return CreateJsUndefined(env);
    }

    std::string method;
    if (!ConvertFromJsValue(env, argv[0], method) || method.empty()) {
        HILOG_ERROR("JsCallee::OnUnregister method is empty");
        ThrowInvalidParamError(env, "Parameter error. Method must be a non-empty string.");
        return CreateJsUndefined(env);
    }

    auto it = callbacks_.find(method);
    if (it != callbacks_.end()) {
        if (it->second != nullptr) {
            napi_delete_reference(env, it->second);
        }
        callbacks_.erase(it);
        HILOG_INFO("JsCallee::OnUnregister removed method: %{public}s", method.c_str());
    } else {
        HILOG_WARN("JsCallee::OnUnregister method not registered: %{public}s", method.c_str());
    }
    return CreateJsUndefined(env);
}

bool JsCallee::HasMethod(const std::string& method) const
{
    return callbacks_.find(method) != callbacks_.end();
}

bool JsCallee::Dispatch(napi_env env, const std::string& method, const std::string& payload,
    std::string* replyPayload)
{
    if (env == nullptr) {
        return false;
    }
    auto it = callbacks_.find(method);
    if (it == callbacks_.end() || it->second == nullptr) {
        HILOG_WARN("JsCallee::Dispatch method not registered: %{public}s", method.c_str());
        return false;
    }

    HandleScope handleScope(env);
    napi_value cbFunc = nullptr;
    if (napi_get_reference_value(env, it->second, &cbFunc) != napi_ok || cbFunc == nullptr) {
        HILOG_ERROR("JsCallee::Dispatch failed to resolve callback for method: %{public}s", method.c_str());
        return false;
    }

    napi_value inSeq = CreateJsCalleeMessageSequence(env, payload);
    if (inSeq == nullptr) {
        return false;
    }

    napi_value result = nullptr;
    napi_status status = napi_call_function(env, CreateJsUndefined(env), cbFunc, 1, &inSeq, &result);
    if (status == napi_pending_exception) {
        HILOG_ERROR("JsCallee::Dispatch '%{public}s' threw uncaught JS exception", method.c_str());
        HandleUncaughtExceptionIfPending(env);
        return false;
    }
    if (status != napi_ok) {
        return false;
    }

    if (result != nullptr && CheckTypeForNapiValue(env, result, napi_object)) {
        napi_value marshallingFn = nullptr;
        if (napi_get_named_property(env, result, "marshalling", &marshallingFn) == napi_ok &&
            CheckTypeForNapiValue(env, marshallingFn, napi_function)) {
            napi_value outSeq = CreateJsCalleeMessageSequence(env);
            if (outSeq != nullptr) {
                napi_status marshalStatus = napi_call_function(env, result, marshallingFn, 1, &outSeq, nullptr);
                if (marshalStatus == napi_pending_exception) {
                    HILOG_ERROR("JsCallee::Dispatch marshalling for '%{public}s' threw JS exception", method.c_str());
                    HandleUncaughtExceptionIfPending(env);
                    return false;
                }
                if (marshalStatus == napi_ok && replyPayload != nullptr) {
                    void* outData = nullptr;
                    if (napi_unwrap(env, outSeq, &outData) == napi_ok && outData != nullptr) {
                        auto* outState = static_cast<JsMessageSequenceState*>(outData);
                        for (const auto& item : outState->items) {
                            if (item.kind == ParcelItem::Kind::STRING) {
                                *replyPayload = item.strVal;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}

void JsCallee::Clear(napi_env env)
{
    if (callbacks_.empty()) {
        return;
    }
    if (env != nullptr) {
        for (auto& entry : callbacks_) {
            if (entry.second != nullptr) {
                napi_delete_reference(env, entry.second);
            }
        }
    }
    callbacks_.clear();
}

napi_value CreateJsCallee(napi_env env, const std::shared_ptr<JsCallee>& callee)
{
    if (env == nullptr || callee == nullptr) {
        return nullptr;
    }
    napi_value object = nullptr;
    napi_create_object(env, &object);
    if (object == nullptr) {
        HILOG_ERROR("CreateJsCallee failed to create JS object");
        return nullptr;
    }

    auto* weakCallee = new (std::nothrow) std::weak_ptr<JsCallee>(callee);
    if (weakCallee == nullptr) {
        return nullptr;
    }
    if (napi_wrap(env, object, weakCallee, JsCallee::Finalizer, nullptr, nullptr) != napi_ok) {
        delete weakCallee;
        return nullptr;
    }

    const char* moduleName = "JsCallee";
    BindNativeFunction(env, object, "on", moduleName, JsCallee::On);
    BindNativeFunction(env, object, "off", moduleName, JsCallee::Off);
    return object;
}

napi_value CreateJsCalleeMessageSequence(napi_env env, const std::string& initialPayload)
{
    if (env == nullptr) {
        return nullptr;
    }
    napi_value object = nullptr;
    napi_create_object(env, &object);
    if (object == nullptr) {
        return nullptr;
    }

    auto* state = new (std::nothrow) JsMessageSequenceState();
    if (state == nullptr) {
        return nullptr;
    }
    if (!initialPayload.empty()) {
        ParcelItem item;
        item.kind = ParcelItem::Kind::STRING;
        item.strVal = initialPayload;
        state->items.push_back(std::move(item));
    }

    if (napi_wrap(env, object, state, FinalizeMessageSequence, nullptr, nullptr) != napi_ok) {
        delete state;
        return nullptr;
    }

    const char* moduleName = "MessageSequence";
    BindNativeFunction(env, object, "writeString", moduleName, MsgSeqWriteString);
    BindNativeFunction(env, object, "readString", moduleName, MsgSeqReadString);
    BindNativeFunction(env, object, "writeInt", moduleName, MsgSeqWriteInt);
    BindNativeFunction(env, object, "readInt", moduleName, MsgSeqReadInt);
    BindNativeFunction(env, object, "writeLong", moduleName, MsgSeqWriteInt);
    BindNativeFunction(env, object, "readLong", moduleName, MsgSeqReadLong);
    BindNativeFunction(env, object, "writeDouble", moduleName, MsgSeqWriteDouble);
    BindNativeFunction(env, object, "readDouble", moduleName, MsgSeqReadDouble);
    BindNativeFunction(env, object, "writeBoolean", moduleName, MsgSeqWriteBoolean);
    BindNativeFunction(env, object, "readBoolean", moduleName, MsgSeqReadBoolean);
    BindNativeFunction(env, object, "writeStringArray", moduleName, MsgSeqWriteStringArray);
    BindNativeFunction(env, object, "readStringArray", moduleName, MsgSeqReadStringArray);
    BindNativeFunction(env, object, "writeParcelable", moduleName, MsgSeqWriteParcelable);
    BindNativeFunction(env, object, "readParcelable", moduleName, MsgSeqReadParcelable);
    BindNativeFunction(env, object, "reclaim", moduleName, MsgSeqReclaim);
    BindNativeFunction(env, object, "getSize", moduleName, MsgSeqGetSize);
    BindNativeFunction(env, object, "getCapacity", moduleName, MsgSeqGetCapacity);
    BindNativeFunction(env, object, "setCapacity", moduleName, MsgSeqSetCapacity);
    BindNativeFunction(env, object, "rewindRead", moduleName, MsgSeqRewindRead);
    return object;
}

} // namespace Platform
} // namespace AbilityRuntime
} // namespace OHOS
