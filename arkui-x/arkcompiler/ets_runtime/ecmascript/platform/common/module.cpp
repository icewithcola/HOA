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
            // OHOS HAP SDK 5.0: ABC record names use &pkgname/src/main/ets/...&
            // where pkgname comes from pkgContextInfo.json via GetPkgName.
            // The first path component of inputFileName is the module directory
            // name (e.g. "entry") which may differ from pkgname (e.g. "shining").
            CString result = inputFileName;
            size_t etsPos = result.find("/ets/");
            if (etsPos != CString::npos) {
                CString moduleName = vm->GetModuleName();
                CString pkgname = vm->GetPkgName(moduleName);
                // If GetPkgName returns moduleName unchanged, the pkgNameList
                // hasn't been populated — fall back to the old first-component
                // prefix behaviour.
                if (pkgname != moduleName) {
                    result = pkgname + "/src/main" + result.substr(etsPos);
                } else {
                    result = result.substr(0, etsPos) + "/src/main" + result.substr(etsPos);
                }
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