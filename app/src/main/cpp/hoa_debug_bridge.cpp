/*
 * hoa_debug_bridge.cpp -- JNI bridge that dumps the live ArkUI component tree
 * of the current HAP page for HOA's Debug Control service.
 *
 * The ArkUI-X Android runtime links the full ArkUI C API (GetArkUIAnyFullNodeAPI)
 * into libarkui_android.so.  We resolve that entry point with
 * dlopen("libarkui_android.so", RTLD_NOLOAD) and walk the FrameNode tree exposed
 * by ArkUIFrameNodeModifier (getPageRootNode / getChildrenCount / getChild /
 * getInspectorInfo ...).  Using the modifier table keeps this bridge compatible
 * with the existing prebuilt libarkui_android.so without rebuilding ArkUI-X and
 * without requiring additional exported symbols.
 *
 * All tree traversal must run on the ArkUI UI thread (the HAP Activity main
 * thread); HoaDebugAgent marshals calls there before invoking JNI.
 */

#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <set>
#include <unordered_set>
#include <vector>

#include "core/interfaces/arkoala/arkoala_api.h"

#define LOG_TAG "HOA.DebugBridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

namespace {

using GetAnyApiFn = ArkUIAnyAPI* (*)(int);

constexpr int kDefaultMaxDepth = 64;
constexpr size_t kNodeCap = 6000;

struct ApiHandle {
    ArkUIFullNodeAPI* full = nullptr;
    const ArkUIFrameNodeModifier* frame = nullptr;
    const ArkUIBasicAPI* basic = nullptr;
    const ArkUINavigation* navigation = nullptr;
};

ApiHandle resolveApi()
{
    ApiHandle out;
    void* handle = dlopen("libarkui_android.so", RTLD_NOW | RTLD_NOLOAD);
    if (handle == nullptr) {
        handle = dlopen("libarkui_android.so", RTLD_NOW | RTLD_LOCAL);
    }
    GetAnyApiFn getApi = nullptr;
    if (handle != nullptr) {
        getApi = reinterpret_cast<GetAnyApiFn>(dlsym(handle, "GetArkUIAnyFullNodeAPI"));
    }
    if (getApi == nullptr) {
        getApi = reinterpret_cast<GetAnyApiFn>(dlsym(RTLD_DEFAULT, "GetArkUIAnyFullNodeAPI"));
    }
    if (getApi == nullptr) {
        LOGW("GetArkUIAnyFullNodeAPI not resolvable");
        return out;
    }
    auto* any = getApi(ARKUI_NODE_API_VERSION);
    if (any == nullptr) {
        LOGW("GetArkUIAnyFullNodeAPI(%d) returned null", ARKUI_NODE_API_VERSION);
        return out;
    }
    auto* full = reinterpret_cast<ArkUIFullNodeAPI*>(any);
    if (full->version != ARKUI_NODE_API_VERSION) {
        LOGW("ArkUI API version mismatch: %d vs %d", full->version, ARKUI_NODE_API_VERSION);
        return out;
    }
    const ArkUINodeModifiers* mods = full->getNodeModifiers();
    if (mods == nullptr) {
        return out;
    }
    const ArkUIFrameNodeModifier* frame = mods->getFrameNodeModifier();
    if (frame == nullptr) {
        return out;
    }
    out.full = full;
    out.frame = frame;
    out.basic = full->getBasicAPI ? full->getBasicAPI() : nullptr;
    out.navigation = full->getNavigation ? full->getNavigation() : nullptr;
    return out;
}

std::string jsonEscape(const char* s, size_t len)
{
    std::string out;
    out.reserve(len + 8);
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string jsonEscape(const std::string& s)
{
    return jsonEscape(s.data(), s.size());
}

/* ---------- minimal JSON scanner (for extracting inspector attrs) ---------- */

size_t skipWs(const char* s, size_t n, size_t i)
{
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) {
        ++i;
    }
    return i;
}

size_t skipString(const char* s, size_t n, size_t i)
{
    if (i >= n || s[i] != '"') {
        return i;
    }
    ++i;
    while (i < n) {
        if (s[i] == '\\') {
            i += 2;
            continue;
        }
        if (s[i] == '"') {
            return i + 1;
        }
        ++i;
    }
    return n;
}

size_t valueEnd(const char* s, size_t n, size_t i)
{
    i = skipWs(s, n, i);
    if (i >= n) {
        return n;
    }
    char c = s[i];
    if (c == '"') {
        return skipString(s, n, i);
    }
    if (c == '{' || c == '[') {
        int depth = 0;
        while (i < n) {
            char ch = s[i];
            if (ch == '"') {
                i = skipString(s, n, i);
                continue;
            }
            if (ch == '{' || ch == '[') {
                ++depth;
            } else if (ch == '}' || ch == ']') {
                --depth;
                if (depth == 0) {
                    return i + 1;
                }
            }
            ++i;
        }
        return n;
    }
    while (i < n && s[i] != ',' && s[i] != '}' && s[i] != ']' &&
           s[i] != ' ' && s[i] != '\n' && s[i] != '\r' && s[i] != '\t') {
        ++i;
    }
    return i;
}

bool findMember(const char* s, size_t n, size_t b, size_t e, const char* key,
    size_t& vb, size_t& ve)
{
    if (b >= e) {
        return false;
    }
    size_t i = (s[b] == '{') ? b + 1 : b;
    const size_t klen = strlen(key);
    while (i < e) {
        i = skipWs(s, n, i);
        if (i >= e || s[i] == '}' || s[i] == ']') {
            break;
        }
        if (s[i] == ',') {
            ++i;
            continue;
        }
        if (s[i] != '"') {
            ++i;
            continue;
        }
        size_t ks = i;
        size_t ke = skipString(s, n, i);
        size_t j = skipWs(s, n, ke);
        if (j >= e || s[j] != ':') {
            i = ke;
            continue;
        }
        j = skipWs(s, n, j + 1);
        size_t vEnd = valueEnd(s, n, j);
        if (ke - ks >= 2 && (ke - ks - 2) == klen &&
            memcmp(s + ks + 1, key, klen) == 0) {
            vb = j;
            ve = vEnd;
            return true;
        }
        i = (vEnd > i) ? vEnd : ke;
    }
    return false;
}

void appendUtf8(std::string& out, uint32_t cp)
{
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

int hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string jsonUnescape(const char* s, size_t len)
{
    std::string out;
    out.reserve(len);
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c != '\\' || i + 1 >= len) {
            out.push_back(c);
            ++i;
            continue;
        }
        char esc = s[i + 1];
        i += 2;
        switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (i + 4 > len) {
                    break;
                }
                uint32_t cp = 0;
                bool ok = true;
                for (int k = 0; k < 4; ++k) {
                    int h = hexVal(s[i + k]);
                    if (h < 0) {
                        ok = false;
                        break;
                    }
                    cp = (cp << 4) | static_cast<uint32_t>(h);
                }
                if (!ok) {
                    break;
                }
                i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= len && s[i] == '\\' && s[i + 1] == 'u') {
                    uint32_t lo = 0;
                    bool loOk = true;
                    for (int k = 0; k < 4; ++k) {
                        int h = hexVal(s[i + 2 + k]);
                        if (h < 0) {
                            loOk = false;
                            break;
                        }
                        lo = (lo << 4) | static_cast<uint32_t>(h);
                    }
                    if (loOk && lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                out.push_back(esc);
                break;
        }
    }
    return out;
}

