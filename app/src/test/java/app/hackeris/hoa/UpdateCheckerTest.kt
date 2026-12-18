package app.hackeris.hoa

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class UpdateCheckerTest {
    @Test
    fun releaseVersionsMatchBuildCodesAcrossMidnight() {
        assertEquals(1219686400, UpdateChecker.parseVersionCode("26.12.18.00000"))
        assertEquals(1219772799, UpdateChecker.parseVersionCode("v26.12.18.86399"))
        assertEquals(1219772800, UpdateChecker.parseVersionCode("HOA 26.12.19.00000 (2026-12-19)"))
    }

    @Test
    fun legacyReleaseVersionsRemainComparable() {
        assertEquals(261218685, UpdateChecker.parseVersionCode("v26.12.18.685"))
        assertEquals(261217001, UpdateChecker.parseVersionCode("HOA 26.12.17.1 (2026-12-17)"))
        assertNull(UpdateChecker.parseVersionCode("26.12.18.86400"))
    }
}
