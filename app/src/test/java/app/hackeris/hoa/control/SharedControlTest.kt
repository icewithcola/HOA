package app.hackeris.hoa.control

import app.hackeris.hoa.debug.DebugCommandHandler
import app.hackeris.hoa.debug.DebugControlTest
import app.hackeris.hoa.deviceinfo.DeviceInfoCommandHandler
import app.hackeris.hoa.deviceinfo.DeviceInfoStateStore
import app.hackeris.hoa.sensor.SensorCommandHandler
import app.hackeris.hoa.sensor.SensorStateStore
import java.io.File

internal class TestControlServer(
    dir: File,
    sensors: SensorCommandHandler? = null,
    device: DeviceInfoStateStore? = null,
    hap: HapCommandHandler = HapCommandHandler(HapControlTest.FakeHapControlBackend()),
    debug: DebugCommandHandler = DebugCommandHandler(DebugControlTest.FakeDebugBackend()),
    maxUploadBytes: Long = 512 * 1024
) {
    private val sensorStore = if (sensors == null) SensorStateStore(File(dir, "test.sensor")) else null
    private val deviceStore = if (device == null) DeviceInfoStateStore(File(dir, "test.device")) else null
    private val server = HoaControlServer(
        sensors ?: SensorCommandHandler(sensorStore!!), DeviceInfoCommandHandler(device ?: deviceStore!!),
        hap, debug, File(dir, "uploads"), 0, "127.0.0.1", maxUploadBytes
    )
    val localPort get() = server.localPort
    fun start() = server.start()
    fun stop() {
        server.stop()
        sensorStore?.close()
        deviceStore?.close()
    }
}
