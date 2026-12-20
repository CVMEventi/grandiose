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

#include "routing.h"

namespace grandiose {

Napi::Function Routing::Init(Napi::Env env) {
  return DefineClass(env, kClassName,
                     {
                         InstanceMethod<&Routing::Change>("change"),
                         InstanceMethod<&Routing::Clear>("clear"),
                         InstanceMethod<&Routing::Connections>("connections"),
                         InstanceMethod("destroy", &Routing::Destroy),
                         InstanceAccessor("destroyed", &Routing::Destroyed, nullptr),
                         InstanceAccessor<&Routing::Name>("name"),
                         InstanceAccessor<&Routing::Groups>("groups"),
                         InstanceAccessor<&Routing::SourceName>("sourceName"),
                     });
}

Routing::Routing(const Napi::CallbackInfo& info) : NdiObject(info) {
  Napi::Env env = info.Env();
  EnsureInitialized(env);
  auto options = OptionsArg(info, 0, "Routing options");

  name_ = RequireString(options, "name");
  groups_ = OptString(options, "groups");

  NDIlib_routing_create_t config;
  config.p_ndi_name = name_.c_str();
  config.p_groups = groups_ ? groups_->c_str() : nullptr;

  auto handle = NDIlib_routing_create(&config);
  if (handle == nullptr) throw MakeError(env, kErrCreate, "Failed to create the NDI routing");
  SetHandle(handle);
}

Napi::Value Routing::Change(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  Source source = SourceFromValue(env, info[0]);
  NDIlib_source_t native = source.ToNative();
  return Napi::Boolean::New(env, NDIlib_routing_change(Get(env), &native));
}

Napi::Value Routing::Clear(const Napi::CallbackInfo& info) {
  return Napi::Boolean::New(info.Env(), NDIlib_routing_clear(Get(info.Env())));
}

Napi::Value Routing::Connections(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), NDIlib_routing_get_no_connections(Get(info.Env()), 0));
}

Napi::Value Routing::Name(const Napi::CallbackInfo& info) { return Napi::String::New(info.Env(), name_); }

Napi::Value Routing::Groups(const Napi::CallbackInfo& info) {
  return groups_ ? Napi::String::New(info.Env(), *groups_) : info.Env().Undefined();
}

Napi::Value Routing::SourceName(const Napi::CallbackInfo& info) {
  const NDIlib_source_t* source = NDIlib_routing_get_source_name(Get(info.Env()));
  if (source == nullptr || source->p_ndi_name == nullptr) return info.Env().Undefined();
  return Napi::String::New(info.Env(), source->p_ndi_name);
}

}  // namespace grandiose
