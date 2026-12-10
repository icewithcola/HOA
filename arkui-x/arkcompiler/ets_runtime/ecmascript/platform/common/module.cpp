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

#include "ecmascript/platform/module.h"

#include "ecmascript/log_wrapper.h"
#include "ecmascript/module/module_path_helper.h"

namespace panda::ecmascript {
CString GetOutEntryPoint(EcmaVM *vm, const CString &inputFileName)
{
    // inputFileName: moduleName/ets/xxx/xxx.abc
    if (vm->IsOhosHapMode()) {
        if (vm->IsNormalizedOhmUrlPack() && !vm->IsOhosSdk6Format()) {
            // OHOS HAP SDK 5.0: ABC record names use &<moduleName>/src/main/ets/...&
            // The module segment must come from the request path's first segment
            // (or vm->GetModuleName() when the path has no module prefix), never
            // from a dependency package name in pkgNameList.
            CString result = inputFileName;
            size_t etsPos = result.find("/ets/");
            if (etsPos != CString::npos) {
                CString moduleSegment = result.substr(0, etsPos);
                if (moduleSegment.empty()) {
                    moduleSegment = vm->GetModuleName();
                }
                result = moduleSegment + "/src/main" + result.substr(etsPos);
            } else if (StringHelper::StringStartWith(result, CString("ets/")) && !vm->GetModuleName().empty()) {
                result = vm->GetModuleName() + "/src/main/" + result;
            }
            size_t abcPos = result.rfind(".abc");
            CString core = (abcPos != CString::npos) ? result.substr(0, abcPos) : result;
            CString ext = (abcPos != CString::npos) ? ".abc" : "";
            result = PathHelper::NORMALIZED_OHMURL_TAG + core + PathHelper::NORMALIZED_OHMURL_TAG + ext;
            LOG_ECMA(ERROR) << "HOA-DEBUG: GetOutEntryPoint OHOS SDK5 mode, input=" << inputFileName << ", output=" << result;
            return result;
        }
        // OHOS HAP SDK 6.0+: ABC record names use bundleName/entry/ets/... plain format
        // (no & wrapping, no src/main/ insertion). Same as default mode.
        CString result = base::ConcatToCString(vm->GetBundleName(), PathHelper::SLASH_TAG, inputFileName);
        LOG_ECMA(ERROR) << "HOA-DEBUG: GetOutEntryPoint OHOS SDK6 mode, input=" << inputFileName << ", output=" << result;
        return result;
    }
    CString defaultResult = base::ConcatToCString(vm->GetBundleName(), PathHelper::SLASH_TAG, inputFileName);
    LOG_ECMA(ERROR) << "HOA-DEBUG: GetOutEntryPoint default mode, input=" << inputFileName << ", output=" << defaultResult << ", bundleName=" << vm->GetBundleName();
    return defaultResult;
}

CString GetBaseFileName(EcmaVM *vm, [[maybe_unused]] CString &moduleRequestName, CString &baseFileName,
    const CString &bundleName, const CString &moduleName, [[maybe_unused]] CString &recordName)
{
    if (bundleName != vm->GetBundleName()) {
        baseFileName = base::ConcatToCString(ModulePathHelper::BUNDLE_INSTALL_PATH, bundleName, PathHelper::SLASH_TAG,
            moduleName, PathHelper::SLASH_TAG, moduleName, ModulePathHelper::MERGE_ABC_ETS_MODULES);
    } else if (moduleName != vm->GetModuleName()) {
        baseFileName = base::ConcatToCString(ModulePathHelper::BUNDLE_INSTALL_PATH, moduleName,
            ModulePathHelper::MERGE_ABC_ETS_MODULES);
    } else {
        // Support multi-module card service
        baseFileName = vm->GetAssetPath();
    }
    return baseFileName;
}

JSHandle<JSTaggedValue> CheckEntryPointPreview(JSThread *thread, [[maybe_unused]] const CString &entryPoint)
{
    return thread->GlobalConstants()->GetHandledNull();
}
} // namespace panda::ecmascript