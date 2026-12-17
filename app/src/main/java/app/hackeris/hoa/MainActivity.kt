package app.hackeris.hoa

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ShortcutInfo
import android.content.pm.ShortcutManager
import android.content.res.ColorStateList
import android.graphics.Bitmap
import android.graphics.drawable.Icon
import android.net.Uri
import android.os.Bundle
import android.view.LayoutInflater
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.view.ViewGroup
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.PopupMenu
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.appcompat.widget.SearchView
import androidx.core.content.ContextCompat
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import app.hackeris.hoa.hap.HapBundleLoader
import app.hackeris.hoa.hap.HapInstaller
import app.hackeris.hoa.hap.HapParseException
import app.hackeris.hoa.hap.InstalledHap
import app.hackeris.hoa.hap.ModuleConfig
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogWriter
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.floatingactionbutton.ExtendedFloatingActionButton
import com.google.android.material.progressindicator.LinearProgressIndicator
import com.google.android.material.snackbar.Snackbar
import java.io.File
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.Executors

enum class SortMode {
    NAME, TIME_DESC, TIME_ASC
}

class MainActivity : AppCompatActivity() {

    private lateinit var installer: HapInstaller
    private lateinit var toolbar: MaterialToolbar
    private lateinit var installProgress: LinearProgressIndicator
    private lateinit var hapList: RecyclerView
    private lateinit var emptyState: View
    private lateinit var emptyIcon: ImageView
    private lateinit var emptyTitle: TextView
    private lateinit var emptyHint: TextView
    private lateinit var emptyInstallButton: MaterialButton
    private lateinit var installButton: ExtendedFloatingActionButton
    private var searchView: SearchView? = null
    private var sortMenu: Menu? = null

    private val hapAdapter = HapListAdapter()
    private var allHaps = listOf<InstalledHap>()
    private var installedHaps = listOf<InstalledHap>()
    private var activeSlotsByModule = emptyMap<String, Int>()
    private var activeSlotsByBundle = emptyMap<String, Int>()
    private var sortMode = SortMode.TIME_ASC
    private var searchQuery = ""

    private val hapInstallReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            refreshHapListAsync()
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        BootProfiler.beginPhase("main_activity_create")
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        installer = HapInstaller(this)
        toolbar = findViewById(R.id.main_toolbar)
        setSupportActionBar(toolbar)

        installProgress = findViewById(R.id.install_progress)
        hapList = findViewById(R.id.hap_list)
        emptyState = findViewById(R.id.empty_state)
        emptyIcon = findViewById(R.id.empty_icon)
        emptyTitle = findViewById(R.id.empty_title)
        emptyHint = findViewById(R.id.empty_hint)
        emptyInstallButton = findViewById(R.id.empty_install_button)
        installButton = findViewById(R.id.install_button)

        hapList.layoutManager = LinearLayoutManager(this)
        hapList.adapter = hapAdapter

        installButton.setOnClickListener { openHapPicker() }
        emptyInstallButton.setOnClickListener { openHapPicker() }

        LogWriter.e(TAG, "========== HOA MainActivity START ==========")

        // Handle HAP file opened from file manager or shared from another app
        handleIntent(intent)

        // First-launch disclaimer
        val prefs = getSharedPreferences("hoa_prefs", MODE_PRIVATE)
        if (!prefs.getBoolean("first_launch_done", false)) {
            MaterialAlertDialogBuilder(this)
                .setTitle(getString(R.string.first_launch_title))
                .setMessage(getString(R.string.first_launch_msg))
                .setCancelable(false)
                .setPositiveButton(getString(R.string.first_launch_btn)) { _, _ ->
                    prefs.edit().putBoolean("first_launch_done", true).apply()
                }
                .show()
        }

