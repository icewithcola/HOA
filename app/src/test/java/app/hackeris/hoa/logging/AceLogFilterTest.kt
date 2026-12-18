package app.hackeris.hoa.logging

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AceLogFilterTest {

    @Test
    fun dropsDisplayInfoPerFrameQueries() {
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getDisplayId called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getOrentation called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getWidth called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getHeight called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getRefreshRate called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getDensityPixels called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getScaledDensity called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getDensityDpi called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getXDpi called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayInfo", "getYDpi called."))
    }

    @Test
    fun dropsTracedAdapterLifecycleTags() {
        assertTrue(AceLogFilter.shouldDropDebug("DisplayManagerAgent", "onChange called."))
        assertTrue(AceLogFilter.shouldDropDebug("DisplayManagerAgent", "DisplayManagerAgent created."))
        assertTrue(AceLogFilter.shouldDropDebug("WindowViewCommon", "WindowonApplyWindowInsets"))
    }

    @Test
    fun dropsGenericCalledTraceMessagesOnAnyTag() {
        assertTrue(AceLogFilter.shouldDropDebug("SomeNativeShim", "doSomething called."))
    }

    @Test
    fun keepsOtherDebugLogs() {
        assertFalse(AceLogFilter.shouldDropDebug("PlayerPlugin", "setDataSourceWithUrl failed"))
        assertFalse(AceLogFilter.shouldDropDebug("HOA.Net", "connected"))
    }
}