bool readJsonString(const char* s, size_t n, size_t vb, size_t ve, std::string& out)
{
    if (vb >= ve || s[vb] != '"') {
        return false;
    }
    size_t end = skipString(s, n, vb);
    if (end <= vb + 1) {
        return false;
    }
    out = jsonUnescape(s + vb + 1, end - vb - 2);
    return true;
}

/*
 * Read a scalar member of a JSON object as a normalized token: quoted strings
 * are unescaped, booleans/numbers keep their literal text (`true`/`false`/...).
 * The inspector mixes bool attrs (enabled/focusable/focused) with stringified
 * booleans (`isOn":"false"`), so both forms must compare equal to "true"/"false".
 */
bool readJsonScalarRaw(const char* s, size_t n, size_t vb, size_t ve, std::string& out)
{
    if (vb >= ve) {
        return false;
    }
    if (s[vb] == '"') {
        return readJsonString(s, n, vb, ve, out);
    }
    out.assign(s + vb, ve - vb);
    return true;
}

/* Locate the "$attrs" object inside an inspector node JSON. */
bool findAttrsRange(const char* json, size_t n, size_t& vb, size_t& ve)
{
    size_t ib = 0;
    size_t ie = n;
    size_t pos = skipWs(json, n, 0);
    if (pos < n && json[pos] == '{') {
        ib = pos;
        ie = valueEnd(json, n, pos);
    }
    return findMember(json, n, ib, ie, "$attrs", vb, ve);
}

