/*
 * @ohos:arkui.uiMaterial NAPI shim with Android capability probing.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int32_t type;
    int32_t style;
    int32_t color_invert;
    int32_t apply_shadow;
    int32_t is_empty;
} HoaUiMaterialState;

static void UiMatFinalize(napi_env env, void *data, void *hint)
{
    (void)env;
    (void)hint;
    free(data);
}

static void probe_material_caps(int *immersive_supported, int32_t *level, int32_t *state, int32_t *type)
{
    HoaJsonVal *root = NULL;
    const HoaJsonVal *val = NULL;
    if (hoa_bridge_rpc("arkui.uiMaterial", "probe", "[]", &root, &val, NULL, NULL, 0) &&
        val && val->type == HOA_JSON_OBJECT) {
        *immersive_supported = hoa_json_bool(hoa_json_get(val, "immersiveSupported"), 1);
        *level = (int32_t)hoa_json_i64(hoa_json_get(val, "level"), 1);
        *state = (int32_t)hoa_json_i64(hoa_json_get(val, "state"), 1);
        *type = (int32_t)hoa_json_i64(hoa_json_get(val, "type"), 2);
        hoa_json_free(root);
        return;
    }
    hoa_json_free(root);

    /* Fallback native probe via /proc/meminfo */
    int64_t total_kb = 0;
    FILE *fp = fopen("/proc/meminfo", "r");
    if (fp) {
        char line[128];
        while (fgets(line, sizeof(line), fp)) {
            long long v = 0;
            if (sscanf(line, "MemTotal: %lld kB", &v) == 1) {
                total_kb = (int64_t)v;
                break;
            }
        }
        fclose(fp);
    }
    if (total_kb >= 6LL * 1024 * 1024) {
        *immersive_supported = 1;
        *level = 0; /* EXQUISITE */
        *state = 1; /* ENABLE */
        *type = 2;  /* IMMERSIVE */
    } else if (total_kb >= 3LL * 1024 * 1024 || total_kb == 0) {
        *immersive_supported = 1;
        *level = 1; /* GENTLE */
        *state = 1;
        *type = 2;
    } else {
        *immersive_supported = 0;
        *level = 2; /* SMOOTH */
        *state = 0;
        *type = 1;
    }
}

static napi_value UiMatConstructor(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, &argc, argv, &js_this, NULL);
    HoaUiMaterialState *st = (HoaUiMaterialState *)calloc(1, sizeof(*st));
    if (st) {
        st->type = (argc >= 1) ? hoa_napi_get_i32(env, argv[0], "type", 0) : 0;
        hoa_napi_set_int(env, js_this, "type", st->type);
        napi_wrap(env, js_this, st, UiMatFinalize, NULL, NULL);
    }
    return js_this;
}

static napi_value UiMatImmersiveConstructor(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, &argc, argv, &js_this, NULL);
    HoaUiMaterialState *st = (HoaUiMaterialState *)calloc(1, sizeof(*st));
    if (st) {
        st->type = 2; /* IMMERSIVE */
        st->style = (argc >= 1) ? hoa_napi_get_i32(env, argv[0], "style", 2) : 2;
        if (argc >= 1) {
            hoa_napi_get_opt_bool_prop(env, argv[0], "colorInvert", &st->color_invert);
            hoa_napi_get_opt_bool_prop(env, argv[0], "applyShadow", &st->apply_shadow);
        }
        hoa_napi_set_int(env, js_this, "type", st->type);
        hoa_napi_set_int(env, js_this, "style", st->style);
        hoa_napi_set_bool(env, js_this, "colorInvert", st->color_invert);
        hoa_napi_set_bool(env, js_this, "applyShadow", st->apply_shadow);
        napi_wrap(env, js_this, st, UiMatFinalize, NULL, NULL);
    }
    return js_this;
}

static napi_value UiMatGetEmpty(napi_env env, napi_callback_info info)
{
    napi_value ctor = NULL, instance = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &ctor, NULL);
    if (ctor && napi_new_instance(env, ctor, 0, NULL, &instance) == napi_ok && instance) {
        HoaUiMaterialState *st = NULL;
        if (napi_unwrap(env, instance, (void **)&st) == napi_ok && st) {
            st->is_empty = 1;
        }
        return instance;
    }
    return hoa_napi_empty_object(env);
}

