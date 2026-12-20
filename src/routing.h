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

class Routing : public NdiObject<Routing, NDIlib_routing_instance_t> {
 public:
  static constexpr const char* kClassName = "Routing";

  static Napi::Function Init(Napi::Env env);
  static void Release(NDIlib_routing_instance_t handle) { NDIlib_routing_destroy(handle); }

  explicit Routing(const Napi::CallbackInfo& info);

 private:
  Napi::Value Change(const Napi::CallbackInfo& info);
  Napi::Value Clear(const Napi::CallbackInfo& info);
  Napi::Value Connections(const Napi::CallbackInfo& info);
  Napi::Value Name(const Napi::CallbackInfo& info);
  Napi::Value Groups(const Napi::CallbackInfo& info);
  Napi::Value SourceName(const Napi::CallbackInfo& info);

  std::string name_;
  std::optional<std::string> groups_;
};

}  // namespace grandiose
