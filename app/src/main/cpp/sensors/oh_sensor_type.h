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

#ifndef OH_SENSOR_TYPE_H
#define OH_SENSOR_TYPE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enumerates sensor types.
 *
 * @since 11
 */
typedef enum {
    /** Acceleration sensor. */
    SENSOR_TYPE_ACCELEROMETER = 1,
    /** Gyroscope sensor. */
    SENSOR_TYPE_GYROSCOPE = 2,
    /** Ambient light sensor. */
    SENSOR_TYPE_AMBIENT_LIGHT = 5,
    /** Magnetic field sensor. */
    SENSOR_TYPE_MAGNETIC_FIELD = 6,
    /** Barometer sensor. */
    SENSOR_TYPE_BAROMETER = 8,
    /** Hall sensor. */
    SENSOR_TYPE_HALL = 10,
    /** Proximity sensor. */
    SENSOR_TYPE_PROXIMITY = 12,
    /** Orientation sensor. */
    SENSOR_TYPE_ORIENTATION = 256,
    /** Gravity sensor. */
    SENSOR_TYPE_GRAVITY = 257,
    /** Rotation vector sensor. */
    SENSOR_TYPE_ROTATION_VECTOR = 259,
    /** Pedometer detection sensor. */
    SENSOR_TYPE_PEDOMETER_DETECTION = 265,
    /** Pedometer sensor. */
    SENSOR_TYPE_PEDOMETER = 266,
    /** Heart rate sensor. */
    SENSOR_TYPE_HEART_RATE = 278,
} Sensor_Type;

/**
 * @brief Enumerates sensor result codes.
 *
 * @since 11
 */
typedef enum {
    /** Operation succeeded. */
    SENSOR_SUCCESS = 0,
    /** Permission denied. */
    SENSOR_PERMISSION_DENIED = 201,
    /** Invalid parameter. */
    SENSOR_PARAMETER_ERROR = 401,
    /** Sensor service exception. */
    SENSOR_SERVICE_EXCEPTION = 14500101,
} Sensor_Result;

/**
 * @brief Enumerates sensor data accuracy levels.
 *
 * @since 11
 */
typedef enum {
    /** Unreliable data. */
    SENSOR_ACCURACY_UNRELIABLE = 0,
    /** Low accuracy. */
    SENSOR_ACCURACY_LOW = 1,
    /** Medium accuracy. */
    SENSOR_ACCURACY_MEDIUM = 2,
    /** High accuracy. */
    SENSOR_ACCURACY_HIGH = 3,
} Sensor_Accuracy;

typedef struct Sensor_Info Sensor_Info;
typedef struct Sensor_Event Sensor_Event;
typedef struct Sensor_SubscriptionId Sensor_SubscriptionId;
typedef struct Sensor_SubscriptionAttribute Sensor_SubscriptionAttribute;
typedef struct Sensor_Subscriber Sensor_Subscriber;

/**
 * @brief Callback for receiving sensor events.
 *
 * @since 11
 */
typedef void (*Sensor_EventCallback)(Sensor_Event *event);

Sensor_Info **OH_Sensor_CreateInfos(uint32_t count);
int32_t OH_Sensor_DestroyInfos(Sensor_Info **sensors, uint32_t count);

int32_t OH_SensorInfo_GetName(Sensor_Info *sensor, char *sensorName, uint32_t *length);
int32_t OH_SensorInfo_GetVendorName(Sensor_Info *sensor, char *vendorName, uint32_t *length);
int32_t OH_SensorInfo_GetType(Sensor_Info *sensor, Sensor_Type *sensorType);
int32_t OH_SensorInfo_GetResolution(Sensor_Info *sensor, float *resolution);
int32_t OH_SensorInfo_GetMinSamplingInterval(Sensor_Info *sensor, int64_t *minSamplingInterval);
int32_t OH_SensorInfo_GetMaxSamplingInterval(Sensor_Info *sensor, int64_t *maxSamplingInterval);

int32_t OH_SensorEvent_GetType(Sensor_Event *sensorEvent, Sensor_Type *sensorType);
int32_t OH_SensorEvent_GetTimestamp(Sensor_Event *sensorEvent, int64_t *timestamp);
int32_t OH_SensorEvent_GetAccuracy(Sensor_Event *sensorEvent, Sensor_Accuracy *accuracy);
int32_t OH_SensorEvent_GetData(Sensor_Event *sensorEvent, float **data, uint32_t *length);

Sensor_SubscriptionId *OH_Sensor_CreateSubscriptionId(void);
int32_t OH_Sensor_DestroySubscriptionId(Sensor_SubscriptionId *id);
int32_t OH_SensorSubscriptionId_GetType(Sensor_SubscriptionId *id, Sensor_Type *sensorType);
int32_t OH_SensorSubscriptionId_SetType(Sensor_SubscriptionId *id, const Sensor_Type sensorType);

Sensor_SubscriptionAttribute *OH_Sensor_CreateSubscriptionAttribute(void);
int32_t OH_Sensor_DestroySubscriptionAttribute(Sensor_SubscriptionAttribute *attribute);
int32_t OH_SensorSubscriptionAttribute_SetSamplingInterval(
    Sensor_SubscriptionAttribute *attribute, const int64_t samplingInterval);
int32_t OH_SensorSubscriptionAttribute_GetSamplingInterval(
    Sensor_SubscriptionAttribute *attribute, int64_t *samplingInterval);

Sensor_Subscriber *OH_Sensor_CreateSubscriber(void);
int32_t OH_Sensor_DestroySubscriber(Sensor_Subscriber *subscriber);
int32_t OH_SensorSubscriber_SetCallback(
    Sensor_Subscriber *subscriber, const Sensor_EventCallback callback);
int32_t OH_SensorSubscriber_GetCallback(
    Sensor_Subscriber *subscriber, Sensor_EventCallback *callback);

#ifdef __cplusplus
}
#endif

#endif /* OH_SENSOR_TYPE_H */
