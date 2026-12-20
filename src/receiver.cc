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

#include "receiver.h"

#include <chrono>

namespace grandiose {

namespace {

constexpr uint32_t kDefaultTimeout = 10000;

bool IsValidColorFormat(int32_t value) {
  switch (static_cast<NDIlib_recv_color_format_e>(value)) {
    case NDIlib_recv_color_format_BGRX_BGRA:
    case NDIlib_recv_color_format_UYVY_BGRA:
    case NDIlib_recv_color_format_RGBX_RGBA:
    case NDIlib_recv_color_format_UYVY_RGBA:
    case NDIlib_recv_color_format_fastest:
    case NDIlib_recv_color_format_best:
    case NDIlib_recv_color_format_best_444:
#ifdef _WIN32
    case NDIlib_recv_color_format_BGRX_BGRA_flipped:
#endif
      return true;
    default:
      return false;
  }
}

bool IsValidBandwidth(int32_t value) {
  switch (static_cast<NDIlib_recv_bandwidth_e>(value)) {
    case NDIlib_recv_bandwidth_metadata_only:
    case NDIlib_recv_bandwidth_audio_only:
    case NDIlib_recv_bandwidth_lowest:
    case NDIlib_recv_bandwidth_highest:
    case NDIlib_recv_bandwidth_video_only_lowest:
    case NDIlib_recv_bandwidth_video_only_highest:
      return true;
    default:
      return false;
  }
}

struct CaptureOptions {
  bool video = false;
  bool audio = false;
  bool metadata = false;
  // Resolve with status changes and null on timeout instead of rejecting.
  bool any = false;
  AudioFormat audioFormat = AudioFormat::Float32Planar;
  int32_t referenceLevel = 20;
  uint32_t timeout = kDefaultTimeout;
};

void ReadAudioOptions(const Napi::Object& options, CaptureOptions& capture) {
  if (auto format = OptInt32(options, "audioFormat")) {
    if (*format < 0 || *format > 2) throw MakeRangeError(options.Env(), "Unknown audioFormat value");
    capture.audioFormat = static_cast<AudioFormat>(*format);
  }
  capture.referenceLevel = OptInt32(options, "referenceLevel").value_or(capture.referenceLevel);
}

class CaptureWorker : public OwnedWorker<Receiver, NDIlib_recv_instance_t> {
 public:
  CaptureWorker(grandiose::Receiver* owner, const CaptureOptions& options)
      : OwnedWorker(owner, "grandiose:Receiver.capture"), options_(options) {}

  // Frames go back to NDI before the owner is released: releasing it may
  // destroy the receiver they belong to.
  void Done() override {
    FreeFrames();
    OwnedWorker::Done();
  }

  void Execute() override {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(options_.timeout);

    for (;;) {
      auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
      uint32_t wait = left > 0 ? static_cast<uint32_t>(left) : 0;

      type_ = NDIlib_recv_capture_v2(handle_, options_.video ? &video_ : nullptr,
                                     options_.audio ? &audio_ : nullptr,
                                     options_.metadata ? &metadata_ : nullptr, wait);
      switch (type_) {
        case NDIlib_frame_type_video:
          return;
        case NDIlib_frame_type_audio:
          ConvertAudio();
          return;
        case NDIlib_frame_type_metadata:
          return;
        case NDIlib_frame_type_error:
          Fail(kErrConnectionLost, "The NDI connection was lost");
          return;
        case NDIlib_frame_type_status_change:
          if (options_.any) return;
          break;  // Keep waiting for the requested frame type.
        default:
          break;
      }
      if (wait == 0 || Clock::now() >= deadline) {
        type_ = NDIlib_frame_type_none;
        if (!options_.any) Fail(kErrTimeout, "No frame was received before the timeout");
        return;
      }
    }
  }

