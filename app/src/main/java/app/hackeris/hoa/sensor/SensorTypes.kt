package app.hackeris.hoa.sensor

const val DEFAULT_SENSOR_PORT = 8711
const val SHM_FILE_NAME = "hoa_sensor_state.shm"

enum class SensorMode(val code: Int, val label: String) {
    HARDWARE(0, "hardware"),
    MOCK(1, "mock");

    companion object {
        fun fromCode(code: Int): SensorMode =
            entries.firstOrNull { it.code == code } ?: HARDWARE

        fun fromString(token: String): SensorMode? = when (token.trim().lowercase()) {
            "hw", "hardware", "real", "0" -> HARDWARE
            "mock", "sim", "manual", "1" -> MOCK
            else -> null
        }
    }
}

enum class HoaSensorType(
    val id: Int,
    val shmSlot: Int,
    val canonicalName: String,
    val aliases: Set<String>,
    val dataLen: Int,
    val defaultValues: FloatArray,
    val unit: String
) {
    ACCELEROMETER(
        id = 1,
        shmSlot = 0,
        canonicalName = "accelerometer",
        aliases = setOf("accel", "acc", "accelerometer", "accelerator", "1"),
        dataLen = 3,
        defaultValues = floatArrayOf(0.0f, 0.0f, 9.80665f),
        unit = "m/s^2"
    ),
    GYROSCOPE(
        id = 2,
        shmSlot = 1,
        canonicalName = "gyroscope",
        aliases = setOf("gyro", "gyr", "gyroscope", "2"),
        dataLen = 3,
        defaultValues = floatArrayOf(0.0f, 0.0f, 0.0f),
        unit = "rad/s"
    ),
    ORIENTATION(
        id = 256,
        shmSlot = 2,
        canonicalName = "orientation",
        aliases = setOf("orient", "ori", "orientation", "256"),
        dataLen = 3,
        defaultValues = floatArrayOf(0.0f, 0.0f, 0.0f),
        unit = "deg"
    );

    companion object {
        fun fromId(id: Int): HoaSensorType? = entries.firstOrNull { it.id == id }

        fun fromNameOrId(token: String): HoaSensorType? {
            val normalized = token.trim().lowercase()
            if (normalized.isEmpty()) return null
            return entries.firstOrNull { normalized in it.aliases }
        }
    }
}

data class SensorSnapshot(
    val type: HoaSensorType,
    val mode: SensorMode,
    val values: FloatArray,
    val accuracy: Int,
    val timestampNs: Long,
    val updateCount: Long
) {
    override fun equals(other: Any?): Boolean {
        if (this === other) return true
        if (other !is SensorSnapshot) return false
        return type == other.type &&
            mode == other.mode &&
            values.contentEquals(other.values) &&
            accuracy == other.accuracy &&
            timestampNs == other.timestampNs &&
            updateCount == other.updateCount
    }

    override fun hashCode(): Int {
        var result = type.hashCode()
        result = 31 * result + mode.hashCode()
        result = 31 * result + values.contentHashCode()
        result = 31 * result + accuracy
        result = 31 * result + timestampNs.hashCode()
        result = 31 * result + updateCount.hashCode()
        return result
    }
}