bool extractAttrString(const char* json, size_t n, size_t ab, size_t ae, const char* key, std::string& out)
{
    size_t vb = 0, ve = 0;
    if (!findMember(json, n, ab, ae, key, vb, ve)) {
        return false;
    }
    if (readJsonString(json, n, vb, ve, out)) {
        return true;
    }
    return false;
}

bool extractAttrScalar(const char* json, size_t n, size_t ab, size_t ae, const char* key, std::string& out)
{
    size_t vb = 0, ve = 0;
    if (!findMember(json, n, ab, ae, key, vb, ve)) {
        return false;
    }
    return readJsonScalarRaw(json, n, vb, ve, out);
}

/* ----------------------------- tree walker ----------------------------- */

struct DumpContext {
    const ArkUIFrameNodeModifier* frame = nullptr;
    const ArkUIBasicAPI* basic = nullptr;
    const ArkUINavigation* navigation = nullptr;
    ArkUI_Int32 instanceId = -1;
    int maxDepth = kDefaultMaxDepth;
    bool includeInvisible = false;
    bool includeAttrs = false;
    bool fast = false;
    size_t nodeCap = kNodeCap;
    size_t nodeCount = 0;
    bool truncated = false;
    std::unordered_set<ArkUINodeHandle> visited;
    std::string out;
    std::string pageUrl;
};

void appendNode(DumpContext& ctx, ArkUINodeHandle node, int depth);

/*
 * Enumerate the direct frame children of `node`.
 *
 * With includeInvisible=false (the default) invisible and detached nodes are
 * skipped: `isVisible()` already folds parent visibility in (see
 * ArkUIFrameNodeModifier::isVisible), so dropping an invisible node also drops
 * its invisible subtree and never hides a visible descendant.
 * With includeInvisible=true every child is emitted, and appendNode() writes
 * the explicit `visible:false` / `detached:true` flags for the exceptional
 * nodes.
 */
void appendChildren(DumpContext& ctx, ArkUINodeHandle node, int depth)
{
    if (depth >= ctx.maxDepth) {
        return;
    }
    const ArkUIFrameNodeModifier* fm = ctx.frame;
    const ArkUI_Uint32 count = fm->getChildrenCount(node, 1 /* ONLY_EXPANDED */);
    if (count == 0) {
        return;
    }
    ctx.out.push_back('[');
    bool first = true;
    for (ArkUI_Uint32 i = 0; i < count; ++i) {
        if (ctx.nodeCount >= ctx.nodeCap) {
            ctx.truncated = true;
            break;
        }
        ArkUINodeHandle child = fm->getChild(node, static_cast<ArkUI_Int32>(i), 0 /* NOT_EXPAND */);
        if (child == nullptr) {
            continue;
        }
        if (!ctx.includeInvisible) {
            if (fm->isVisible(child) == 0 || fm->isAttached(child) == 0) {
                continue;
            }
        }
        if (!ctx.visited.insert(child).second) {
            continue;
        }
        if (!first) {
            ctx.out.push_back(',');
        }
        first = false;
        appendNode(ctx, child, depth + 1);
    }
    ctx.out.push_back(']');
}

