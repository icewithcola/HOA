package app.hackeris.hoa.sensor

import java.io.Closeable
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteOrder
import java.nio.MappedByteBuffer
import java.nio.channels.FileChannel

/**
 * Lock-free seqlock-protected memory-mapped store shared between the main
 * process (SensorControlServer) and HAP worker processes (:hap0..:hap9).
 *
 * Binary layout matches [app/src/main/cpp/sensors/hoa_sensor_internal.h]:
 *   Header: 64 bytes
 *   Slots : 32 * 128 bytes = 4096 bytes
 *   Total : 4160 bytes (little-endian)
 */
class SensorStateStore(private val shmFile: File) : Closeable {

    private val lock = Any()
    private val raf: RandomAccessFile
    private val channel: FileChannel
    private val buf: MappedByteBuffer

    @Volatile
    private var memFence: Int = 0

    init {
        shmFile.parentFile?.mkdirs()
        raf = RandomAccessFile(shmFile, "rw")
        if (raf.length() < TOTAL_SIZE.toLong()) {
            raf.setLength(TOTAL_SIZE.toLong())
        }
        channel = raf.channel
        buf = channel.map(FileChannel.MapMode.READ_WRITE, 0L, TOTAL_SIZE.toLong())
        buf.order(ByteOrder.LITTLE_ENDIAN)
        ensureInitialized()
    }

    private fun ensureInitialized() {
        synchronized(lock) {
            val magic = buf.getInt(OFF_HDR_MAGIC)
            val version = buf.getInt(OFF_HDR_VERSION)
            val slotSize = buf.getInt(OFF_HDR_SLOT_SIZE)
            if (magic == SHM_MAGIC && version == SHM_VERSION && slotSize == SLOT_SIZE) {
                for (sensor in HoaSensorType.entries) {
                    val base = slotOffset(sensor.shmSlot)
                    if (buf.getInt(base + OFF_SENSOR_TYPE) != sensor.id || buf.getInt(base + OFF_DATA_LEN) <= 0) {
                        initSlotLocked(sensor)
                    }
                }
                return
            }

            for (i in 0 until TOTAL_SIZE step 4) {
                buf.putInt(i, 0)
            }
            buf.putInt(OFF_HDR_VERSION, SHM_VERSION)
            buf.putInt(OFF_HDR_SLOT_COUNT, MAX_SLOTS)
            buf.putInt(OFF_HDR_SLOT_SIZE, SLOT_SIZE)
            buf.putLong(OFF_HDR_GLOBAL_SEQ, 0L)

            for (sensor in HoaSensorType.entries) {
                initSlotLocked(sensor)
            }

            memFence += 1
            buf.putInt(OFF_HDR_MAGIC, SHM_MAGIC)
            memFence += 1
        }
    }

    private fun initSlotLocked(sensor: HoaSensorType) {
        val base = slotOffset(sensor.shmSlot)
        val curSeq = normalizeEvenSeq(buf.getInt(base + OFF_SEQ))
        buf.putInt(base + OFF_SEQ, curSeq + 1)
        memFence += 1

        buf.putInt(base + OFF_SENSOR_TYPE, sensor.id)
        buf.putInt(base + OFF_MODE, SensorMode.HARDWARE.code)
        buf.putInt(base + OFF_DATA_LEN, sensor.dataLen)
        buf.putInt(base + OFF_ACCURACY, DEFAULT_ACCURACY)
        buf.putLong(base + OFF_UPDATE_COUNT, 0L)
        buf.putLong(base + OFF_TIMESTAMP_NS, 0L)
        for (j in 0 until MAX_DATA_LEN) {
            val v = if (j < sensor.dataLen) sensor.defaultValues[j] else 0.0f
            buf.putFloat(base + OFF_DATA + j * 4, v)
        }

        memFence += 1
        buf.putInt(base + OFF_SEQ, curSeq + 2)
    }

    fun setMockValue(
        type: HoaSensorType,
        values: FloatArray,
        accuracy: Int = DEFAULT_ACCURACY,
        timestampNs: Long = 0L
    ): SensorSnapshot {
        require(values.size >= type.dataLen) {
            "Expected at least ${type.dataLen} values for ${type.canonicalName}, got ${values.size}"
        }
        val clampedAcc = accuracy.coerceIn(0, 3)

        synchronized(lock) {
            ensureInitialized()
            val base = slotOffset(type.shmSlot)
            val prevUpdate = buf.getLong(base + OFF_UPDATE_COUNT)
            val newUpdate = prevUpdate + 1L
            val curSeq = normalizeEvenSeq(buf.getInt(base + OFF_SEQ))

            buf.putInt(base + OFF_SEQ, curSeq + 1)
            memFence += 1

            buf.putInt(base + OFF_SENSOR_TYPE, type.id)
            buf.putInt(base + OFF_MODE, SensorMode.MOCK.code)
            buf.putInt(base + OFF_DATA_LEN, type.dataLen)
            buf.putInt(base + OFF_ACCURACY, clampedAcc)
            buf.putLong(base + OFF_UPDATE_COUNT, newUpdate)
            buf.putLong(base + OFF_TIMESTAMP_NS, timestampNs)
            for (j in 0 until MAX_DATA_LEN) {
                val v = if (j < type.dataLen) values[j] else 0.0f
                buf.putFloat(base + OFF_DATA + j * 4, v)
            }

            memFence += 1
            buf.putInt(base + OFF_SEQ, curSeq + 2)
            buf.putLong(OFF_HDR_GLOBAL_SEQ, buf.getLong(OFF_HDR_GLOBAL_SEQ) + 1L)
            val unused = memFence
            if (unused == Int.MIN_VALUE) memFence = 0

            return readSlotLocked(type)
        }
    }

