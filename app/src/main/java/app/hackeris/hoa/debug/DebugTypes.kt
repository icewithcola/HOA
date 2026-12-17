package app.hackeris.hoa.debug

/**
 * Shared wire-protocol constants for the HOA Debug Control channel.
 *
 * The main process hosts [DebugControlService] / [DebugControlServer] on TCP
 * port [DEFAULT_DEBUG_PORT] (8714).  Requests that need data from a running HAP
 * process (`:hap0`..`:hap9`) are forwarded to the per-process agent hosted by
 * `HoaAbilityActivity` over a Linux abstract-namespace Unix socket named
 * [agentSocketName] (`\0hoa_debug_slot<N>`), so the main process never has to
 * duplicate ArkUI/UI-thread logic.
 */
const val DEFAULT_DEBUG_PORT = 8714

fun agentSocketName(slot: Int): String = "hoa_debug_slot$slot"

/** Maximum bytes read from a single agent socket response line (tree dumps can be large). */
const val AGENT_MAX_RESPONSE_BYTES = 16 * 1024 * 1024

/** Maximum bytes read from a single HTTP body in the debug control server. */
const val DEBUG_MAX_HTTP_BODY_BYTES = 1024 * 1024

/** Maximum length of a newline-delimited command line. */
const val DEBUG_MAX_LINE_BYTES = 256 * 1024
