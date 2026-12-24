/*
 * Copyright (c) 2023 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

function __hoaWrapWindow(win) {
  if (win == null || typeof win !== 'object') {
    return win;
  }
  return new Proxy(win, {
    get(target, prop, receiver) {
      console.error('HOA-WS-DIAG access Window prop: ' + String(prop));
      if (prop in target) {
        const v = Reflect.get(target, prop, receiver);
        if (typeof v === 'function') {
          return function() {
            const r = v.apply(target, arguments);
            return (r && typeof r.then === 'function') ? r : r;
          };
        }
        return v;
      }
      console.error('HOA-WS-DIAG missing Window prop: ' + String(prop));
      return function() {
        console.error('HOA-WS-DIAG called missing Window prop: ' + String(prop));
        return Promise.resolve();
      };
    }
  });
}

class WindowStage {
    constructor(obj) {
      this.__windowStage__ = obj;
      const self = this;
      return new Proxy(this, {
        get(target, prop, receiver) {
          console.error('HOA-WS-DIAG access WindowStage prop: ' + String(prop));
          if (prop in target) {
            return Reflect.get(target, prop, receiver);
          }
          console.error('HOA-WS-DIAG missing WindowStage prop: ' + String(prop));
          const native = target.__windowStage__;
          if (native && prop in native) {
            return native[prop].bind(native);
          }
          return function() {
            console.error('HOA-WS-DIAG called missing WindowStage prop: ' + String(prop));
            return Promise.resolve();
          };
        }
      });
    }
  
    setUIContent(context, url, storage) {
      return this.__windowStage__.setUIContent(context, url, storage);
    }
  
    loadContent(url, storage, asyncCallback) {
      return this.__windowStage__.loadContent(url, storage, asyncCallback);
    }

    loadContentByName(name, storage, asyncCallback) {
      return this.__windowStage__.loadContentByName(name, storage, asyncCallback);
    }

    getWindowMode(asyncCallback) {
      return this.__windowStage__.getWindowMode(asyncCallback);
    }
  
    getMainWindow(asyncCallback) {
      const r = this.__windowStage__.getMainWindow(asyncCallback);
      if (r && typeof r.then === 'function') {
        return r.then(w => __hoaWrapWindow(w));
      }
      return r;
    }
  
    getMainWindowSync() {
      return __hoaWrapWindow(this.__windowStage__.getMainWindowSync());
    }
  
    createSubWindow(windowName, asyncCallback) {
      return this.__windowStage__.createSubWindow(windowName, asyncCallback);
    }
  
    getSubWindow(asyncCallback) {
      return this.__windowStage__.getSubWindow(asyncCallback);
    }
  
    on(type, callback) {
      return this.__windowStage__.on(type, callback);
    }
  
    off(type, callback) {
      return this.__windowStage__.off(type, callback);
    }
  
    setShowOnLockScreen(showOnLockScreen) {
      return this.__windowStage__.setShowOnLockScreen(showOnLockScreen);
    }
  
    disableWindowDecor() {
      return this.__windowStage__.disableWindowDecor();
    }

    setWindowRectAutoSave(enable) {
      return this.__windowStage__.setWindowRectAutoSave(enable);
    }
}
  
export default WindowStage;
