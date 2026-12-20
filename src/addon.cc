/*
  Copyright 2018 Streampunk Media Ltd.
  Modifications copyright 2026 CVM Eventi

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/

#include "common.h"
#include "finder.h"
#include "receiver.h"
#include "routing.h"
#include "sender.h"

namespace grandiose {

namespace {

Napi::Value Version(const Napi::CallbackInfo& info) {
  return Napi::String::New(info.Env(), NDIlib_version());
}

Napi::Value IsSupportedCPU(const Napi::CallbackInfo& info) {
  return Napi::Boolean::New(info.Env(), NDIlib_is_supported_CPU());
}

}  // namespace

Napi::Object Init(Napi::Env env, Napi::Object exports) {
  // NDI reference-counts initialization; the library stays loaded for the
  // life of the process, so there is no matching NDIlib_destroy().
  SetInitialized(NDIlib_initialize());

  exports.Set("version", Napi::Function::New<Version>(env, "version"));
  exports.Set("isSupportedCPU", Napi::Function::New<IsSupportedCPU>(env, "isSupportedCPU"));
  exports.Set("Finder", Finder::Init(env));
  exports.Set("Sender", Sender::Init(env));
  exports.Set("Receiver", Receiver::Init(env));
  exports.Set("Routing", Routing::Init(env));
  return exports;
}

}  // namespace grandiose

static Napi::Object InitModule(Napi::Env env, Napi::Object exports) { return grandiose::Init(env, exports); }

NODE_API_MODULE(grandiose, InitModule)
