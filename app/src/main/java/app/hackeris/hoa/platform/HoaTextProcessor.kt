package app.hackeris.hoa.platform

import org.json.JSONArray
import org.json.JSONObject
import java.text.BreakIterator
import java.util.Locale
import java.util.regex.Pattern

/**
 * Real word segmentation (ICU BreakIterator) and entity extraction for @hms:ai.nlp.textProcessing.
 */
object HoaTextProcessor {

    private val URL_PATTERN = Pattern.compile("https?://[\\w\\-._~:/?#\\[\\]@!$&'()*+,;=%]+")
    private val EMAIL_PATTERN = Pattern.compile("[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\\.[A-Za-z]{2,}")
    private val PHONE_PATTERN = Pattern.compile("(?<!\\d)(?:\\+?86[-\\s]?)?1[3-9]\\d{9}(?!\\d)")
    private val TIME_PATTERN = Pattern.compile(
        "\\d{4}[-/年]\\d{1,2}(?:[-/月]\\d{1,2}日?)?|\\b\\d{1,2}:\\d{2}(?::\\d{2})?\\b"
    )
    private val QUOTED_NAME_PATTERN = Pattern.compile("[《「『\"“]([^》」』\"”]{1,64})[》」』\"”]")
    private val LATIN_NAME_PATTERN = Pattern.compile("\\b[A-Z][a-zA-Z0-9'&-]{1,}(?:\\s+[A-Z][a-zA-Z0-9'&-]{1,}){0,3}\\b")

    fun handle(method: String, args: JSONArray): Any {
        val text = args.optString(0, "")
        return when (method) {
            "getWordSegment" -> getWordSegment(text)
            "getEntity" -> {
                val config = args.optJSONObject(1)
                getEntity(text, config)
            }
            else -> throw HoaPlatformException(401, "Unsupported textProcessing method: $method")
        }
    }

    fun getWordSegment(text: String): JSONArray {
        val out = JSONArray()
        if (text.isEmpty()) return out

        val iter = BreakIterator.getWordInstance(Locale.CHINA)
        iter.setText(text)
        var start = iter.first()
        var end = iter.next()
        while (end != BreakIterator.DONE) {
            val token = text.substring(start, end)
            if (token.isNotBlank()) {
                val tag = classifyWordTag(token)
                out.put(JSONObject().apply {
                    put("word", token)
                    put("wordTag", tag)
                })
            }
            start = end
            end = iter.next()
        }
        return out
    }

    fun getEntity(text: String, config: JSONObject?): JSONArray {
        val out = JSONArray()
        if (text.isEmpty()) return out

        val wanted = HashSet<String>()
        val typesArr = config?.optJSONArray("entityTypes")
        if (typesArr != null && typesArr.length() > 0) {
            for (i in 0 until typesArr.length()) {
                val t = typesArr.optString(i, "")
                if (t.isNotEmpty()) wanted.add(t)
            }
        }
        fun wants(type: String): Boolean = wanted.isEmpty() || wanted.contains(type)

        val seen = HashSet<String>()
        fun addEntity(entityText: String, type: String, offset: Int) {
            val clean = entityText.trim()
            if (clean.isEmpty()) return
            val key = "$type:$offset:$clean"
            if (seen.add(key)) {
                out.put(JSONObject().apply {
                    put("text", clean)
                    put("type", type)
                    put("charOffset", offset)
                })
            }
        }

        if (wants("url")) {
            val m = URL_PATTERN.matcher(text)
            while (m.find()) addEntity(m.group(), "url", m.start())
        }
        if (wants("email")) {
            val m = EMAIL_PATTERN.matcher(text)
            while (m.find()) addEntity(m.group(), "email", m.start())
        }
        if (wants("phoneNo")) {
            val m = PHONE_PATTERN.matcher(text)
            while (m.find()) addEntity(m.group(), "phoneNo", m.start())
        }
        if (wants("time")) {
            val m = TIME_PATTERN.matcher(text)
            while (m.find()) addEntity(m.group(), "time", m.start())
        }
        if (wants("name")) {
            val qm = QUOTED_NAME_PATTERN.matcher(text)
            while (qm.find()) {
                val inner = qm.group(1) ?: continue
                addEntity(inner, "name", qm.start(1))
            }
            val lm = LATIN_NAME_PATTERN.matcher(text)
            while (lm.find()) {
                addEntity(lm.group(), "name", lm.start())
            }
            val iter = BreakIterator.getWordInstance(Locale.CHINA)
            iter.setText(text)
            var start = iter.first()
            var end = iter.next()
            while (end != BreakIterator.DONE) {
                val tok = text.substring(start, end)
                if (tok.length >= 2 && tok.any { isCjk(it) }) {
                    addEntity(tok, "name", start)
                }
                start = end
                end = iter.next()
            }
        }
        return out
    }

    private fun classifyWordTag(token: String): String {
        val first = token.codePointAt(0)
        if (token.all { it.isDigit() || it == '.' }) return "m"
        if (token.all { Character.isLetter(it) && it.code < 128 }) return "eng"
        if (token.all { !Character.isLetterOrDigit(it) }) return "w"
        if (Character.isIdeographic(first)) return "n"
        return "n"
    }

    private fun isCjk(ch: Char): Boolean {
        val block = Character.UnicodeBlock.of(ch)
        return block == Character.UnicodeBlock.CJK_UNIFIED_IDEOGRAPHS ||
            block == Character.UnicodeBlock.CJK_UNIFIED_IDEOGRAPHS_EXTENSION_A ||
            block == Character.UnicodeBlock.CJK_COMPATIBILITY_IDEOGRAPHS
    }
}