  Napi::Value Result(Napi::Env env) override {
    switch (type_) {
      case NDIlib_frame_type_video:
        return VideoResult(env);
      case NDIlib_frame_type_audio:
        return AudioResult(env);
      case NDIlib_frame_type_metadata:
        return MetadataResult(env);
      case NDIlib_frame_type_status_change: {
        auto result = Napi::Object::New(env);
        result.Set("type", "statusChange");
        return result;
      }
      default:
        return env.Null();
    }
  }

 private:
  void ConvertAudio() {
    const size_t count = static_cast<size_t>(audio_.no_samples) * audio_.no_channels;
    switch (options_.audioFormat) {
      case AudioFormat::Float32Interleaved: {
        floats_.resize(count);
        NDIlib_audio_frame_interleaved_32f_t out;
        out.p_data = floats_.data();
        NDIlib_util_audio_to_interleaved_32f_v2(&audio_, &out);
        break;
      }
      case AudioFormat::Int16Interleaved: {
        shorts_.resize(count);
        NDIlib_audio_frame_interleaved_16s_t out;
        out.reference_level = options_.referenceLevel;
        out.p_data = shorts_.data();
        NDIlib_util_audio_to_interleaved_16s_v2(&audio_, &out);
        break;
      }
      case AudioFormat::Float32Planar:
        break;
    }
  }

  static void SetTiming(Napi::Env env, Napi::Object& result, int64_t timecode, int64_t timestamp) {
    result.Set("timecode", ToBigInt(env, timecode));
    if (timestamp != NDIlib_recv_timestamp_undefined) result.Set("timestamp", ToBigInt(env, timestamp));
  }

  static void SetMetadata(Napi::Env env, Napi::Object& result, const char* metadata) {
    if (metadata != nullptr) result.Set("metadata", Napi::String::New(env, metadata));
  }

  Napi::Value VideoResult(Napi::Env env) {
    auto result = Napi::Object::New(env);
    result.Set("type", "video");
    result.Set("xres", video_.xres);
    result.Set("yres", video_.yres);
    result.Set("frameRateN", video_.frame_rate_N);
    result.Set("frameRateD", video_.frame_rate_D);
    result.Set("pictureAspectRatio", static_cast<double>(video_.picture_aspect_ratio));
    result.Set("fourCC", static_cast<double>(video_.FourCC));
    result.Set("frameFormatType", static_cast<double>(video_.frame_format_type));
    result.Set("lineStrideBytes", video_.line_stride_in_bytes);
    SetTiming(env, result, video_.timecode, video_.timestamp);
    SetMetadata(env, result, video_.p_metadata);

    size_t size = VideoFrameSize(video_.FourCC, video_.yres, video_.line_stride_in_bytes);
    result.Set("data", Napi::Buffer<uint8_t>::Copy(env, video_.p_data, size));
    FreeFrames();
    return result;
  }

  Napi::Value AudioResult(Napi::Env env) {
    auto result = Napi::Object::New(env);
    result.Set("type", "audio");
    result.Set("audioFormat", static_cast<int32_t>(options_.audioFormat));
    result.Set("sampleRate", audio_.sample_rate);
    result.Set("channels", audio_.no_channels);
    result.Set("samples", audio_.no_samples);
    SetTiming(env, result, audio_.timecode, audio_.timestamp);
    SetMetadata(env, result, audio_.p_metadata);

    Napi::Buffer<uint8_t> data;
    switch (options_.audioFormat) {
      case AudioFormat::Float32Interleaved:
        data = Napi::Buffer<uint8_t>::Copy(env, reinterpret_cast<uint8_t*>(floats_.data()),
                                           floats_.size() * sizeof(float));
        break;
      case AudioFormat::Int16Interleaved:
        result.Set("referenceLevel", options_.referenceLevel);
        data = Napi::Buffer<uint8_t>::Copy(env, reinterpret_cast<uint8_t*>(shorts_.data()),
                                           shorts_.size() * sizeof(int16_t));
        break;
      case AudioFormat::Float32Planar:
        result.Set("channelStrideBytes", audio_.channel_stride_in_bytes);
        data = Napi::Buffer<uint8_t>::Copy(
            env, reinterpret_cast<uint8_t*>(audio_.p_data),
            static_cast<size_t>(audio_.channel_stride_in_bytes) * audio_.no_channels);
        break;
    }
    result.Set("data", data);
    FreeFrames();
    return result;
  }