void appendNode(DumpContext& ctx, ArkUINodeHandle node, int depth)
{
    const ArkUIFrameNodeModifier* fm = ctx.frame;
    ++ctx.nodeCount;

    std::string type;
    if (ArkUI_CharPtr t = fm->getNodeType(node)) {
        type = t;
    }
    std::string inspectorId;
    if (ArkUI_CharPtr id = fm->getInspectorId(node)) {
        inspectorId = id;
    }
    const ArkUI_Int32 uid = fm->getIdByNodePtr(node);
    const bool visible = fm->isVisible(node) != 0;
    const bool attached = fm->isAttached(node) != 0;

    ArkUI_Int32 size[2] = { 0, 0 };
    fm->getLayoutSize(node, &size);
    ArkUI_Float32 pos[2] = { 0.0f, 0.0f };
    fm->getPositionToWindowWithTransform(node, &pos, false /* px */);

    EventBindingInfo bind = fm->getInteractionEventBindingInfo(node, 0 /* ON_CLICK */);
    const bool clickable = bind.baseEventRegistered || bind.nodeEventRegistered ||
                           bind.nativeEventRegistered || bind.builtInEventRegistered;

    std::string text;
    std::string enabled;
    std::string checked;
    std::string scrollable;
    std::string focused;
    std::string focusable;
    std::string placeholder;
    std::string attrsRaw;
    bool hasAttrs = false;

    if (!ctx.fast) {
        if (ArkUI_CharPtr info = fm->getInspectorInfo(node)) {
            const char* j = info;
            const size_t n = strlen(j);
            size_t ab = 0, ae = 0;
            if (findAttrsRange(j, n, ab, ae)) {
                hasAttrs = true;
                if (ctx.includeAttrs) {
                    attrsRaw.assign(j + ab, ae - ab);
                }
                static const char* const kTextKeys[] = {
                    "content", "text", "label", "placeholder", "accessibilityText",
                    "accessibilityDescription"
                };
                for (const char* key : kTextKeys) {
                    std::string v;
                    if (extractAttrString(j, n, ab, ae, key, v) && !v.empty()) {
                        text = v;
                        break;
                    }
                }
                extractAttrScalar(j, n, ab, ae, "enabled", enabled);
                extractAttrScalar(j, n, ab, ae, "focusable", focusable);
                extractAttrScalar(j, n, ab, ae, "focused", focused);
                extractAttrScalar(j, n, ab, ae, "scrollable", scrollable);
                if (!extractAttrScalar(j, n, ab, ae, "isOn", checked)) {
                    extractAttrScalar(j, n, ab, ae, "checked", checked);
                }
                extractAttrString(j, n, ab, ae, "placeholder", placeholder);
            }
        }
    }

    auto& o = ctx.out;
    o += "{\"type\":\"";
    o += jsonEscape(type);
    o += "\",\"uid\":";
    o += std::to_string(uid);
    if (!inspectorId.empty()) {
        o += ",\"id\":\"";
        o += jsonEscape(inspectorId);
        o += "\"";
    }
    char rectBuf[128];
    snprintf(rectBuf, sizeof(rectBuf), ",\"rect\":[%.0f,%.0f,%.0f,%.0f]",
        static_cast<double>(pos[0]), static_cast<double>(pos[1]),
        static_cast<double>(size[0]), static_cast<double>(size[1]));
    o += rectBuf;
    if (visible) {
        o += ",\"visible\":true";
    } else if (ctx.includeInvisible) {
        o += ",\"visible\":false";
    }
    if (!attached) {
        o += ",\"detached\":true";
    }
    if (clickable) {
        o += ",\"clickable\":true";
    }
    if (!text.empty()) {
        o += ",\"text\":\"";
        o += jsonEscape(text);
        o += "\"";
    }
    if (enabled == "false") {
        o += ",\"enabled\":false";
    } else if (enabled == "true") {
        o += ",\"enabled\":true";
    }
    if (focusable == "true") {
        o += ",\"focusable\":true";
    }
    if (focused == "true") {
        o += ",\"focused\":true";
    }
    if (scrollable == "true" ||
        (scrollable.rfind("ScrollDirection.", 0) == 0 && scrollable != "ScrollDirection.None")) {
        o += ",\"scrollable\":true";
    }
    if (checked == "true") {
        o += ",\"checked\":true";
    } else if (checked == "false") {
        o += ",\"checked\":false";
    }
    if (!placeholder.empty() && placeholder != text) {
        o += ",\"placeholder\":\"";
        o += jsonEscape(placeholder);
        o += "\"";
    }
    if (hasAttrs && ctx.includeAttrs) {
        o += ",\"attrs\":";
        o += attrsRaw;
    }

    bool hasChildren = depth < ctx.maxDepth;
    if (hasChildren) {
        size_t before = o.size();
        size_t childrenStart = o.size();
        appendChildren(ctx, node, depth);
        /* appendChildren() writes "[]" for an empty child list; only emit the
         * "children" key when it actually wrote a non-empty array.  Checking
         * "o.size() == childrenStart + 2" assumed it always wrote "[]", which
         * it does not when count==0 -> produced malformed `"children":}`. */
        if (o.size() > childrenStart + 2) {
            o.insert(childrenStart, ",\"children\":");
        } else {
            o.resize(before);
        }
    }
    o.push_back('}');
}

