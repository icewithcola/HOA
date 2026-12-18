package app.hackeris.hoa.debug

/**
 * Shared wire-protocol constants for the HOA Debug Control channel.
 *
 * Requests to a HAP process (`:hap0`..`:hap9`) are forwarded to the per-process agent hosted by
 * `HoaAbilityActivity` over a Linux abstract-namespace Unix socket named
 * [agentSocketName] (`\0hoa_debug_slot<N>`), so the main process never has to
 * duplicate ArkUI/UI-thread logic.
 */

fun agentSocketName(slot: Int): String = "hoa_debug_slot$slot"

/** Maximum bytes read from a single agent socket response line (tree dumps can be large). */
const val AGENT_MAX_RESPONSE_BYTES = 16 * 1024 * 1024
