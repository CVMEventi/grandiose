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

#include "finder.h"

namespace grandiose {

namespace {

class WaitWorker : public OwnedWorker<Finder, NDIlib_find_instance_t> {
 public:
  WaitWorker(Finder* owner, uint32_t timeout)
      : OwnedWorker(owner, "grandiose:Finder.wait"), timeout_(timeout) {}

  void Execute() override { changed_ = NDIlib_find_wait_for_sources(handle_, timeout_); }

  Napi::Value Result(Napi::Env env) override { return Napi::Boolean::New(env, changed_); }

 private:
  uint32_t timeout_;
  bool changed_ = false;
};

}  // namespace

Napi::Function Finder::Init(Napi::Env env) {
  return DefineClass(env, kClassName,
                     {
                         InstanceMethod<&Finder::Sources>("sources"),
                         InstanceMethod<&Finder::Wait>("wait"),
                         InstanceMethod("destroy", &Finder::Destroy),
                         InstanceAccessor("destroyed", &Finder::Destroyed, nullptr),
                     });
}

Finder::Finder(const Napi::CallbackInfo& info) : NdiObject(info) {
  Napi::Env env = info.Env();
  EnsureInitialized(env);
  auto options = OptionsArg(info, 0, "Finder options", true);

  auto groups = OptString(options, "groups");
  auto extraIPs = OptString(options, "extraIPs");

  NDIlib_find_create_t config;
  config.show_local_sources = OptBool(options, "showLocalSources").value_or(true);
  config.p_groups = groups ? groups->c_str() : nullptr;
  config.p_extra_ips = extraIPs ? extraIPs->c_str() : nullptr;

  auto handle = NDIlib_find_create_v2(&config);
  if (handle == nullptr) throw MakeError(env, kErrCreate, "Failed to create the NDI finder");
  SetHandle(handle);
}

Napi::Value Finder::Sources(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  uint32_t count = 0;
  const NDIlib_source_t* sources = NDIlib_find_get_current_sources(Get(env), &count);

  auto result = Napi::Array::New(env, count);
  for (uint32_t i = 0; i < count; i++) result.Set(i, SourceToObject(env, sources[i]));
  return result;
}

Napi::Value Finder::Wait(const Napi::CallbackInfo& info) {
  return StartWorker<WaitWorker>(this, TimeoutArg(info[0], 5000));
}

}  // namespace grandiose
