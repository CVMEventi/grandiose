/*
  Copyright 2022 Dr. Ralf S. Engelschall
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

#pragma once

#include "common.h"

namespace grandiose {

class Finder : public NdiObject<Finder, NDIlib_find_instance_t> {
 public:
  static constexpr const char* kClassName = "Finder";

  static Napi::Function Init(Napi::Env env);
  static void Release(NDIlib_find_instance_t handle) { NDIlib_find_destroy(handle); }

  explicit Finder(const Napi::CallbackInfo& info);

 private:
  Napi::Value Sources(const Napi::CallbackInfo& info);
  Napi::Value Wait(const Napi::CallbackInfo& info);
};

}  // namespace grandiose
