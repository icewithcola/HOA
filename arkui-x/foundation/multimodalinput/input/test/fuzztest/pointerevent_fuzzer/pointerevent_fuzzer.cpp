/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "pointer_event.h"
#include "pointerevent_fuzzer.h"
#include "fuzzer/FuzzedDataProvider.h"
#include "mmi_log.h"

#include "securec.h"

#undef MMI_LOG_TAG
#define MMI_LOG_TAG "PointerEventFuzzTest"

namespace OHOS {
namespace MMI {
bool PointerEventFuzzTest(const uint8_t *data, size_t size)
{
    FuzzedDataProvider provider(data, size);
    int32_t eventType = provider.ConsumeIntegral<int32_t>();
    PointerEvent pointEvent(eventType);

    double throwAngle = provider.ConsumeFloatingPoint<double>();
    pointEvent.SetThrowAngle(throwAngle);

    double throwSpeed = provider.ConsumeFloatingPoint<double>();
    pointEvent.SetThrowSpeed(throwSpeed);

    int32_t pointerAction = provider.ConsumeIntegral<int32_t>();
    pointEvent.SetPointerAction(pointerAction);

    int32_t originPointerAction = provider.ConsumeIntegral<int32_t>();
    pointEvent.SetOriginPointerAction(originPointerAction);

    MMI_HILOGD("PointerEventFuzzTest");
    return true;
}
} // MMI
} // OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* Run your code on data */
    if (data == nullptr) {
        return 0;
    }

    OHOS::MMI::PointerEventFuzzTest(data, size);
    return 0;
}