/*
 * Resolve the page root through ArkUIFrameNodeModifier only (no direct ACE C++
 * symbol references, so this bridge needs neither libarkui_android link-time
 * dependencies nor ArkUI internal headers beyond arkoala_api.h).
 *
 * `getPageRootNode(instanceId)` wraps its body in ContainerScope(instanceId) and
 * PipelineContext::GetCurrentContextSafely(); passing -1 lets ACE fall back to
 * SafelyId() (singleton/recent-active container), which resolves the only
 * container present in each `:hapN` process.
 */
struct ScopedWalk {
    DumpContext* ctx = nullptr;
    ArkUINodeHandle root = nullptr;
};

void scopedWalkCallback(void* userData)
{
    auto* walk = static_cast<ScopedWalk*>(userData);
    appendNode(*walk->ctx, walk->root, 0);
}

ArkUI_Int32 dumpWithInstance(DumpContext& ctx, int32_t instanceId)
{
    const ArkUIFrameNodeModifier* fm = ctx.frame;
    ArkUINodeHandle root = fm->getPageRootNode(static_cast<ArkUI_Int32>(instanceId));
    if (root == nullptr) {
        return -1;
    }
    ArkUI_Int32 resolved = instanceId;
    if (ctx.basic != nullptr && ctx.basic->getContextByNode != nullptr) {
        ArkUI_Int32 fromNode = ctx.basic->getContextByNode(root);
        if (fromNode >= 0) {
            resolved = fromNode;
        }
    }
    if (ctx.pageUrl.empty() && ctx.navigation != nullptr) {
        char nameBuf[512] = { 0 };
        ArkUI_Int32 nameLen = 0;
        if (ctx.navigation->getRouterPageName != nullptr &&
            ctx.navigation->getRouterPageName(root, nameBuf, sizeof(nameBuf), &nameLen) == 0 &&
            nameLen > 0) {
            ctx.pageUrl.assign(nameBuf, static_cast<size_t>(nameLen));
        }
        if (ctx.pageUrl.empty() && ctx.navigation->getRouterPagePath != nullptr) {
            char pathBuf[512] = { 0 };
            ArkUI_Int32 pathLen = 0;
            if (ctx.navigation->getRouterPagePath(root, pathBuf, sizeof(pathBuf), &pathLen) == 0 &&
                pathLen > 0) {
                ctx.pageUrl.assign(pathBuf, static_cast<size_t>(pathLen));
            }
        }
        LOGI("router pageUrl='%s'", ctx.pageUrl.c_str());
    }
    ctx.instanceId = resolved;
    ctx.visited.insert(root);
    ScopedWalk walk;
    walk.ctx = &ctx;
    walk.root = root;
    /* Inspector::GetInspectorOfNode() resolves PipelineContext::GetCurrentContext()
     * through Container::Current() -> ContainerScope::CurrentId(); without an
     * active container scope the walk returns `{}` for every node.  Wrap the
     * traversal in runScopedTask(resolvedInstanceId) so ACE sees the container. */
    if (resolved >= 0 && fm->runScopedTask != nullptr) {
        fm->runScopedTask(resolved, &walk, scopedWalkCallback);
    } else {
        scopedWalkCallback(&walk);
    }
    return 0;
}

