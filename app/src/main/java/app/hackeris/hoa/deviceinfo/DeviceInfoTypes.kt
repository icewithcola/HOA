package app.hackeris.hoa.deviceinfo

const val DEFAULT_DEVICEINFO_PORT = 8713
const val SHM_FILE_NAME = "hoa_deviceinfo_state.shm"

enum class DeviceInfoField(
    val id: Int,
    val jsonName: String,
    val isInt: Boolean
) {
    DEVICE_TYPE(0, "deviceType", false),
    MANUFACTURE(1, "manufacture", false),
    BRAND(2, "brand", false),
    MARKET_NAME(3, "marketName", false),
    PRODUCT_SERIES(4, "productSeries", false),
    PRODUCT_MODEL(5, "productModel", false),
    SOFTWARE_MODEL(6, "softwareModel", false),
    HARDWARE_MODEL(7, "hardwareModel", false),
    BOOTLOADER_VERSION(8, "bootloaderVersion", false),
    ABI_LIST(9, "abiList", false),
    SECURITY_PATCH_TAG(10, "securityPatchTag", false),
    DISPLAY_VERSION(11, "displayVersion", false),
    INCREMENTAL_VERSION(12, "incrementalVersion", false),
    OS_RELEASE_TYPE(13, "osReleaseType", false),
    OS_FULL_NAME(14, "osFullName", false),
    VERSION_ID(15, "versionId", false),
    BUILD_TYPE(16, "buildType", false),
    BUILD_USER(17, "buildUser", false),
    BUILD_HOST(18, "buildHost", false),
    BUILD_TIME(19, "buildTime", false),
    BUILD_ROOT_HASH(20, "buildRootHash", false),
    DISTRIBUTION_OS_NAME(21, "distributionOSName", false),
    DISTRIBUTION_OS_VERSION(22, "distributionOSVersion", false),
    DISTRIBUTION_OS_RELEASE_TYPE(23, "distributionOSReleaseType", false),
    MAJOR_VERSION(24, "majorVersion", true),
    SENIOR_VERSION(25, "seniorVersion", true),
    FEATURE_VERSION(26, "featureVersion", true),
    BUILD_VERSION(27, "buildVersion", true),
    SDK_API_VERSION(28, "sdkApiVersion", true),
    FIRST_API_VERSION(29, "firstApiVersion", true),
    DISTRIBUTION_OS_API_VERSION(30, "distributionOSApiVersion", true),

    // HOA extension fields -- not part of the OHOS DeviceInfo NDK, but read by
    // the @ohos NAPI shims (bundle / oaid / net.connection) so the 8713
    // control surface can drive app identity, signature and network state
    // at runtime without restarting the HAP.
    BUNDLE_APP_ID(31, "bundleAppId", false),
    BUNDLE_FINGERPRINT(32, "bundleFingerprint", false),
    BUNDLE_APP_IDENTIFIER(33, "bundleAppIdentifier", false),
    OAID(34, "oaid", false),
    AAID(35, "aaid", false),
    NET_HAS_DEFAULT(36, "netHasDefault", true),
    NET_TYPE(37, "netType", false),
    NET_METERED(38, "netMetered", true);

    companion object {
        private val byNormalizedName: Map<String, DeviceInfoField> by lazy {
            val map = HashMap<String, DeviceInfoField>(entries.size * 2)
            for (f in entries) {
                map[f.jsonName.lowercase()] = f
                map[f.name.lowercase()] = f
            }
            map
        }

        fun fromName(raw: String): DeviceInfoField? {
            var key = raw.trim()
            if (key.isEmpty()) return null
            if (key.startsWith("OH_Get", ignoreCase = true)) {
                key = key.substring(6)
            }
            return byNormalizedName[key.lowercase()]
        }
    }
}

data class DeviceInfoFieldSnapshot(
    val field: DeviceInfoField,
    val overridden: Boolean,
    val stringValue: String?,
    val intValue: Int?,
    val updateCount: Long
)

data class DeviceInfoStatus(
    val globalSeq: Long,
    val snapshots: List<DeviceInfoFieldSnapshot>
)
