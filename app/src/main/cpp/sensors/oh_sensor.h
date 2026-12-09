/*
 * Copyright (c) 2023 Huawei Device Co., Ltd.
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

#ifndef OH_SENSOR_H
#define OH_SENSOR_H

#include "oh_sensor_type.h"

#ifdef __cplusplus
extern "C" {
#endif

Sensor_Result OH_Sensor_GetInfos(Sensor_Info **sensors, uint32_t *count);

Sensor_Result OH_Sensor_Subscribe(
    const Sensor_SubscriptionId *id,
    const Sensor_SubscriptionAttribute *attribute,
    const Sensor_Subscriber *subscriber);

Sensor_Result OH_Sensor_Unsubscribe(
    const Sensor_SubscriptionId *id,
    const Sensor_Subscriber *subscriber);

#ifdef __cplusplus
}
#endif

#endif /* OH_SENSOR_H */