std::string errorJson(const char* msg)
{
    std::string out = "{\"ok\":false,\"error\":\"";
    out += jsonEscape(msg, strlen(msg));
    out += "\"}";
    return out;
}

jstring dumpTreeJni(JNIEnv* env, jint instanceId, jint maxDepth, jboolean includeInvisible,
    jboolean includeAttrs, jboolean fast)
{
    ApiHandle api = resolveApi();
    if (api.frame == nullptr) {
        return env->NewStringUTF(errorJson("ArkUI native API unavailable").c_str());
    }

    int32_t resolvedInstanceId = instanceId;
    DumpContext ctx;
    ctx.frame = api.frame;
    ctx.basic = api.basic;
    ctx.navigation = api.navigation;
    ctx.maxDepth = maxDepth > 0 ? static_cast<int>(maxDepth) : kDefaultMaxDepth;
    if (ctx.maxDepth > 256) {
        ctx.maxDepth = 256;
    }
    ctx.includeInvisible = includeInvisible == JNI_TRUE;
    ctx.includeAttrs = includeAttrs == JNI_TRUE;
    ctx.fast = fast == JNI_TRUE;
    ctx.out.reserve(64 * 1024);

    ArkUI_Int32 status = dumpWithInstance(ctx, resolvedInstanceId);
    if (status != 0 && resolvedInstanceId >= 0) {
        // StageActivity's instance id may differ from the AceContainer id; retry
        // with -1 so ACE resolves the active container via SafelyId().
        ctx.out.clear();
        ctx.nodeCount = 0;
        ctx.visited.clear();
        ctx.truncated = false;
        resolvedInstanceId = -1;
        status = dumpWithInstance(ctx, resolvedInstanceId);
    }
    if (status != 0) {
        return env->NewStringUTF(errorJson("no active ArkUI page root node").c_str());
    }

    std::string result = "{\"ok\":true,\"apiVersion\":";
    result += std::to_string(ARKUI_NODE_API_VERSION);
    result += ",\"instanceId\":";
    result += std::to_string(resolvedInstanceId);
    result += ",\"nodeCount\":";
    result += std::to_string(ctx.nodeCount);
    if (ctx.truncated) {
        result += ",\"truncated\":true";
    }
    if (!ctx.pageUrl.empty()) {
        result += ",\"pageUrl\":\"";
        result += jsonEscape(ctx.pageUrl);
        result += "\"";
    }
    result += ",\"root\":";
    result += ctx.out;
    result += "}";
    return env->NewStringUTF(result.c_str());
}

} // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_app_hackeris_hoa_debug_HoaDebugBridge_nativeDumpTree(
    JNIEnv* env, jclass /*clazz*/, jint instanceId, jint maxDepth,
    jboolean includeInvisible, jboolean includeAttrs, jboolean fast)
{
    return dumpTreeJni(env, instanceId, maxDepth, includeInvisible, includeAttrs, fast);
}

JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_debug_HoaDebugBridge_nativeIsAvailable(JNIEnv* /*env*/, jclass /*clazz*/)
{
    ApiHandle api = resolveApi();
    return api.frame != nullptr ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_app_hackeris_hoa_debug_HoaDebugBridge_nativeApiVersion(JNIEnv* /*env*/, jclass /*clazz*/)
{
    return ARKUI_NODE_API_VERSION;
}

} // extern "C"