static napi_value UiMatIsImmersiveSupported(napi_env env, napi_callback_info info)
{
    int supported = 1;
    int32_t level = 1, state = 1, type = 2;
    napi_value v = NULL;
    (void)info;
    probe_material_caps(&supported, &level, &state, &type);
    napi_get_boolean(env, supported, &v);
    return v;
}

static napi_value UiMatGetGlobalLevel(napi_env env, napi_callback_info info)
{
    int supported = 1;
    int32_t level = 1, state = 1, type = 2;
    napi_value v = NULL;
    (void)info;
    probe_material_caps(&supported, &level, &state, &type);
    napi_create_int32(env, level, &v);
    return v;
}

static napi_value UiMatGetInfo(napi_env env, napi_callback_info info)
{
    int supported = 1;
    int32_t level = 1, state = 1, type = 2;
    napi_value obj = hoa_napi_empty_object(env);
    (void)info;
    probe_material_caps(&supported, &level, &state, &type);
    hoa_napi_set_int(env, obj, "state", state);
    hoa_napi_set_int(env, obj, "type", type);
    return obj;
}

static napi_value UiMaterialInit(napi_env env, napi_value exports)
{
    napi_value mat_ctor = NULL, imm_ctor = NULL;
    napi_value mat_proto = NULL, imm_proto = NULL;
    napi_value mat_type = NULL, imm_style = NULL, mat_level = NULL, mat_state = NULL;

    hoa_napi_set_fn(env, exports, "isImmersiveMaterialSupported", UiMatIsImmersiveSupported);
    hoa_napi_set_fn(env, exports, "getGlobalMaterialLevel", UiMatGetGlobalLevel);
    hoa_napi_set_fn(env, exports, "getMaterialInfo", UiMatGetInfo);

    napi_property_descriptor mat_static[] = {
        { "empty", NULL, NULL, UiMatGetEmpty, NULL, NULL, napi_static, NULL }
    };
    if (napi_define_class(env, "Material", HOA_NAPI_AUTO_LENGTH, UiMatConstructor, NULL,
            1, mat_static, &mat_ctor) == napi_ok && mat_ctor) {
        if (napi_get_named_property(env, mat_ctor, "prototype", &mat_proto) == napi_ok && mat_proto) {
            hoa_napi_set_bool(env, mat_proto, "__MATERIAL_REFERENCE__", 1);
        }
        napi_set_named_property(env, exports, "Material", mat_ctor);
    }

    if (napi_define_class(env, "ImmersiveMaterial", HOA_NAPI_AUTO_LENGTH, UiMatImmersiveConstructor, NULL,
            0, NULL, &imm_ctor) == napi_ok && imm_ctor) {
        if (mat_proto && napi_get_named_property(env, imm_ctor, "prototype", &imm_proto) == napi_ok && imm_proto) {
            napi_set_named_property(env, imm_proto, "__proto__", mat_proto);
        }
        napi_set_named_property(env, exports, "ImmersiveMaterial", imm_ctor);
    }

    napi_create_object(env, &mat_type);
    hoa_napi_set_int(env, mat_type, "NONE", 0);
    hoa_napi_set_int(env, mat_type, "SEMI_TRANSPARENT", 1);
    hoa_napi_set_int(env, mat_type, "IMMERSIVE", 2);
    napi_set_named_property(env, exports, "MaterialType", mat_type);

    napi_create_object(env, &imm_style);
    hoa_napi_set_int(env, imm_style, "ULTRA_THIN", 0);
    hoa_napi_set_int(env, imm_style, "THIN", 1);
    hoa_napi_set_int(env, imm_style, "REGULAR", 2);
    hoa_napi_set_int(env, imm_style, "THICK", 3);
    hoa_napi_set_int(env, imm_style, "ULTRA_THICK", 4);
    napi_set_named_property(env, exports, "ImmersiveStyle", imm_style);

    napi_create_object(env, &mat_level);
    hoa_napi_set_int(env, mat_level, "EXQUISITE", 0);
    hoa_napi_set_int(env, mat_level, "GENTLE", 1);
    hoa_napi_set_int(env, mat_level, "SMOOTH", 2);
    napi_set_named_property(env, exports, "MaterialLevel", mat_level);

    napi_create_object(env, &mat_state);
    hoa_napi_set_int(env, mat_state, "DEFAULT", 0);
    hoa_napi_set_int(env, mat_state, "ENABLE", 1);
    hoa_napi_set_int(env, mat_state, "DISABLE", 2);
    napi_set_named_property(env, exports, "MaterialState", mat_state);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("arkui.uiMaterial", UiMaterialInit)
