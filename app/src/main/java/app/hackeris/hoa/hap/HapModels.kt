package app.hackeris.hoa.hap

import java.util.Locale

data class HapBundle(
    val hapFile: String,
    val moduleConfig: ModuleConfig,
    val packInfo: PackInfo?
)

data class ModuleConfig(
    val bundleName: String,
    val label: String,
    val vendor: String,
    val versionCode: Int,
    val versionName: String,
    val apiVersion: Int,
    val compileSdkVersion: String,
    val targetApiVersion: Int,
    val minApiVersion: Int,
    val virtualMachine: String,
    val name: String,
    val type: String,
    val mainElement: String,
    val deviceTypes: List<String>,
    val pages: List<String>,
    val abilities: List<AbilityConfig>,
    val requestPermissions: List<String>,
    val rawJson: String,
    val iconId: Int = 0,
    val labelId: Int = 0,
    val icon: String = "",
    val bundleType: String = "app",
    val apiReleaseType: String = "",
    val packageName: String = "",
    val deliveryWithInstall: Boolean = true,
    val installationFree: Boolean = false,
    val extensionAbilities: List<ExtensionAbilityConfig> = emptyList(),
    val dependencies: List<ModuleDependency> = emptyList(),
    val modelType: String = "stage"
) {
    val isSharedLibrary: Boolean
        get() = type.equals("shared", ignoreCase = true) ||
            bundleType.equals("shared", ignoreCase = true)

    val isEntryModule: Boolean
        get() = type.equals("entry", ignoreCase = true)

    val isFaModel: Boolean
        get() = modelType.equals("fa", ignoreCase = true)

    /**
     * Resolves the launchable main ability name:
     * 1. Explicit mainElement (Stage) / mainAbility (FA)
     * 2. First ability carrying a launcher home skill
     * 3. First page ability
     * 4. First declared ability
     */
    fun resolveMainAbilityName(): String {
        if (mainElement.isNotBlank()) return mainElement
        abilities.firstOrNull { it.isLauncher }?.let { return it.name }
        abilities.firstOrNull { it.type.equals("page", ignoreCase = true) }?.let { return it.name }
        return abilities.firstOrNull()?.name ?: ""
    }
}

data class AbilityConfig(
    val name: String,
    val srcEntry: String,
    val type: String,
    val launchType: String,
    val exported: Boolean,
    val label: String,
    val icon: String,
    val skills: List<SkillConfig>,
    val iconId: Int = 0,
    val labelId: Int = 0,
    val description: String = "",
    val startWindowIcon: String = "",
    val startWindowIconId: Int = 0,
    val visible: Boolean = exported
) {
    val isLauncher: Boolean
        get() = skills.any { skill ->
            val hasHomeAction = skill.actions.any { action ->
                action == "action.system.home" || action == "ohos.want.action.home"
            }
            val hasHomeEntity = skill.entities.isEmpty() ||
                skill.entities.any { it == "entity.system.home" }
            hasHomeAction && hasHomeEntity
        }
}

data class ExtensionAbilityConfig(
    val name: String,
    val srcEntry: String = "",
    val type: String = "",
    val exported: Boolean = false,
    val label: String = "",
    val labelId: Int = 0,
    val icon: String = "",
    val iconId: Int = 0,
    val skills: List<SkillConfig> = emptyList()
)

data class ModuleDependency(
    val bundleName: String = "",
    val moduleName: String,
    val versionCode: Int = 0
)

data class SkillConfig(
    val entities: List<String>,
    val actions: List<String>
)

data class PackModuleInfo(
    val name: String,
    val type: String = "",
    val deviceTypes: List<String> = emptyList(),
    val packageName: String = "",
    val deliveryWithInstall: Boolean = true,
    val installationFree: Boolean = false
)

data class PackPackageInfo(
    val name: String,
    val moduleType: String = "",
    val deviceType: List<String> = emptyList(),
    val deliveryWithInstall: Boolean = true
)

data class PackInfo(
    val bundleName: String,
    val versionCode: Int,
    val versionName: String,
    val bundleType: String = "app",
    val modules: List<PackModuleInfo> = emptyList(),
    val packages: List<PackPackageInfo> = emptyList()
)

data class AppPackageEntry(
    val entryName: String,
    val isHsp: Boolean,
    val moduleConfig: ModuleConfig? = null,
    val compressedSize: Long = -1L,
    val uncompressedSize: Long = -1L
)

data class AppPackageInfo(
    val appFile: String,
    val packInfo: PackInfo?,
    val entries: List<AppPackageEntry>
)

data class LayeredIconDescriptor(
    val backgroundRef: String,
    val foregroundRef: String,
    val backgroundPath: String? = null,
    val foregroundPath: String? = null
)

data class ResolvedIconInfo(
    val iconPath: String,
    val extension: String,
    val layered: LayeredIconDescriptor? = null
)

data class ResourceQueryConfig(
    val language: String = Locale.getDefault().language.lowercase(Locale.ROOT),
    val region: String = Locale.getDefault().country.uppercase(Locale.ROOT),
    val preferredDensity: Int = 480,
    val darkMode: Boolean = false
) {
    val cacheKey: String
        get() = "${language}_${region}_${preferredDensity}_${if (darkMode) "dark" else "light"}"
}

class HapParseException(message: String, cause: Throwable? = null) : Exception(message, cause)