    fun setMode(type: HoaSensorType, mode: SensorMode): SensorSnapshot {
        synchronized(lock) {
            ensureInitialized()
            val base = slotOffset(type.shmSlot)
            val prevUpdate = buf.getLong(base + OFF_UPDATE_COUNT)
            val curSeq = normalizeEvenSeq(buf.getInt(base + OFF_SEQ))

            buf.putInt(base + OFF_SEQ, curSeq + 1)
            memFence += 1

            buf.putInt(base + OFF_SENSOR_TYPE, type.id)
            buf.putInt(base + OFF_MODE, mode.code)
            buf.putLong(base + OFF_UPDATE_COUNT, prevUpdate + 1L)

            memFence += 1
            buf.putInt(base + OFF_SEQ, curSeq + 2)
            buf.putLong(OFF_HDR_GLOBAL_SEQ, buf.getLong(OFF_HDR_GLOBAL_SEQ) + 1L)
            val unused = memFence
            if (unused == Int.MIN_VALUE) memFence = 0

            return readSlotLocked(type)
        }
    }

    fun reset(type: HoaSensorType? = null): List<SensorSnapshot> {
        val targets = if (type != null) listOf(type) else HoaSensorType.entries
        synchronized(lock) {
            ensureInitialized()
            val out = ArrayList<SensorSnapshot>(targets.size)
            for (t in targets) {
                val base = slotOffset(t.shmSlot)
                val prevUpdate = buf.getLong(base + OFF_UPDATE_COUNT)
                val curSeq = normalizeEvenSeq(buf.getInt(base + OFF_SEQ))

                buf.putInt(base + OFF_SEQ, curSeq + 1)
                memFence += 1

                buf.putInt(base + OFF_SENSOR_TYPE, t.id)
                buf.putInt(base + OFF_MODE, SensorMode.HARDWARE.code)
                buf.putInt(base + OFF_DATA_LEN, t.dataLen)
                buf.putInt(base + OFF_ACCURACY, DEFAULT_ACCURACY)
                buf.putLong(base + OFF_UPDATE_COUNT, prevUpdate + 1L)
                buf.putLong(base + OFF_TIMESTAMP_NS, 0L)
                for (j in 0 until MAX_DATA_LEN) {
                    val v = if (j < t.dataLen) t.defaultValues[j] else 0.0f
                    buf.putFloat(base + OFF_DATA + j * 4, v)
                }

                memFence += 1
                buf.putInt(base + OFF_SEQ, curSeq + 2)
                buf.putLong(OFF_HDR_GLOBAL_SEQ, buf.getLong(OFF_HDR_GLOBAL_SEQ) + 1L)
                out.add(readSlotLocked(t))
            }
            val unused = memFence
            if (unused == Int.MIN_VALUE) memFence = 0
            return out
        }
    }

    fun getSnapshot(type: HoaSensorType): SensorSnapshot {
        synchronized(lock) {
            ensureInitialized()
            return readSlotLocked(type)
        }
    }

    fun getAllSnapshots(): List<SensorSnapshot> {
        synchronized(lock) {
            ensureInitialized()
            return HoaSensorType.entries.map { readSlotLocked(it) }
        }
    }

    private fun readSlotLocked(type: HoaSensorType): SensorSnapshot {
        val base = slotOffset(type.shmSlot)
        val mode = SensorMode.fromCode(buf.getInt(base + OFF_MODE))
        val len = buf.getInt(base + OFF_DATA_LEN).coerceIn(1, MAX_DATA_LEN)
        val acc = buf.getInt(base + OFF_ACCURACY)
        val updateCount = buf.getLong(base + OFF_UPDATE_COUNT)
        val timestampNs = buf.getLong(base + OFF_TIMESTAMP_NS)
        val values = FloatArray(len) { idx ->
            buf.getFloat(base + OFF_DATA + idx * 4)
        }
        return SensorSnapshot(
            type = type,
            mode = mode,
            values = values,
            accuracy = acc,
            timestampNs = timestampNs,
            updateCount = updateCount
        )
    }

    private fun normalizeEvenSeq(seq: Int): Int =
        if ((seq and 1) != 0) seq + 1 else seq

    private fun slotOffset(slotIndex: Int): Int =
        HEADER_SIZE + slotIndex * SLOT_SIZE

    override fun close() {
        synchronized(lock) {
            try { channel.close() } catch (_: Exception) {}
            try { raf.close() } catch (_: Exception) {}
        }
    }

    companion object {
        const val SHM_MAGIC = 0x484F4153
        const val SHM_VERSION = 1
        const val MAX_SLOTS = 32
        const val MAX_DATA_LEN = 16
        const val HEADER_SIZE = 64
        const val SLOT_SIZE = 128
        const val TOTAL_SIZE = HEADER_SIZE + MAX_SLOTS * SLOT_SIZE
        const val DEFAULT_ACCURACY = 3

        private const val OFF_HDR_MAGIC = 0x00
        private const val OFF_HDR_VERSION = 0x04
        private const val OFF_HDR_SLOT_COUNT = 0x08
        private const val OFF_HDR_SLOT_SIZE = 0x0C
        private const val OFF_HDR_GLOBAL_SEQ = 0x10

        private const val OFF_SEQ = 0x00
        private const val OFF_SENSOR_TYPE = 0x04
        private const val OFF_MODE = 0x08
        private const val OFF_DATA_LEN = 0x0C
        private const val OFF_ACCURACY = 0x10
        private const val OFF_UPDATE_COUNT = 0x18
        private const val OFF_TIMESTAMP_NS = 0x20
        private const val OFF_DATA = 0x28
    }
}
