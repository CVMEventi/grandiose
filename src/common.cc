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

#include <cmath>
#include <limits>

namespace grandiose {

namespace {
bool initialized = false;

Napi::Value Property(const Napi::Object& obj, const char* key) {
  return obj.Get(key);
}

bool IsMissing(const Napi::Value& value) {
  return value.IsUndefined() || value.IsNull();
}
}  // namespace

Napi::Error MakeError(Napi::Env env, const char* code, const std::string& message) {
  auto error = Napi::Error::New(env, message);
  error.Set("code", Napi::String::New(env, code));
  return error;
}

Napi::Error MakeTypeError(Napi::Env env, const std::string& message) {
  auto error = Napi::TypeError::New(env, message);
  error.Set("code", Napi::String::New(env, kErrInvalidArg));
  return error;
}

Napi::Error MakeRangeError(Napi::Env env, const std::string& message) {
  auto error = Napi::RangeError::New(env, message);
  error.Set("code", Napi::String::New(env, kErrInvalidValue));
  return error;
}

void SetInitialized(bool ok) { initialized = ok; }

void EnsureInitialized(Napi::Env env) {
  if (!initialized) {
    throw MakeError(env, kErrUnsupported,
                    "The NDI library could not be initialized; this CPU is not supported");
  }
}

Napi::Object OptionsArg(const Napi::CallbackInfo& info, size_t index, const char* what,
                        bool optional) {
  Napi::Value value = info[index];
  if (optional && IsMissing(value)) return Napi::Object::New(info.Env());
  if (!value.IsObject() || value.IsArray()) {
    throw MakeTypeError(info.Env(), std::string(what) + " must be an object");
  }
  return value.As<Napi::Object>();
}

std::optional<std::string> OptString(const Napi::Object& obj, const char* key) {
  Napi::Value value = Property(obj, key);
  if (IsMissing(value)) return std::nullopt;
  if (!value.IsString()) {
    throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option must be a string");
  }
  return value.As<Napi::String>().Utf8Value();
}

std::string RequireString(const Napi::Object& obj, const char* key) {
  auto value = OptString(obj, key);
  if (!value) {
    throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option is required");
  }
  return *value;
}

std::optional<bool> OptBool(const Napi::Object& obj, const char* key) {
  Napi::Value value = Property(obj, key);
  if (IsMissing(value)) return std::nullopt;
  if (!value.IsBoolean()) {
    throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option must be a boolean");
  }
  return value.As<Napi::Boolean>().Value();
}

std::optional<double> OptNumber(const Napi::Object& obj, const char* key) {
  Napi::Value value = Property(obj, key);
  if (IsMissing(value)) return std::nullopt;
  if (!value.IsNumber()) {
    throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option must be a number");
  }
  return value.As<Napi::Number>().DoubleValue();
}

std::optional<int32_t> OptInt32(const Napi::Object& obj, const char* key) {
  auto value = OptNumber(obj, key);
  if (!value) return std::nullopt;
  if (!std::isfinite(*value) || std::trunc(*value) != *value ||
      *value < std::numeric_limits<int32_t>::min() || *value > std::numeric_limits<int32_t>::max()) {
    throw MakeRangeError(obj.Env(), std::string("The \"") + key + "\" option must be a 32-bit integer");
  }
  return static_cast<int32_t>(*value);
}

int32_t RequireInt32(const Napi::Object& obj, const char* key) {
  auto value = OptInt32(obj, key);
  if (!value) {
    throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option is required");
  }
  return *value;
}

uint32_t TimeoutArg(const Napi::Value& value, uint32_t fallback) {
  if (IsMissing(value)) return fallback;
  if (!value.IsNumber()) throw MakeTypeError(value.Env(), "Timeout must be a number of milliseconds");
  double ms = value.As<Napi::Number>().DoubleValue();
  if (!(ms >= 0) || ms > std::numeric_limits<uint32_t>::max()) {
    throw MakeRangeError(value.Env(), "Timeout must be a non-negative number of milliseconds");
  }
  return static_cast<uint32_t>(ms);
}

int64_t OptTimecode(const Napi::Object& obj, const char* key) {
  Napi::Value value = Property(obj, key);
  if (IsMissing(value)) return NDIlib_send_timecode_synthesize;
  if (value.IsBigInt()) {
    bool lossless = false;
    int64_t result = value.As<Napi::BigInt>().Int64Value(&lossless);
    if (!lossless) throw MakeRangeError(obj.Env(), std::string("The \"") + key + "\" option is out of range");
    return result;
  }
  if (value.IsNumber()) {
    double number = value.As<Napi::Number>().DoubleValue();
    if (!std::isfinite(number)) throw MakeRangeError(obj.Env(), std::string("The \"") + key + "\" option must be finite");
    return static_cast<int64_t>(number);
  }
  throw MakeTypeError(obj.Env(), std::string("The \"") + key + "\" option must be a bigint or a number");
}

Napi::Value ToBigInt(Napi::Env env, int64_t value) {
  return Napi::BigInt::New(env, value);
}

ByteView RequireBytes(const Napi::Object& obj, const char* key) {
  Napi::Value value = Property(obj, key);
  if (value.IsTypedArray()) {
    auto array = value.As<Napi::TypedArray>();
    auto* base = static_cast<uint8_t*>(array.ArrayBuffer().Data());
    return {base + array.ByteOffset(), array.ByteLength()};
  }
  if (value.IsDataView()) {
    auto view = value.As<Napi::DataView>();
    auto* base = static_cast<uint8_t*>(view.ArrayBuffer().Data());
    return {base + view.ByteOffset(), view.ByteLength()};
  }
  throw MakeTypeError(obj.Env(), std::string("The \"") + key +
                                     "\" option must be a Buffer, TypedArray or DataView");
}

Source SourceFromValue(Napi::Env env, const Napi::Value& value) {
  if (!value.IsObject() || value.IsArray()) {
    throw MakeTypeError(env, "Source must be an object with a \"name\" property");
  }
  auto obj = value.As<Napi::Object>();
  return Source{RequireString(obj, "name"), OptString(obj, "urlAddress")};
}

Napi::Object SourceToObject(Napi::Env env, const NDIlib_source_t& source) {
  auto obj = Napi::Object::New(env);
  obj.Set("name", Napi::String::New(env, source.p_ndi_name ? source.p_ndi_name : ""));
  if (source.p_url_address != nullptr) {
    obj.Set("urlAddress", Napi::String::New(env, source.p_url_address));
  }
  return obj;
}

size_t VideoFrameSize(NDIlib_FourCC_video_type_e fourCC, int yres, int lineStride) {
  if (yres <= 0 || lineStride <= 0) return 0;
  const size_t plane = static_cast<size_t>(lineStride) * static_cast<size_t>(yres);
  switch (fourCC) {
    case NDIlib_FourCC_video_type_UYVA:
      // UYVY plane followed by an 8 bpp alpha plane (half the UYVY stride).
      return plane + plane / 2;
    case NDIlib_FourCC_video_type_P216:
      return plane * 2;
    case NDIlib_FourCC_video_type_PA16:
      return plane * 3;
    case NDIlib_FourCC_video_type_YV12:
    case NDIlib_FourCC_video_type_I420:
    case NDIlib_FourCC_video_type_NV12:
      return plane + plane / 2;
    case NDIlib_FourCC_video_type_NA48:
    case NDIlib_FourCC_video_type_NA4G:
      return plane * 3;
    case NDIlib_FourCC_video_type_NB48:
    case NDIlib_FourCC_video_type_NB4G:
      return plane * 4;
    default:
      return plane;
  }
}

bool IsValidFourCC(int32_t value) {
  switch (static_cast<NDIlib_FourCC_video_type_e>(value)) {
    case NDIlib_FourCC_video_type_UYVY:
    case NDIlib_FourCC_video_type_UYVA:
    case NDIlib_FourCC_video_type_P216:
    case NDIlib_FourCC_video_type_PA16:
    case NDIlib_FourCC_video_type_YV12:
    case NDIlib_FourCC_video_type_I420:
    case NDIlib_FourCC_video_type_NV12:
    case NDIlib_FourCC_video_type_BGRA:
    case NDIlib_FourCC_video_type_BGRX:
    case NDIlib_FourCC_video_type_RGBA:
    case NDIlib_FourCC_video_type_RGBX:
    case NDIlib_FourCC_video_type_NA48:
    case NDIlib_FourCC_video_type_NB48:
    case NDIlib_FourCC_video_type_NA4G:
    case NDIlib_FourCC_video_type_NB4G:
      return true;
    default:
      return false;
  }
}

bool IsValidFrameFormat(int32_t value) {
  switch (static_cast<NDIlib_frame_format_type_e>(value)) {
    case NDIlib_frame_format_type_progressive:
    case NDIlib_frame_format_type_interleaved:
    case NDIlib_frame_format_type_field_0:
    case NDIlib_frame_format_type_field_1:
      return true;
    default:
      return false;
  }
}

PromiseWorker::PromiseWorker(Napi::Env env, const char* name)
    : Napi::AsyncWorker(env, name), deferred_(Napi::Promise::Deferred::New(env)) {}

PromiseWorker::PromiseWorker(const Napi::Object& owner, const char* name)
    : Napi::AsyncWorker(owner.Env(), name),
      deferred_(Napi::Promise::Deferred::New(owner.Env())),
      owner_(Napi::Persistent(owner)) {}

void PromiseWorker::Fail(const char* code, std::string message) {
  code_ = code;
  SetError(std::move(message));
}

void PromiseWorker::OnOK() {
  Napi::Env env = Env();
  Napi::HandleScope scope(env);
  try {
    deferred_.Resolve(Result(env));
  } catch (const Napi::Error& error) {
    deferred_.Reject(error.Value());
  }
  Done();
}

void PromiseWorker::OnError(const Napi::Error& error) {
  Napi::Env env = Env();
  Napi::HandleScope scope(env);
  auto value = error.Value();
  if (code_ != nullptr) value.Set("code", Napi::String::New(env, code_));
  deferred_.Reject(value);
  Done();
}

}  // namespace grandiose
