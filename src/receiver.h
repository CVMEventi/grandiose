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

#pragma once

#include "common.h"

namespace grandiose {

// How received audio is laid out in the returned buffer.
enum class AudioFormat : int32_t {
  Float32Planar = 0,
  Float32Interleaved = 1,
  Int16Interleaved = 2,
};

class Receiver : public NdiObject<Receiver, NDIlib_recv_instance_t> {
 public:
  static constexpr const char* kClassName = "Receiver";

  static Napi::Function Init(Napi::Env env);
  static void Release(NDIlib_recv_instance_t handle) { NDIlib_recv_destroy(handle); }

  explicit Receiver(const Napi::CallbackInfo& info);

 private:
  Napi::Value Video(const Napi::CallbackInfo& info);
  Napi::Value Audio(const Napi::CallbackInfo& info);
  Napi::Value Metadata(const Napi::CallbackInfo& info);
  Napi::Value Capture(const Napi::CallbackInfo& info);
  void Connect(const Napi::CallbackInfo& info);
  void SetTally(const Napi::CallbackInfo& info);
  void SendMetadata(const Napi::CallbackInfo& info);
  Napi::Value Connections(const Napi::CallbackInfo& info);

  Napi::Value SourceValue(const Napi::CallbackInfo& info);
  Napi::Value Name(const Napi::CallbackInfo& info);
  Napi::Value ColorFormat(const Napi::CallbackInfo& info);
  Napi::Value Bandwidth(const Napi::CallbackInfo& info);
  Napi::Value AllowVideoFields(const Napi::CallbackInfo& info);

  std::optional<Source> source_;
  std::optional<std::string> name_;
  NDIlib_recv_color_format_e colorFormat_ = NDIlib_recv_color_format_fastest;
  NDIlib_recv_bandwidth_e bandwidth_ = NDIlib_recv_bandwidth_highest;
  bool allowVideoFields_ = true;
};

}  // namespace grandiose
