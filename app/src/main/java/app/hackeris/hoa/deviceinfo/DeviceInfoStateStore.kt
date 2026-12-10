package app.hackeris.hoa.deviceinfo

import java.io.Closeable
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteOrder
import java.nio.MappedByteBuffer
import java.nio.channels.FileChannel

/**
 * Lock-free seqlock-protected memory-mapped store shared between the main
 * process (DeviceInfoControlServer) and HAP worker processes (:hap0..:hap9).
 *
 * Binary layout matches [app/src/main/cpp/hoa_deviceinfo_internal.h]:
 *   Header: 64 bytes
 *   Slots : 48 * 160 bytes = 7680 bytes
 *   Total : 7744 bytes (little-endian)
 */
class DeviceInfoStateStore(private val shmFile: File) : Closeable {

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
                return
            }

            for (i in 0 until TOTAL_SIZE step 4) {
                buf.putInt(i, 0)
            }
            buf.putInt(OFF_HDR_VERSION, SHM_VERSION)
            buf.putInt(OFF_HDR_SLOT_COUNT, MAX_SLOTS)
            buf.putInt(OFF_HDR_SLOT_SIZE, SLOT_SIZE)
            buf.putLong(OFF_HDR_GLOBAL_SEQ, 0L)

            for (field in DeviceInfoField.entries) {
                val base = slotOffset(field.id)
                buf.putInt(base + OFF_SEQ, 0)
                buf.putInt(base + OFF_FIELD_ID, field.id)
                buf.putInt(base + OFF_OVERRIDDEN, 0)
                buf.putInt(base + OFF_VALUE_TYPE, if (field.isInt) VAL_TYPE_INT32 else VAL_TYPE_STRING)
                buf.putInt(base + OFF_INT_VALUE, 0)
                buf.putLong(base + OFF_UPDATE_COUNT, 0L)
            }

            memFence += 1
            buf.putInt(OFF_HDR_MAGIC, SHM_MAGIC)
            memFence += 1
        }
    }

    fun setStringOverride(field: DeviceInfoField, value: String): DeviceInfoFieldSnapshot {
        require(!field.isInt) { "Field ${field.jsonName} is an integer field" }
        synchronized(lock) {
            ensureInitialized()
            writeSlotLocked(field, overridden = true, strVal = value, intVal = 0)
            bumpGlobalSeqLocked()
            return readSlotLocked(field)
        }
    }

    fun setIntOverride(field: DeviceInfoField, value: Int): DeviceInfoFieldSnapshot {
        require(field.isInt) { "Field ${field.jsonName} is a string field" }
        synchronized(lock) {
            ensureInitialized()
            writeSlotLocked(field, overridden = true, strVal = "", intVal = value)
            bumpGlobalSeqLocked()
            return readSlotLocked(field)
        }
    }

    fun applyOverrides(updates: Map<DeviceInfoField, Any?>): DeviceInfoStatus {
        synchronized(lock) {
            ensureInitialized()
            for ((field, raw) in updates) {
                if (raw == null) {
                    writeSlotLocked(field, overridden = false, strVal = "", intVal = 0)
                } else if (field.isInt) {
                    val intVal = when (raw) {
                        is Number -> raw.toInt()
                        is String -> raw.trim().toIntOrNull()
                            ?: throw IllegalArgumentException("Invalid integer for ${field.jsonName}: $raw")
                        else -> throw IllegalArgumentException("Invalid integer for ${field.jsonName}: $raw")
                    }
                    writeSlotLocked(field, overridden = true, strVal = "", intVal = intVal)
                } else {
                    writeSlotLocked(field, overridden = true, strVal = raw.toString(), intVal = 0)
                }
            }
            if (updates.isNotEmpty()) {
                bumpGlobalSeqLocked()
            }
            return getStatusLocked()
        }
    }

    fun reset(fields: Collection<DeviceInfoField>? = null): DeviceInfoStatus {
        val targets = if (fields == null || fields.isEmpty()) DeviceInfoField.entries else fields
        synchronized(lock) {
            ensureInitialized()
            for (field in targets) {
                writeSlotLocked(field, overridden = false, strVal = "", intVal = 0)
            }
            bumpGlobalSeqLocked()
            return getStatusLocked()
        }
    }

    fun getFieldSnapshot(field: DeviceInfoField): DeviceInfoFieldSnapshot {
        synchronized(lock) {
            ensureInitialized()
            return readSlotLocked(field)
        }
    }

    fun getStatus(): DeviceInfoStatus {
        synchronized(lock) {
            ensureInitialized()
            return getStatusLocked()
        }
    }

    private fun getStatusLocked(): DeviceInfoStatus {
        val globalSeq = buf.getLong(OFF_HDR_GLOBAL_SEQ)
        val snaps = DeviceInfoField.entries.map { readSlotLocked(it) }
        return DeviceInfoStatus(globalSeq = globalSeq, snapshots = snaps)
    }

    private fun writeSlotLocked(
        field: DeviceInfoField,
        overridden: Boolean,
        strVal: String,
        intVal: Int
    ) {
        val base = slotOffset(field.id)
        val prevUpdate = buf.getLong(base + OFF_UPDATE_COUNT)
        val curSeq = normalizeEvenSeq(buf.getInt(base + OFF_SEQ))

        buf.putInt(base + OFF_SEQ, curSeq + 1)
        memFence += 1

        buf.putInt(base + OFF_FIELD_ID, field.id)
        buf.putInt(base + OFF_OVERRIDDEN, if (overridden) 1 else 0)
        buf.putInt(base + OFF_VALUE_TYPE, if (field.isInt) VAL_TYPE_INT32 else VAL_TYPE_STRING)
        buf.putInt(base + OFF_INT_VALUE, if (overridden && field.isInt) intVal else 0)
        buf.putLong(base + OFF_UPDATE_COUNT, prevUpdate + 1L)

        // Zero-fill str_value[128] and write UTF-8 bytes (max 127 bytes + NUL)
        for (i in 0 until STR_MAX) {
            buf.put(base + OFF_STR_VALUE + i, 0)
        }
        if (overridden && !field.isInt && strVal.isNotEmpty()) {
            val bytes = strVal.toByteArray(Charsets.UTF_8)
            val copyLen = minOf(bytes.size, STR_MAX - 1)
            for (i in 0 until copyLen) {
                buf.put(base + OFF_STR_VALUE + i, bytes[i])
            }
        }

        memFence += 1
        buf.putInt(base + OFF_SEQ, curSeq + 2)
    }

    private fun bumpGlobalSeqLocked() {
        buf.putLong(OFF_HDR_GLOBAL_SEQ, buf.getLong(OFF_HDR_GLOBAL_SEQ) + 1L)
        val unused = memFence
        if (unused == Int.MIN_VALUE) memFence = 0
    }

    private fun readSlotLocked(field: DeviceInfoField): DeviceInfoFieldSnapshot {
        val base = slotOffset(field.id)
        val overridden = buf.getInt(base + OFF_OVERRIDDEN) == 1
        val updateCount = buf.getLong(base + OFF_UPDATE_COUNT)
        return if (field.isInt) {
            val intVal = if (overridden) buf.getInt(base + OFF_INT_VALUE) else null
            DeviceInfoFieldSnapshot(
                field = field,
                overridden = overridden,
                stringValue = null,
                intValue = intVal,
                updateCount = updateCount
            )
        } else {
            val strVal = if (overridden) readCString(base + OFF_STR_VALUE, STR_MAX) else null
            DeviceInfoFieldSnapshot(
                field = field,
                overridden = overridden,
                stringValue = strVal,
                intValue = null,
                updateCount = updateCount
            )
        }
    }

    private fun readCString(offset: Int, maxLen: Int): String {
        val bytes = ByteArray(maxLen)
        var len = 0
        while (len < maxLen) {
            val b = buf.get(offset + len)
            if (b.toInt() == 0) break
            bytes[len] = b
            len++
        }
        return String(bytes, 0, len, Charsets.UTF_8)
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
        const val SHM_MAGIC = 0x484F4144
        const val SHM_VERSION = 1
        const val MAX_SLOTS = 48
        const val HEADER_SIZE = 64
        const val SLOT_SIZE = 160
        const val STR_MAX = 128
        const val TOTAL_SIZE = HEADER_SIZE + MAX_SLOTS * SLOT_SIZE

        private const val VAL_TYPE_STRING = 0
        private const val VAL_TYPE_INT32 = 1

        private const val OFF_HDR_MAGIC = 0x00
        private const val OFF_HDR_VERSION = 0x04
        private const val OFF_HDR_SLOT_COUNT = 0x08
        private const val OFF_HDR_SLOT_SIZE = 0x0C
        private const val OFF_HDR_GLOBAL_SEQ = 0x10

        private const val OFF_SEQ = 0x00
        private const val OFF_FIELD_ID = 0x04
        private const val OFF_OVERRIDDEN = 0x08
        private const val OFF_VALUE_TYPE = 0x0C
        private const val OFF_INT_VALUE = 0x10
        private const val OFF_UPDATE_COUNT = 0x18
        private const val OFF_STR_VALUE = 0x20
    }
}