        ContextCompat.registerReceiver(
            this,
            hapInstallReceiver,
            IntentFilter("app.hackeris.hoa.HAP_INSTALLED"),
            ContextCompat.RECEIVER_NOT_EXPORTED
        )
        DevServiceDefaults.ensureDefaultsAndStartServices(this)
        BootProfiler.endPhase("main_activity_create")
        BootProfiler.persistAsync(filesDir)
    }

    override fun onDestroy() {
        super.onDestroy()
        try { unregisterReceiver(hapInstallReceiver) } catch (_: Exception) {}
    }

    override fun onNewIntent(intent: Intent?) {
        super.onNewIntent(intent)
        intent?.let { handleIntent(it) }
    }

    override fun onResume() {
        super.onResume()
        refreshHapListAsync()
    }

    /**
     * Runs [refreshHapList] off the UI thread: it stats every installed HAP and
     * probes up to 10 slot files + /proc for each running slot.  Results are
     * applied back on the main thread.
     */
    private fun refreshHapListAsync() {
        listExecutor.execute {
            val haps = installer.getInstalledHaps()
            val statuses = ProcessSlotManager.getSlotStatus(this)
            runOnUiThread { applyHapList(haps, statuses) }
        }
    }

    private fun handleIntent(intent: Intent) {
        // Shortcut launch: MIUI may rewrite the pinned shortcut intent from
        // HoaShortcutActivity → MainActivity.  If we see shortcut extras,
        // allocate a slot and forward regardless of the action.
        val shortcutBundle = intent.getStringExtra("BUNDLE_NAME")
        if (shortcutBundle != null) {
            val module = intent.getStringExtra("MODULE_NAME") ?: "entry"
            val ability = intent.getStringExtra("ABILITY_NAME") ?: "EntryAbility"
            handleShortcutLaunch(shortcutBundle, module, ability)
            return
        }

        val uri: Uri? = when (intent.action) {
            Intent.ACTION_VIEW -> intent.data
            Intent.ACTION_SEND -> {
                @Suppress("DEPRECATION")
                intent.getParcelableExtra(Intent.EXTRA_STREAM)
            }
            else -> return
        }
        if (uri != null) {
            LogWriter.e(TAG, "Handling HAP from intent: action=${intent.action} uri=$uri")
            previewAndInstallHap(uri)
        }
    }

    private fun handleShortcutLaunch(bundle: String, module: String, ability: String) {
        if (ProcessSlotManager.launchHap(this, bundle, module, ability) < 0) {
            Toast.makeText(this, getString(R.string.dialog_no_slots_msg, ProcessSlotManager.MAX_SLOTS), Toast.LENGTH_LONG).show()
        }
    }

    private fun refreshHapList() {
        applyHapList(installer.getInstalledHaps(), ProcessSlotManager.getSlotStatus(this))
    }

    private fun applyHapList(
        haps: List<InstalledHap>,
        statuses: List<ProcessSlotManager.SlotStatus>
    ) {
        if (isFinishing || isDestroyed) return
        allHaps = haps

        val moduleSlots = HashMap<String, Int>()
        val bundleSlots = HashMap<String, Int>()
        for (status in statuses) {
            if (status.state == "free") continue
            val bundle = status.bundleName ?: continue
            bundleSlots.putIfAbsent(bundle, status.slot)
            val module = status.moduleName
            if (!module.isNullOrBlank()) {
                moduleSlots.putIfAbsent("$bundle.$module", status.slot)
            }
        }
        activeSlotsByModule = moduleSlots
        activeSlotsByBundle = bundleSlots

        updateToolbarSubtitle()
        filterAndSort()
    }

    private fun updateToolbarSubtitle() {
        toolbar.subtitle = if (allHaps.isNotEmpty()) {
            resources.getQuantityString(R.plurals.main_subtitle_app_count, allHaps.size, allHaps.size)
        } else {
            getString(R.string.main_subtitle_default)
        }
    }

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main_toolbar, menu)

        val searchItem = menu.findItem(R.id.action_search)
        searchView = (searchItem.actionView as SearchView).apply {
            queryHint = getString(R.string.hint_search_haps)
            setOnQueryTextListener(object : SearchView.OnQueryTextListener {
                override fun onQueryTextSubmit(query: String?): Boolean {
                    searchQuery = query?.trim()?.lowercase() ?: ""
                    filterAndSort()
                    clearFocus()
                    return true
                }

                override fun onQueryTextChange(newText: String?): Boolean {
                    searchQuery = newText?.trim()?.lowercase() ?: ""
                    filterAndSort()
                    return true
                }
            })
        }

        sortMenu = menu.findItem(R.id.action_sort_menu).subMenu
        sortMenu?.findItem(sortModeToItemId())?.isChecked = true

        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        val newMode = when (item.itemId) {
            R.id.action_sort_name -> SortMode.NAME
            R.id.action_sort_time_desc -> SortMode.TIME_DESC
            R.id.action_sort_time_asc -> SortMode.TIME_ASC
            R.id.action_settings -> {
                startActivity(Intent(this, SettingsActivity::class.java))
                return true
            }
            else -> return super.onOptionsItemSelected(item)
        }
        if (newMode != sortMode) {
            sortMode = newMode
            item.isChecked = true
            filterAndSort()
        }
        return true
    }

    private fun sortModeToItemId(): Int = when (sortMode) {
        SortMode.NAME -> R.id.action_sort_name
        SortMode.TIME_DESC -> R.id.action_sort_time_desc
        SortMode.TIME_ASC -> R.id.action_sort_time_asc
    }

    private fun filterAndSort() {
        val filtered = if (searchQuery.isEmpty()) {
            allHaps
        } else {
            allHaps.filter { hap ->
                val label = HapBundleLoader.resolveLabel(hap.contentDir, hap.moduleConfig)
                label.lowercase().contains(searchQuery) ||
                    hap.bundleName.lowercase().contains(searchQuery) ||
                    hap.moduleName.lowercase().contains(searchQuery)
            }
        }

        installedHaps = when (sortMode) {
            SortMode.NAME -> filtered.sortedBy {
                HapBundleLoader.resolveLabel(it.contentDir, it.moduleConfig).lowercase()
            }
            SortMode.TIME_DESC -> filtered.sortedByDescending { it.contentDir.lastModified() }
            SortMode.TIME_ASC -> filtered.sortedBy { it.contentDir.lastModified() }
        }

        hapAdapter.notifyDataSetChanged()

        if (installedHaps.isEmpty()) {
            hapList.visibility = View.GONE
            emptyState.visibility = View.VISIBLE
            if (allHaps.isEmpty()) {
                emptyIcon.setImageResource(R.drawable.ic_apps)
                emptyTitle.setText(R.string.empty_no_haps_title)
                emptyHint.setText(R.string.empty_no_haps_hint)
                emptyInstallButton.visibility = View.VISIBLE
            } else {
                emptyIcon.setImageResource(R.drawable.ic_search_off)
                emptyTitle.setText(R.string.empty_no_search_title)
                emptyHint.setText(R.string.empty_no_search_hint)
                emptyInstallButton.visibility = View.GONE
            }
        } else {
            hapList.visibility = View.VISIBLE
            emptyState.visibility = View.GONE
        }
    }

    private fun openHapPicker() {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        @Suppress("DEPRECATION")
        startActivityForResult(intent, REQUEST_PICK_HAP)
    }

    @Deprecated("Use Activity Result API")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode == REQUEST_PICK_HAP && resultCode == RESULT_OK) {
            val uri = data?.data ?: return
            val name = queryFileName(uri)
            if (name != null && !name.endsWith(".hap", ignoreCase = true) && !name.endsWith(".app", ignoreCase = true)) {
                Snackbar.make(
                    findViewById(android.R.id.content),
                    R.string.err_not_hap_file,
                    Snackbar.LENGTH_SHORT
                ).show()
                return
            }
            previewAndInstallHap(uri)
        }
    }

    private fun queryFileName(uri: Uri): String? {
        val cursor = contentResolver.query(uri, null, null, null, null)
        return cursor?.use {
            if (it.moveToFirst()) {
                val idx = it.getColumnIndex(android.provider.OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) it.getString(idx) else null
            } else null
        }
    }

    private fun setInstallBusy(busy: Boolean, labelRes: Int = R.string.btn_install_hap) {
        installProgress.visibility = if (busy) View.VISIBLE else View.GONE
        installButton.isEnabled = !busy
        installButton.text = getString(labelRes)
        emptyInstallButton.isEnabled = !busy
    }

    private fun previewAndInstallHap(uri: Uri) {
        setInstallBusy(true, R.string.btn_extracting)

        Thread {
            try {
                val tmpFile = File(cacheDir, "hap_preview_${System.currentTimeMillis()}")
                contentResolver.openInputStream(uri)?.use { input ->
                    tmpFile.outputStream().use { out -> input.copyTo(out) }
                } ?: throw IllegalStateException("Cannot open selected file")

                var hapPath: String
                var config: ModuleConfig
                try {
                    config = HapBundleLoader().previewConfig(tmpFile.absolutePath)
                    hapPath = tmpFile.absolutePath
                } catch (e: HapParseException) {
                    if (!HapBundleLoader().isAppPackage(tmpFile.absolutePath)) throw e
                    hapPath = HapBundleLoader().unwrapSingleHap(tmpFile.absolutePath)
                    tmpFile.delete()
                    config = HapBundleLoader().previewConfig(hapPath)
                }

                val finalHapPath = hapPath
                runOnUiThread {
                    setInstallBusy(false)
                    if (!isFinishing && !isDestroyed) {
                        showInstallPreviewDialog(File(finalHapPath), config)
                    } else {
                        File(finalHapPath).delete()
                    }
                }
            } catch (e: Exception) {
                LogWriter.e(TAG, "HAP preview failed", e)
                runOnUiThread {
                    Toast.makeText(
                        this, getString(R.string.toast_install_failed_fmt, e.message), Toast.LENGTH_LONG
                    ).show()
                    setInstallBusy(false)
                }
            }
        }.start()
    }

    private fun showInstallPreviewDialog(tmpFile: File, config: ModuleConfig) {
        val sb = StringBuilder()

        fun row(label: String, value: String) {
            sb.append(label).append(": ").append(value).append("\n")
        }

        row(getString(R.string.label_bundle_name), config.bundleName.ifEmpty { "—" })
        row(getString(R.string.label_module), "${config.name} (${config.type})")
        row(getString(R.string.label_version), "${config.versionName} (${config.versionCode})")
        row(getString(R.string.label_sdk), "target=${config.targetApiVersion}  min=${config.minApiVersion}")

        if (config.requestPermissions.isNotEmpty()) {
            sb.append("\n").append(getString(R.string.label_permissions))
                .append(" (").append(config.requestPermissions.size).append("):\n")
            config.requestPermissions.forEach { sb.append("  • ").append(it).append("\n") }
        }

        if (config.abilities.isNotEmpty()) {
            sb.append("\n").append(getString(R.string.label_abilities))
                .append(" (").append(config.abilities.size).append("):\n")
            config.abilities.forEach { a ->
                sb.append("  • ").append(a.name).append(" (").append(a.type).append(")\n")
            }
        }

        val px24 = (24 * resources.displayMetrics.density).toInt()
        val px12 = (12 * resources.displayMetrics.density).toInt()
        val px4 = (4 * resources.displayMetrics.density).toInt()
        val contentView = TextView(this).apply {
            text = sb.toString().trimEnd()
            textSize = 14f
            setTextColor(ContextCompat.getColor(this@MainActivity, R.color.hoa_on_surface))
            setPadding(px24, px12, px24, px4)
            setLineSpacing(4f, 1f)
        }
        val scrollView = ScrollView(this).apply {
            addView(contentView)
        }

        MaterialAlertDialogBuilder(this)
            .setTitle(getString(R.string.dialog_install_preview_title))
            .setView(scrollView)
            .setPositiveButton(getString(R.string.btn_install)) { _, _ ->
                doInstall(tmpFile)
            }
            .setNegativeButton(android.R.string.cancel) { _, _ ->
                tmpFile.delete()
            }
            .setOnCancelListener { tmpFile.delete() }
            .show()
    }

    private fun doInstall(tmpFile: File) {
        setInstallBusy(true, R.string.btn_installing)

        Thread {
            try {
                val result = installer.install(tmpFile.absolutePath)
                runOnUiThread {
                    Toast.makeText(
                        this, getString(R.string.toast_installed_fmt, result.bundleName), Toast.LENGTH_SHORT
                    ).show()
                    refreshHapListAsync()
                    setInstallBusy(false)
                }
            } catch (e: Exception) {
                LogWriter.e(TAG, "HAP install failed", e)
                runOnUiThread {
                    Toast.makeText(
                        this, getString(R.string.toast_install_failed_fmt, e.message), Toast.LENGTH_LONG
                    ).show()
                    setInstallBusy(false)
                }
            } finally {
                tmpFile.delete()
            }
        }.start()
    }

    private fun openDetailPage(hap: InstalledHap) {
        val intent = Intent(this, HapDetailActivity::class.java).apply {
            putExtra("BUNDLE_NAME", hap.bundleName)
            putExtra("MODULE_NAME", hap.moduleName)
            putExtra("ABILITY_NAME", hap.mainAbility)
        }
        startActivity(intent)
    }

    private fun launchHap(hap: InstalledHap) {
        if (ProcessSlotManager.launchHap(this, hap.bundleName, hap.moduleName, hap.mainAbility) < 0) {
            MaterialAlertDialogBuilder(this)
                .setTitle(getString(R.string.dialog_no_slots_title))
                .setMessage(getString(R.string.dialog_no_slots_msg, ProcessSlotManager.MAX_SLOTS))
                .setPositiveButton(android.R.string.ok, null)
                .show()
        }
    }

    private fun showItemMenu(anchor: View, hap: InstalledHap) {
        val popup = PopupMenu(this, anchor)
        popup.menu.add(0, MENU_APP_INFO, 0, getString(R.string.btn_app_info))
        popup.menu.add(0, MENU_ADD_TO_HOME, 1, getString(R.string.btn_add_to_home))
        popup.menu.add(0, MENU_UNINSTALL, 2, getString(R.string.btn_uninstall))
        popup.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                MENU_APP_INFO -> openDetailPage(hap)
                MENU_ADD_TO_HOME -> pinShortcut(hap)
                MENU_UNINSTALL -> confirmUninstall(hap)
            }
            true
        }
        popup.show()
    }

    private fun confirmUninstall(hap: InstalledHap) {
        MaterialAlertDialogBuilder(this)
            .setTitle(getString(R.string.dialog_uninstall_title))
            .setMessage(getString(R.string.dialog_uninstall_msg, hap.bundleName, hap.moduleName))
            .setPositiveButton(getString(R.string.btn_uninstall)) { _, _ ->
                installer.uninstall(hap.bundleName)
                refreshHapList()
                Toast.makeText(this, getString(R.string.toast_uninstalled_fmt, hap.bundleName), Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun pinShortcut(hap: InstalledHap) {
        val label = HapBundleLoader.resolveLabel(hap.contentDir, hap.moduleConfig)
        val shortcutId = "${hap.bundleName}.${hap.moduleName}.${hap.mainAbility}"

        Thread {
            val icon = loadHapIconBitmap(hap)
            runOnUiThread {
                val intent = Intent(this, HoaShortcutActivity::class.java).apply {
                    putExtra("BUNDLE_NAME", hap.bundleName)
                    putExtra("MODULE_NAME", hap.moduleName)
                    putExtra("ABILITY_NAME", hap.mainAbility)
                    action = Intent.ACTION_VIEW
                }

                val builder = ShortcutInfo.Builder(this, shortcutId)
                    .setShortLabel(label)
                    .setLongLabel(label)
                    .setIntent(intent)
                if (icon != null) {
                    builder.setIcon(Icon.createWithBitmap(icon))
                }
                val shortcut = builder.build()

                val manager = getSystemService(ShortcutManager::class.java)
                if (manager != null && manager.isRequestPinShortcutSupported) {
                    // requestPinShortcut requires the shortcut to be a dynamic
                    // shortcut first.  Once called, the system serialises the
                    // shortcut data into the pin-confirmation dialog — it won't
                    // re-query the dynamic list, so we can remove it immediately
                    // to keep the long-press menu clean.
                    manager.addDynamicShortcuts(listOf(shortcut))
                    manager.requestPinShortcut(shortcut, null)
                    manager.removeDynamicShortcuts(listOf(shortcutId))
                    Toast.makeText(
                        this, getString(R.string.toast_shortcut_pinned_fmt, label), Toast.LENGTH_SHORT
                    ).show()
                } else {
                    Toast.makeText(
                        this, getString(R.string.toast_shortcut_pin_failed), Toast.LENGTH_SHORT
                    ).show()
                }
            }
        }.start()
    }

    // Loads the HAP icon bitmap for the shortcut.
    private fun loadHapIconBitmap(hap: InstalledHap): Bitmap? {
        return HapBundleLoader.loadHapIcon(hap.contentDir, hap.moduleConfig)
    }

    private class CachedIcon(val bitmap: Bitmap?)

    private inner class HapViewHolder(view: View) : RecyclerView.ViewHolder(view) {
        val iconView: ImageView = view.findViewById(R.id.hap_icon)
        val bundleNameView: TextView = view.findViewById(R.id.hap_bundle_name)
        val moduleInfoView: TextView = view.findViewById(R.id.hap_module_info)
        val abilityInfoView: TextView = view.findViewById(R.id.hap_ability_info)
        val runningBadgeView: TextView = view.findViewById(R.id.hap_running_badge)
        val moreButton: ImageButton = view.findViewById(R.id.hap_more_button)
        var boundKey: String? = null
    }

    private inner class HapListAdapter : RecyclerView.Adapter<HapViewHolder>() {
        private val iconCache = ConcurrentHashMap<String, CachedIcon>()
        private val labelCache = ConcurrentHashMap<String, String>()

        override fun getItemCount(): Int = installedHaps.size

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): HapViewHolder {
            val view = LayoutInflater.from(parent.context).inflate(R.layout.item_hap, parent, false)
            return HapViewHolder(view)
        }

        override fun onBindViewHolder(holder: HapViewHolder, position: Int) {
            val hap = installedHaps[position]
            val cacheKey = "${hap.bundleName}.${hap.moduleName}"
            holder.boundKey = cacheKey

            val displayLabel = labelCache.getOrPut(cacheKey) {
                HapBundleLoader.resolveLabel(hap.contentDir, hap.moduleConfig)
            }
            holder.bundleNameView.text = displayLabel
            holder.moduleInfoView.text =
                "${hap.moduleName} | ${hap.moduleConfig.type} | v${hap.moduleConfig.versionName}"
            holder.abilityInfoView.text = if (hap.mainAbility.isNotBlank()) {
                getString(R.string.label_ability_fmt, hap.mainAbility)
            } else {
                getString(R.string.label_no_ability)
            }

            val activeSlot = activeSlotsByModule[cacheKey] ?: activeSlotsByBundle[hap.bundleName]
            if (activeSlot != null) {
                holder.runningBadgeView.visibility = View.VISIBLE
                holder.runningBadgeView.text = getString(R.string.badge_running_slot_fmt, activeSlot)
            } else {
                holder.runningBadgeView.visibility = View.GONE
            }

            holder.itemView.setOnClickListener { launchHap(hap) }
            holder.itemView.setOnLongClickListener { view ->
                showItemMenu(view, hap)
                true
            }
            holder.moreButton.setOnClickListener { anchor ->
                showItemMenu(anchor, hap)
            }

            val cached = iconCache[cacheKey]
            if (cached != null) {
                bindIcon(holder.iconView, cached.bitmap)
            } else {
                bindIcon(holder.iconView, null)
                iconExecutor.execute {
                    val bitmap = HapBundleLoader.loadHapIcon(hap.contentDir, hap.moduleConfig)
                    iconCache[cacheKey] = CachedIcon(bitmap)
                    runOnUiThread {
                        if (holder.boundKey == cacheKey && bitmap != null) {
                            bindIcon(holder.iconView, bitmap)
                        }
                    }
                }
            }
        }

        private fun bindIcon(iconView: ImageView, bitmap: Bitmap?) {
            if (bitmap != null) {
                iconView.scaleType = ImageView.ScaleType.CENTER_CROP
                iconView.imageTintList = null
                iconView.setImageBitmap(bitmap)
            } else {
                iconView.scaleType = ImageView.ScaleType.CENTER_INSIDE
                iconView.imageTintList = ColorStateList.valueOf(
                    ContextCompat.getColor(this@MainActivity, R.color.hoa_on_surface_variant)
                )
                iconView.setImageResource(R.drawable.ic_apps)
            }
        }
    }

    companion object {
        private const val TAG = "HOA.Main"
        private const val REQUEST_PICK_HAP = 1001
        private const val MENU_APP_INFO = 1
        private const val MENU_ADD_TO_HOME = 2
        private const val MENU_UNINSTALL = 3
        private val iconExecutor = Executors.newFixedThreadPool(2) { r ->
            Thread(r, "hoa-icon-loader").apply { isDaemon = true }
        }
        private val listExecutor = Executors.newSingleThreadExecutor { r ->
            Thread(r, "hoa-hap-list").apply { isDaemon = true }
        }
    }
}
