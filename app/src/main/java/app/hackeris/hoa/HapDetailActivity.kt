package app.hackeris.hoa

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Intent
import android.os.Bundle
import android.util.Log
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.hap.HapBundleLoader
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogCollector
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

class HapDetailActivity : AppCompatActivity() {

    private lateinit var bundleName: String
    private lateinit var moduleName: String
    private lateinit var mainAbility: String
    private lateinit var contentDir: File
    private lateinit var detailContainer: LinearLayout
    private var cachedLabel: String = ""
    private var cachedConfig: app.hackeris.hoa.hap.ModuleConfig? = null
    private var cachedSizeBytes: Long? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_hap_detail)

        bundleName = intent.getStringExtra("BUNDLE_NAME") ?: run { finish(); return }
        moduleName = intent.getStringExtra("MODULE_NAME") ?: run { finish(); return }
        mainAbility = intent.getStringExtra("ABILITY_NAME") ?: ""

        val fullName = "$bundleName.$moduleName"
        contentDir = File(filesDir, "hap/$fullName")
        if (!contentDir.isDirectory) {
            Toast.makeText(this, getString(R.string.toast_module_not_found, bundleName, moduleName), Toast.LENGTH_SHORT).show()
            finish()
            return
        }

        title = getString(R.string.dialog_app_info_title)

        cachedConfig = loadConfig()
        cachedLabel = if (cachedConfig != null) HapBundleLoader.resolveLabel(contentDir, cachedConfig!!) else bundleName

        detailContainer = findViewById(R.id.detail_content)
        rebuildContent()

        findViewById<Button>(R.id.detail_launch_button).setOnClickListener {
            launchHap()
        }

        Log.d(TAG, "Detail page: $bundleName/$moduleName")
    }

    override fun onResume() {
        super.onResume()
        if (::detailContainer.isInitialized) {
            rebuildContent()
        }
    }

    private fun rebuildContent() {
        detailContainer.removeAllViews()
        buildContent(detailContainer, cachedLabel, cachedConfig)
    }

    private fun loadConfig(): app.hackeris.hoa.hap.ModuleConfig? {
        // Use the shared metadata cache instead of re-reading and re-parsing
        // module.json on every open/resume.
        return HapBundleLoader.loadOrParseModuleConfig(contentDir)
    }

    private fun buildContent(
        container: LinearLayout,
        label: String,
        config: app.hackeris.hoa.hap.ModuleConfig?
    ) {
        // --- App label ---
        addText(container, label, 22f, bold = true)
        addText(container, bundleName, 13f)

        if (config != null) {
            // --- Module ---
            addSection(container, getString(R.string.label_module))
            addRow(container, getString(R.string.label_module), config.name)
            addRow(container, "Type", config.type)
            if (config.vendor.isNotBlank()) {
                addRow(container, getString(R.string.label_vendor), config.vendor)
            }

            // --- Version ---
            addSection(container, getString(R.string.label_version))
            addRow(container, getString(R.string.label_version), "${config.versionName} (${config.versionCode})")
            if (config.compileSdkVersion.isNotBlank()) {
                addRow(container, "Compile SDK", config.compileSdkVersion)
            }
            addRow(container, "Target API", config.targetApiVersion.toString())
            addRow(container, "Min API", config.minApiVersion.toString())
            if (config.virtualMachine.isNotBlank()) {
                addRow(container, "VM", config.virtualMachine)
            }

            // --- Size ---
            addSection(container, getString(R.string.label_size))
            addRow(container, getString(R.string.label_size), formatSize(contentDir))

            // --- Permissions ---
            if (config.requestPermissions.isNotEmpty()) {
                addSection(container, getString(R.string.label_permissions) + " (${config.requestPermissions.size})")
                config.requestPermissions.forEach { addBullet(container, it) }
            }

            // --- Abilities ---
            if (config.abilities.isNotEmpty()) {
                addSection(container, getString(R.string.label_abilities) + " (${config.abilities.size})")
                config.abilities.forEach { a ->
                    val details = buildString {
                        append(a.name)
                        append("  [").append(a.type).append("]")
                        if (a.launchType != "singleton") append("  launch=").append(a.launchType)
                        if (a.exported) append("  exported")
                    }
                    addBullet(container, details)
                }
            }

            // --- Pages ---
            if (config.pages.isNotEmpty()) {
                addSection(container, getString(R.string.label_pages) + " (${config.pages.size})")
                config.pages.forEach { addBullet(container, it) }
            }
        }

        // --- Process Slots (if currently running) ---
        val matchingSlots = ProcessSlotManager.getSlotStatus(this)
            .filter { it.state != "free" && it.bundleName == bundleName && it.moduleName == moduleName }
        addSection(container, getString(R.string.section_process_slots))
        if (matchingSlots.isEmpty()) {
            addRow(container, "State", "Stopped")
        } else {
            for (s in matchingSlots) {
                val info = buildString {
                    append(":hap").append(s.slot).append(" [").append(s.state).append("]")
                    if (s.pid != null) append(" pid=").append(s.pid)
                    if (s.rssKb != null) append(" rss=").append("%.1f MB".format(s.rssKb / 1024.0))
                    if (s.uptimeMs != null) append(" up=").append("${s.uptimeMs / 1000L}s")
                }
                addBullet(container, info)
            }
        }

        // --- Last Boot Timings ---
        val lastBoot = BootProfiler.loadLastHapBoot(filesDir, bundleName, moduleName)
        addSection(container, getString(R.string.section_boot_timings))
        if (lastBoot == null) {
            addRow(container, "Status", "No launch recorded yet")
        } else {
            addRow(container, "Total", "${lastBoot.totalDurationMs} ms (pid=${lastBoot.pid})")
            lastBoot.elfCacheHit?.let { hit ->
                addRow(
                    container,
                    "ELF Cache",
                    "${if (hit) "HIT" else "MISS"} (${lastBoot.elfTotalSo} .so, ${lastBoot.elfPatchedSo} patched)"
                )
            }
            addRow(container, "Native Libs", "${lastBoot.loadedLibsCount} loaded, ${lastBoot.failedLibsCount} failed")
            for (p in lastBoot.phases) {
                val extra = if (p.detail.isNotBlank()) " — ${p.detail}" else ""
                val status = if (p.ok) "" else " [FAIL]"
                addBullet(container, "${p.name}: ${p.durationMs}ms (+${p.startOffsetMs}ms)$status$extra")
            }
            val failedLibs = lastBoot.nativeLibs.filter { !it.ok }
            if (failedLibs.isNotEmpty()) {
                addSection(container, getString(R.string.section_native_failures) + " (${failedLibs.size})")
                for (f in failedLibs) {
                    val neededStr = if (f.needed.isNotEmpty()) "\n   DT_NEEDED: ${f.needed.joinToString(", ")}" else ""
                    addBullet(container, "${f.name}: ${f.error ?: "unknown error"}$neededStr")
                }
            }
        }

        // --- Native libs & ELF Patch Cache ---
        val libs = scanNativeLibs()
        val cacheInfo = ElfPatchCache.inspectModule(contentDir)
        if (libs.isNotEmpty()) {
            addSection(container, getString(R.string.section_elf_cache))
            addRow(container, "Status", if (cacheInfo.isCached) "Valid (cached)" else "Uncached (will patch on launch)")
            if (cacheInfo.isCached) {
                addRow(container, "Schema / Cached .so", "v${cacheInfo.schemaVersion} / ${cacheInfo.loadOrderCount} .so")
                cacheInfo.updatedAtEpochMs?.let { ts ->
                    val formatted = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date(ts))
                    addRow(container, "Cached At", formatted)
                }
            }

            val repatchBtn = Button(this).apply {
                text = getString(R.string.btn_force_repatch)
                setOnClickListener {
                    val removed = ElfPatchCache.invalidateModule(contentDir)
                    val msg = if (removed > 0) {
                        getString(R.string.toast_elf_cache_cleared_fmt, removed)
                    } else {
                        getString(R.string.toast_elf_cache_empty)
                    }
                    Toast.makeText(this@HapDetailActivity, msg, Toast.LENGTH_SHORT).show()
                    rebuildContent()
                }
            }
            container.addView(repatchBtn)

            var totalSize = 0L
            addSection(container, "Native Libraries (${libs.size})")
            libs.forEach { (name, size) ->
                totalSize += size
                addBullet(container, "$name  —  ${formatBytes(size)}")
            }
            addRow(container, "Total", formatBytes(totalSize))
        }

        // --- Diagnostic copy button ---
        addSpacer(container, 16)
        val copyDiagBtn = Button(this).apply {
            text = getString(R.string.btn_copy_diagnostics)
            setOnClickListener {
                copyDiagnosticsToClipboard()
            }
        }
        container.addView(copyDiagBtn)
    }

    private fun copyDiagnosticsToClipboard() {
        Thread {
            val report = LogCollector.buildDiagnosticText(this, bundleName, moduleName)
            runOnUiThread {
                val cm = getSystemService(ClipboardManager::class.java)
                cm?.setPrimaryClip(ClipData.newPlainText("HOA Diagnostics", report))
                Toast.makeText(this, R.string.toast_diagnostics_copied, Toast.LENGTH_SHORT).show()
            }
        }.start()
    }

    private fun scanNativeLibs(): List<Pair<String, Long>> {
        val libsDir = File(contentDir, "libs/arm64-v8a")
        if (!libsDir.isDirectory) return emptyList()
        return libsDir.listFiles()
            ?.filter { HapBundleLoader.isNativeLibraryName(it.name) }
            ?.sortedBy { it.name }
            ?.map { it.name to it.length() }
            ?: emptyList()
    }

    private fun launchHap() {
        val slot = ProcessSlotManager.allocateSlot(this, contentDir.absolutePath)
        if (slot < 0) {
            Toast.makeText(this, getString(R.string.toast_slots_full_fmt, ProcessSlotManager.MAX_SLOTS), Toast.LENGTH_LONG).show()
            return
        }
        Log.i(TAG, "Launching HAP slot=$slot bundle=$bundleName/$moduleName/$mainAbility")
        val intent = Intent().apply {
            setClassName(packageName, "${packageName}.HoaAbilityActivity$slot")
            putExtra("BUNDLE_NAME", bundleName)
            putExtra("MODULE_NAME", moduleName)
            putExtra("ABILITY_NAME", mainAbility)
            putExtra("PROCESS_SLOT", slot)
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_NEW_DOCUMENT or Intent.FLAG_ACTIVITY_MULTIPLE_TASK)
        }
        startActivity(intent)
    }

    // ---- UI helpers ----

    // Theme-aware colors: values/colors.xml (light) + values-night/colors.xml (dark)
    // keep these readable on the dark surface background.
    private val textColorPrimary by lazy {
        @Suppress("DEPRECATION") getColor(R.color.hoa_on_surface)
    }
    private val sectionColor by lazy {
        @Suppress("DEPRECATION") getColor(R.color.hoa_primary)
    }

    private fun addText(container: LinearLayout, text: String, size: Float, bold: Boolean = false, color: Int? = null) {
        val tv = TextView(this).apply {
            this.text = text
            textSize = size
            if (bold) setTypeface(typeface, android.graphics.Typeface.BOLD)
            setTextColor(color ?: textColorPrimary)
            setPadding(0, dp(2), 0, dp(2))
        }
        container.addView(tv)
    }

    private fun addSpacer(container: LinearLayout, heightDp: Int) {
        val v = android.view.View(this).apply {
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(heightDp)
            )
        }
        container.addView(v)
    }

    private fun addSection(container: LinearLayout, title: String) {
        addSpacer(container, 20)
        val tv = TextView(this).apply {
            text = title
            textSize = 14f
            setTypeface(typeface, android.graphics.Typeface.BOLD)
            setTextColor(sectionColor)
            setPadding(0, dp(6), 0, dp(6))
        }
        container.addView(tv)
        val div = android.view.View(this).apply {
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(1)
            )
            setBackgroundColor(sectionColor and 0x00FFFFFF or 0x33000000)
        }
        container.addView(div)
    }

    private fun addRow(container: LinearLayout, label: String, value: String) {
        val tv = TextView(this).apply {
            text = "$label:  $value"
            textSize = 14f
            setTextColor(textColorPrimary)
            setPadding(dp(8), dp(5), 0, dp(5))
        }
        container.addView(tv)
    }

    private fun addBullet(container: LinearLayout, text: String) {
        val tv = TextView(this).apply {
            this.text = "•  $text"
            textSize = 14f
            setTextColor(textColorPrimary)
            setPadding(dp(16), dp(4), 0, dp(4))
        }
        container.addView(tv)
    }

    private fun dp(v: Int): Int = (v * resources.displayMetrics.density).toInt()

    private fun formatSize(dir: File): String {
        // dirSize walks every file in the extracted HAP (including ~80 MB libs)
        // and used to run on the UI thread on every resume; cache it per page.
        val size = cachedSizeBytes ?: dirSize(dir).also { cachedSizeBytes = it }
        return formatBytes(size)
    }

    private fun dirSize(dir: File): Long {
        if (!dir.isDirectory) return dir.length()
        var size = 0L
        dir.listFiles()?.forEach { f ->
            size += if (f.isDirectory) dirSize(f) else f.length()
        }
        return size
    }

    private fun formatBytes(bytes: Long): String = when {
        bytes >= 1024 * 1024 -> "%.1f MB".format(bytes / (1024.0 * 1024.0))
        bytes >= 1024 -> "%.1f KB".format(bytes / 1024.0)
        else -> "$bytes B"
    }

    companion object {
        private const val TAG = "HOA.Detail"
    }
}
