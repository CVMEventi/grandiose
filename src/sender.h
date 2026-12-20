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

class Sender : public NdiObject<Sender, NDIlib_send_instance_t> {
 public:
  static constexpr const char* kClassName = "Sender";

  static Napi::Function Init(Napi::Env env);
  static void Release(NDIlib_send_instance_t handle) { NDIlib_send_destroy(handle); }

  explicit Sender(const Napi::CallbackInfo& info);

  Sequencer videoQueue;
  Sequencer audioQueue;

 private:
  Napi::Value Video(const Napi::CallbackInfo& info);
  Napi::Value Audio(const Napi::CallbackInfo& info);
  void Metadata(const Napi::CallbackInfo& info);
  Napi::Value Connections(const Napi::CallbackInfo& info);
  Napi::Value Tally(const Napi::CallbackInfo& info);

  Napi::Value Name(const Napi::CallbackInfo& info);
  Napi::Value Groups(const Napi::CallbackInfo& info);
  Napi::Value SourceName(const Napi::CallbackInfo& info);
  Napi::Value ClockVideo(const Napi::CallbackInfo& info);
  Napi::Value ClockAudio(const Napi::CallbackInfo& info);

  std::string name_;
  std::optional<std::string> groups_;
  bool clockVideo_ = false;
  bool clockAudio_ = false;
};

}  // namespace grandiose
