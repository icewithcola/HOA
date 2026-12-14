package app.hackeris.hoa.sensor

import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.sin
import kotlin.math.sqrt

/**
 * Estimates OpenHarmony Orientation sensor angles (`alpha`, `beta`, `gamma` in degrees)
 * by fusing existing hardware accelerometer (`m/s^2`) and gyroscope (`rad/s`) samples.
 */
class OrientationEstimator {

    private var initialized = false
    private var hasGyro = false
    private var lastGyroNs = 0L

    // Unit quaternion representing rotation from device frame to Earth frame: Rz(alpha)*Rx(beta)*Ry(gamma)
    private var qw = 1.0
    private var qx = 0.0
    private var qy = 0.0
    private var qz = 0.0

    fun reset() {
        initialized = false
        hasGyro = false
        lastGyroNs = 0L
        qw = 1.0
        qx = 0.0
        qy = 0.0
        qz = 0.0
    }

    fun onAccel(ax: Float, ay: Float, az: Float): FloatArray? {
        val norm = sqrt((ax * ax + ay * ay + az * az).toDouble())
        if (!norm.isFinite() || norm < 1e-3) {
            return if (initialized) extractEulerDegrees() else null
        }

        val gx = ax / norm
        val gy = ay / norm
        val gz = az / norm

        if (!initialized) {
            val (betaRad, gammaRad) = tiltFromGravity(gx, gy, gz)
            setFromZxyEuler(0.0, betaRad, gammaRad)
            initialized = true
            return extractEulerDegrees()
        }

        if (!hasGyro) {
            val (betaRad, gammaRad) = tiltFromGravity(gx, gy, gz)
            setFromZxyEuler(0.0, betaRad, gammaRad)
            return extractEulerDegrees()
        }

        // Only correct pitch/roll when total acceleration is reasonably close to 1g
        if (norm in 5.5..14.0) {
            val px = 2.0 * (qx * qz - qw * qy)
            val py = 2.0 * (qy * qz + qw * qx)
            val pz = qw * qw - qx * qx - qy * qy + qz * qz

            val dot = gx * px + gy * py + gz * pz
            if (dot < -0.95) {
                // Opposite hemisphere: snap tilt while preserving current alpha
                val currentAlphaRad = Math.toRadians(extractEulerDegrees()[0].toDouble())
                val (betaRad, gammaRad) = tiltFromGravity(gx, gy, gz)
                setFromZxyEuler(currentAlphaRad, betaRad, gammaRad)
            } else {
                val ex = gy * pz - gz * py
                val ey = gz * px - gx * pz
                val ez = gx * py - gy * px
                integrateBodyDelta(ex * ACCEL_CORRECTION_GAIN, ey * ACCEL_CORRECTION_GAIN, ez * ACCEL_CORRECTION_GAIN)
            }
        }

        return extractEulerDegrees()
    }

    fun onGyro(wx: Float, wy: Float, wz: Float, timestampNs: Long): FloatArray? {
        hasGyro = true
        if (!initialized) {
            lastGyroNs = timestampNs
            return null
        }
        val prevNs = lastGyroNs
        lastGyroNs = timestampNs
        if (prevNs > 0L && timestampNs > prevNs) {
            val dt = (timestampNs - prevNs) * 1e-9
            if (dt > 0.0 && dt <= MAX_GYRO_DT_SEC) {
                integrateBodyDelta(wx * dt, wy * dt, wz * dt)
            }
        }
        return extractEulerDegrees()
    }

    private fun tiltFromGravity(gx: Double, gy: Double, gz: Double): Pair<Double, Double> {
        val horiz = hypot(gx, gz)
        return if (gz >= 0.0) {
            atan2(gy, horiz) to atan2(-gx, gz)
        } else {
            atan2(gy, -horiz) to atan2(gx, -gz)
        }
    }

    private fun setFromZxyEuler(alphaRad: Double, betaRad: Double, gammaRad: Double) {
        val ca = cos(alphaRad * 0.5)
        val sa = sin(alphaRad * 0.5)
        val cb = cos(betaRad * 0.5)
        val sb = sin(betaRad * 0.5)
        val cg = cos(gammaRad * 0.5)
        val sg = sin(gammaRad * 0.5)

        // q = q_z(alpha) * q_x(beta) * q_y(gamma)
        val qxyW = cb * cg
        val qxyX = sb * cg
        val qxyY = cb * sg
        val qxyZ = sb * sg

        qw = ca * qxyW - sa * qxyZ
        qx = ca * qxyX - sa * qxyY
        qy = ca * qxyY + sa * qxyX
        qz = ca * qxyZ + sa * qxyW
        normalizeQuat()
    }

    private fun integrateBodyDelta(dx: Double, dy: Double, dz: Double) {
        val dw = -0.5 * (qx * dx + qy * dy + qz * dz)
        val dqx = 0.5 * (qw * dx + qy * dz - qz * dy)
        val dqy = 0.5 * (qw * dy - qx * dz + qz * dx)
        val dqz = 0.5 * (qw * dz + qx * dy - qy * dx)

        qw += dw
        qx += dqx
        qy += dqy
        qz += dqz
        normalizeQuat()
    }

    private fun normalizeQuat() {
        val mag = sqrt(qw * qw + qx * qx + qy * qy + qz * qz)
        if (mag > 1e-12) {
            val inv = 1.0 / mag
            qw *= inv
            qx *= inv
            qy *= inv
            qz *= inv
        } else {
            qw = 1.0
            qx = 0.0
            qy = 0.0
            qz = 0.0
        }
    }

    private fun extractEulerDegrees(): FloatArray {
        val r00 = qw * qw + qx * qx - qy * qy - qz * qz
        val r01 = 2.0 * (qx * qy - qw * qz)
        val r10 = 2.0 * (qx * qy + qw * qz)
        val r11 = qw * qw - qx * qx + qy * qy - qz * qz
        val r20 = 2.0 * (qx * qz - qw * qy)
        val r21 = (2.0 * (qy * qz + qw * qx)).coerceIn(-1.0, 1.0)
        val r22 = qw * qw - qx * qx - qy * qy + qz * qz

        val alphaRad: Double
        val betaRad: Double
        val gammaRad: Double

        if (abs(r21) < 0.9999) {
            val horiz = hypot(r20, r22)
            if (r22 >= 0.0) {
                betaRad = atan2(r21, horiz)
                gammaRad = atan2(-r20, r22)
                alphaRad = atan2(-r01, r11)
            } else {
                betaRad = atan2(r21, -horiz)
                gammaRad = atan2(r20, -r22)
                alphaRad = atan2(r01, -r11)
            }
        } else {
            betaRad = if (r21 > 0.0) Math.PI * 0.5 else -Math.PI * 0.5
            gammaRad = 0.0
            alphaRad = atan2(r10, r00)
        }

        var alphaDeg = ((Math.toDegrees(alphaRad) % 360.0) + 360.0) % 360.0
        if (alphaDeg >= 360.0 || abs(alphaDeg) < 1e-6) alphaDeg = 0.0

        var betaDeg = Math.toDegrees(betaRad)
        if (abs(betaDeg) < 1e-6) betaDeg = 0.0

        var gammaDeg = Math.toDegrees(gammaRad)
        if (abs(gammaDeg) < 1e-6) gammaDeg = 0.0

        return floatArrayOf(alphaDeg.toFloat(), betaDeg.toFloat(), gammaDeg.toFloat())
    }

    companion object {
        private const val ACCEL_CORRECTION_GAIN = 0.04
        private const val MAX_GYRO_DT_SEC = 0.5
    }
}