  Napi::Value MetadataResult(Napi::Env env) {
    auto result = Napi::Object::New(env);
    result.Set("type", "metadata");
    result.Set("timecode", ToBigInt(env, metadata_.timecode));
    result.Set("data", Napi::String::New(env, metadata_.p_data ? metadata_.p_data : ""));
    FreeFrames();
    return result;
  }

  // Returns the captured frame to NDI. The owner, and so its instance, is
  // alive for as long as this worker is.
  void FreeFrames() {
    switch (type_) {
      case NDIlib_frame_type_video:
        NDIlib_recv_free_video_v2(handle_, &video_);
        break;
      case NDIlib_frame_type_audio:
        NDIlib_recv_free_audio_v2(handle_, &audio_);
        break;
      case NDIlib_frame_type_metadata:
        NDIlib_recv_free_metadata(handle_, &metadata_);
        break;
      default:
        break;
    }
    type_ = NDIlib_frame_type_none;
  }

  CaptureOptions options_;
  NDIlib_frame_type_e type_ = NDIlib_frame_type_none;
  NDIlib_video_frame_v2_t video_;
  NDIlib_audio_frame_v2_t audio_;
  NDIlib_metadata_frame_t metadata_;
  std::vector<float> floats_;
  std::vector<int16_t> shorts_;
};

}  // namespace

Napi::Function Receiver::Init(Napi::Env env) {
  return DefineClass(env, kClassName,
                     {
                         InstanceMethod<&Receiver::Video>("video"),
                         InstanceMethod<&Receiver::Audio>("audio"),
                         InstanceMethod<&Receiver::Metadata>("metadata"),
                         InstanceMethod<&Receiver::Capture>("capture"),
                         InstanceMethod<&Receiver::Connect>("connect"),
                         InstanceMethod<&Receiver::SetTally>("tally"),
                         InstanceMethod<&Receiver::SendMetadata>("sendMetadata"),
                         InstanceMethod<&Receiver::Connections>("connections"),
                         InstanceMethod("destroy", &Receiver::Destroy),
                         InstanceAccessor("destroyed", &Receiver::Destroyed, nullptr),
                         InstanceAccessor<&Receiver::SourceValue>("source"),
                         InstanceAccessor<&Receiver::Name>("name"),
                         InstanceAccessor<&Receiver::ColorFormat>("colorFormat"),
                         InstanceAccessor<&Receiver::Bandwidth>("bandwidth"),
                         InstanceAccessor<&Receiver::AllowVideoFields>("allowVideoFields"),
                     });
}

Receiver::Receiver(const Napi::CallbackInfo& info) : NdiObject(info) {
  Napi::Env env = info.Env();
  EnsureInitialized(env);
  auto options = OptionsArg(info, 0, "Receiver options", true);

  Napi::Value source = options.Get("source");
  if (!source.IsUndefined() && !source.IsNull()) source_ = SourceFromValue(env, source);
  name_ = OptString(options, "name");

  if (auto value = OptInt32(options, "colorFormat")) {
    if (!IsValidColorFormat(*value)) throw MakeRangeError(env, "Unknown colorFormat value");
    colorFormat_ = static_cast<NDIlib_recv_color_format_e>(*value);
  }
  if (auto value = OptInt32(options, "bandwidth")) {
    if (!IsValidBandwidth(*value)) throw MakeRangeError(env, "Unknown bandwidth value");
    bandwidth_ = static_cast<NDIlib_recv_bandwidth_e>(*value);
  }
  allowVideoFields_ = OptBool(options, "allowVideoFields").value_or(true);

  NDIlib_recv_create_v3_t config;
  NDIlib_source_t native;
  if (source_) native = source_->ToNative();
  config.source_to_connect_to = native;
  config.color_format = colorFormat_;
  config.bandwidth = bandwidth_;
  config.allow_video_fields = allowVideoFields_;
  config.p_ndi_recv_name = name_ ? name_->c_str() : nullptr;

  auto handle = NDIlib_recv_create_v3(&config);
  if (handle == nullptr) throw MakeError(env, kErrCreate, "Failed to create the NDI receiver");
  SetHandle(handle);
}

Napi::Value Receiver::Video(const Napi::CallbackInfo& info) {
  CaptureOptions options;
  options.video = true;
  options.timeout = TimeoutArg(info[0], kDefaultTimeout);
  return StartWorker<CaptureWorker>(this, options);
}

Napi::Value Receiver::Audio(const Napi::CallbackInfo& info) {
  CaptureOptions options;
  options.audio = true;
  ReadAudioOptions(OptionsArg(info, 0, "Audio options", true), options);
  options.timeout = TimeoutArg(info[1], kDefaultTimeout);
  return StartWorker<CaptureWorker>(this, options);
}

Napi::Value Receiver::Metadata(const Napi::CallbackInfo& info) {
  CaptureOptions options;
  options.metadata = true;
  options.timeout = TimeoutArg(info[0], kDefaultTimeout);
  return StartWorker<CaptureWorker>(this, options);
}

Napi::Value Receiver::Capture(const Napi::CallbackInfo& info) {
  auto object = OptionsArg(info, 0, "Capture options", true);
  CaptureOptions options;
  options.video = options.audio = options.metadata = options.any = true;
  ReadAudioOptions(object, options);
  options.timeout = TimeoutArg(object.Get("timeout"), kDefaultTimeout);
  return StartWorker<CaptureWorker>(this, options);
}

void Receiver::Connect(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  auto handle = Get(env);
  if (info[0].IsUndefined() || info[0].IsNull()) {
    NDIlib_recv_connect(handle, nullptr);
    source_.reset();
    return;
  }
  Source source = SourceFromValue(env, info[0]);
  NDIlib_source_t native = source.ToNative();
  NDIlib_recv_connect(handle, &native);
  source_ = std::move(source);
}

void Receiver::SetTally(const Napi::CallbackInfo& info) {
  auto options = OptionsArg(info, 0, "Tally");
  NDIlib_tally_t tally;
  tally.on_program = OptBool(options, "onProgram").value_or(false);
  tally.on_preview = OptBool(options, "onPreview").value_or(false);
  NDIlib_recv_set_tally(Get(info.Env()), &tally);
}

void Receiver::SendMetadata(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  if (!info[0].IsString()) throw MakeTypeError(env, "Metadata must be a string");
  std::string data = info[0].As<Napi::String>().Utf8Value();

  NDIlib_metadata_frame_t frame;
  frame.length = static_cast<int>(data.size() + 1);
  frame.timecode = NDIlib_send_timecode_synthesize;
  frame.p_data = data.data();
  NDIlib_recv_send_metadata(Get(env), &frame);
}

Napi::Value Receiver::Connections(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), NDIlib_recv_get_no_connections(Get(info.Env())));
}

Napi::Value Receiver::SourceValue(const Napi::CallbackInfo& info) {
  if (!source_) return info.Env().Undefined();
  NDIlib_source_t native = source_->ToNative();
  return SourceToObject(info.Env(), native);
}

Napi::Value Receiver::Name(const Napi::CallbackInfo& info) {
  return name_ ? Napi::String::New(info.Env(), *name_) : info.Env().Undefined();
}

Napi::Value Receiver::ColorFormat(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), colorFormat_);
}

Napi::Value Receiver::Bandwidth(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), bandwidth_);
}

Napi::Value Receiver::AllowVideoFields(const Napi::CallbackInfo& info) {
  return Napi::Boolean::New(info.Env(), allowVideoFields_);
}

}  // namespace grandiose
