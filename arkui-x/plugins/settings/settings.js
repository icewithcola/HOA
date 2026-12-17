// @ohos.settings Pure-ABC stub for ArkUI-X/Android
// Provides in-memory key-value store for settings API compatibility.
// Loaded from systemres/abc/settings.abc when dlopen("libsettings_napi.z.so") fails.

var store = {};

function getValueSync(context, name, defValue) {
  if (name in store) {
    return store[name];
  }
  return defValue !== undefined ? defValue : '';
}

function setValueSync(context, name, value) {
  if (!name || typeof name !== 'string' || name.length === 0) {
    return false;
  }
  var prev = store[name];
  store[name] = String(value);
  if (prev !== store[name]) {
    // Notify both "" (default/global) and every domain the key is registered in.
    for (var key in observers) {
      if (key.slice(key.indexOf('\u0000') + 1) === name) {
        var domain = key.slice(0, key.indexOf('\u0000'));
        fireObservers(domain, name, store[name]);
      }
    }
  }
  return true;
}

var display = {
  FONT_SCALE: 'FONT_SCALE',
  SCREEN_BRIGHTNESS_STATUS: 'SCREEN_BRIGHTNESS_STATUS',
};

var date = {
  DATE_FORMAT: 'DATE_FORMAT',
  TIME_FORMAT: 'TIME_FORMAT',
};

var domainName = {
  DEVICE_SHARED: 'DEVICE_SHARED',
  USER_PROPERTY: 'USER_PROPERTY',
};

var wireless = {
  WIFI_STATUS: 'WIFI_STATUS',
  BLUETOOTH_STATUS: 'BLUETOOTH_STATUS',
};

var usb = {
  USB_DEVICE_LIST: 'USB_DEVICE_LIST',
};

// ---- key observers (registerKeyObserver / unregisterKeyObserver) ----
//
// @ohos.settings.registerKeyObserver(context, name, domainName, observer)
// subscribes an AsyncCallback-like observer to changes of a setting key.
// Kuikly's OhosNavigationBarInfo uses it to watch the navigation bar info
// setting (float_navigation_info) and recompute the bottom safe area.
//
// The previous stub did not export these two functions, so ArkTS callers
// failed with `TypeError: undefined is not callable` and the navigation bar
// info subscription never completed.
//
// Keep a per-(domain:name) set of observers; setValueSync fires them when the
// value actually changes.

var observers = {};   // "domain\u0000name" -> [fn, ...]

function observerKey(domainName, name) {
  return String(domainName || '') + '\u0000' + String(name || '');
}

function fireObservers(domainName, name, value) {
  var list = observers[observerKey(domainName, name)];
  if (!list) return;
  for (var i = 0; i < list.length; i++) {
    try {
      // AsyncCallback<void> shape: (err, data) with err = null on success.
      list[i](null, undefined);
    } catch (e) {
      // An observer throwing must not break other observers.
    }
  }
}

function registerKeyObserver(context, name, domainName, observer) {
  if (!name || typeof name !== 'string' || typeof observer !== 'function') {
    return false;
  }
  var key = observerKey(domainName, name);
  var list = observers[key];
  if (!list) {
    list = [];
    observers[key] = list;
  }
  for (var i = 0; i < list.length; i++) {
    if (list[i] === observer) return true;   // already subscribed
  }
  list.push(observer);
  return true;
}

function unregisterKeyObserver(context, name, domainName) {
  if (!name || typeof name !== 'string') {
    return false;
  }
  var key = observerKey(domainName, name);
  var list = observers[key];
  if (!list) return false;
  observers[key] = [];
  return true;
}

export default {
  getValueSync: getValueSync,
  setValueSync: setValueSync,
  registerKeyObserver: registerKeyObserver,
  unregisterKeyObserver: unregisterKeyObserver,
  display: display,
  date: date,
  domainName: domainName,
  wireless: wireless,
  usb: usb,
};
