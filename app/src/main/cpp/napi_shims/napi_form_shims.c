/*
 * @ohos:app.form.formBindingData & @ohos:app.form.formProvider NAPI shims.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdio.h>
#include <stdlib.h>

#if defined(HOA_MOD_FORM_BINDING_DATA)

static napi_value CreateFormBindingData(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value obj = hoa_napi_empty_object(env);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    if (argc >= 1 && argv[0]) {
        napi_valuetype t = napi_undefined;
        napi_typeof(env, argv[0], &t);
        if (t == napi_string) {
            napi_set_named_property(env, obj, "data", argv[0]);
        } else if (t == napi_object) {
            /* Use JSON.stringify when available so FormBindingData.data is a JSON string,
               and fall back to storing the object directly in host tests. */
            napi_value global = NULL, json_obj = NULL, stringify_fn = NULL;
            if (napi_get_global(env, &global) == napi_ok && global &&
                napi_get_named_property(env, global, "JSON", &json_obj) == napi_ok &&
                hoa_napi_is_object(env, json_obj) &&
                napi_get_named_property(env, json_obj, "stringify", &stringify_fn) == napi_ok &&
                hoa_napi_is_function(env, stringify_fn)) {
                napi_value str_res = NULL;
                if (napi_call_function(env, json_obj, stringify_fn, 1, &argv[0], &str_res) == napi_ok && str_res) {
                    napi_set_named_property(env, obj, "data", str_res);
                } else {
                    napi_set_named_property(env, obj, "data", argv[0]);
                }
            } else {
                napi_set_named_property(env, obj, "data", argv[0]);
            }
        } else {
            hoa_napi_set_str(env, obj, "data", "{}");
        }
    } else {
        hoa_napi_set_str(env, obj, "data", "{}");
    }
    napi_set_named_property(env, obj, "proxies", hoa_napi_empty_array(env));
    return obj;
}

static napi_value FormBindingDataInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "createFormBindingData", CreateFormBindingData);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.form.formBindingData", FormBindingDataInit)

#elif defined(HOA_MOD_FORM_PROVIDER)

static napi_value FormUpdateForm(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = { NULL, NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 2) {
        return hoa_napi_async_error(env, info, 401, "updateForm requires formId and formBindingData");
    }
    char *form_id = hoa_napi_dup_str(env, argv[0], NULL);
    if (!form_id || !form_id[0]) {
        free(form_id);
        return hoa_napi_async_error(env, info, 401, "formId must be a non-empty string");
    }

    char *data_str = NULL;
    if (hoa_napi_is_object(env, argv[1])) {
        napi_value d = NULL;
        if (napi_get_named_property(env, argv[1], "data", &d) == napi_ok && d) {
            data_str = hoa_napi_dup_str(env, d, NULL);
        }
    } else {
        data_str = hoa_napi_dup_str(env, argv[1], NULL);
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, form_id);
    hoa_jbuf_cstr(&jb, ",");
    hoa_jbuf_str(&jb, data_str ? data_str : "{}");
    hoa_jbuf_cstr(&jb, "]");
    free(form_id);
    free(data_str);

    napi_value ret = hoa_bridge_async_call(
        env, info, "app.form.formProvider", "updateForm", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value FormSetNextRefreshTime(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = { NULL, NULL, NULL };
    int32_t mins = 30;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 2) {
        return hoa_napi_async_error(env, info, 401, "setFormNextRefreshTime requires formId and nextTime");
    }
    char *form_id = hoa_napi_dup_str(env, argv[0], NULL);
    if (!form_id || !hoa_napi_get_arg_i32(env, argv[1], &mins)) {
        free(form_id);
        return hoa_napi_async_error(env, info, 401, "Invalid parameters");
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, form_id);
    hoa_jbuf_cstr(&jb, ",");
    hoa_jbuf_i64(&jb, mins);
    hoa_jbuf_cstr(&jb, "]");
    free(form_id);

    napi_value ret = hoa_bridge_async_call(
        env, info, "app.form.formProvider", "setFormNextRefreshTime", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value FormProviderInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "updateForm", FormUpdateForm);
    hoa_napi_set_fn(env, exports, "setFormNextRefreshTime", FormSetNextRefreshTime);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.form.formProvider", FormProviderInit)

#else
#error "Select HOA_MOD_FORM_BINDING_DATA or HOA_MOD_FORM_PROVIDER"
#endif
