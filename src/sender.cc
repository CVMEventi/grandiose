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

#include "sender.h"

namespace grandiose {

namespace {

// Bytes per row of the first plane when the caller gives no stride.
int DefaultLineStride(NDIlib_FourCC_video_type_e fourCC, int xres) {
  switch (fourCC) {
    case NDIlib_FourCC_video_type_BGRA:
    case NDIlib_FourCC_video_type_BGRX:
    case NDIlib_FourCC_video_type_RGBA:
    case NDIlib_FourCC_video_type_RGBX:
      return xres * 4;
    case NDIlib_FourCC_video_type_YV12:
    case NDIlib_FourCC_video_type_I420:
    case NDIlib_FourCC_video_type_NV12:
    case NDIlib_FourCC_video_type_NA48:
    case NDIlib_FourCC_video_type_NB48:
      return xres;
    default:  // UYVY, UYVA, P216, PA16, NA4G, NB4G
      return xres * 2;
  }
}

// Holds the JS object that owns the frame data while the frame is sent.
class FrameWorker : public OwnedWorker<Sender, NDIlib_send_instance_t> {
 protected:
  FrameWorker(Sender* owner, const char* name, const Napi::Object& frame, Sequencer& queue)
      : OwnedWorker(owner, name), queue_(queue), data_(Napi::Persistent(frame)) {}

  // Taken only once the frame has been validated, so no ticket is skipped.
  void BeforeQueue() override { ticket_ = queue_.Take(); }

  void Execute() override {
    queue_.Run(ticket_, [this] { Send(); });
  }

  virtual void Send() = 0;

  Napi::Value Result(Napi::Env env) override { return env.Undefined(); }

  std::optional<std::string> metadata_;

 private:
  Sequencer& queue_;
  uint64_t ticket_ = 0;
  Napi::ObjectReference data_;
};

class VideoWorker : public FrameWorker {
 public:
  VideoWorker(Sender* owner, const Napi::Object& frame)
      : FrameWorker(owner, "grandiose:Sender.video", frame, owner->videoQueue) {
    Napi::Env env = frame.Env();

    int32_t fourCC = RequireInt32(frame, "fourCC");
    if (!IsValidFourCC(fourCC)) throw MakeRangeError(env, "Unknown video fourCC value");
    frame_.FourCC = static_cast<NDIlib_FourCC_video_type_e>(fourCC);

    frame_.xres = RequireInt32(frame, "xres");
    frame_.yres = RequireInt32(frame, "yres");
    if (frame_.xres <= 0 || frame_.yres <= 0) {
      throw MakeRangeError(env, "Video frame dimensions must be positive");
    }

    frame_.frame_rate_N = OptInt32(frame, "frameRateN").value_or(30000);
    frame_.frame_rate_D = OptInt32(frame, "frameRateD").value_or(1001);
    if (frame_.frame_rate_N <= 0 || frame_.frame_rate_D <= 0) {
      throw MakeRangeError(env, "Frame rate must be positive");
    }

    frame_.picture_aspect_ratio = static_cast<float>(OptNumber(frame, "pictureAspectRatio").value_or(0));

    int32_t format = OptInt32(frame, "frameFormatType").value_or(NDIlib_frame_format_type_progressive);
    if (!IsValidFrameFormat(format)) throw MakeRangeError(env, "Unknown frameFormatType value");
    frame_.frame_format_type = static_cast<NDIlib_frame_format_type_e>(format);

    frame_.timecode = OptTimecode(frame, "timecode");
    frame_.line_stride_in_bytes =
        OptInt32(frame, "lineStrideBytes").value_or(DefaultLineStride(frame_.FourCC, frame_.xres));
    if (frame_.line_stride_in_bytes <= 0) throw MakeRangeError(env, "lineStrideBytes must be positive");

    auto bytes = RequireBytes(frame, "data");
    size_t needed = VideoFrameSize(frame_.FourCC, frame_.yres, frame_.line_stride_in_bytes);
    if (bytes.length < needed) {
      throw MakeRangeError(env, "Video data is " + std::to_string(bytes.length) + " bytes; the frame needs " +
                                    std::to_string(needed));
    }
    frame_.p_data = bytes.data;

    metadata_ = OptString(frame, "metadata");
    frame_.p_metadata = metadata_ ? metadata_->c_str() : nullptr;
  }

 private:
  void Send() override { NDIlib_send_send_video_v2(handle_, &frame_); }

  NDIlib_video_frame_v2_t frame_;
};

class AudioWorker : public FrameWorker {
 public:
  AudioWorker(Sender* owner, const Napi::Object& frame)
      : FrameWorker(owner, "grandiose:Sender.audio", frame, owner->audioQueue) {
    Napi::Env env = frame.Env();

    frame_.sample_rate = RequireInt32(frame, "sampleRate");
    frame_.no_channels = RequireInt32(frame, "channels");
    frame_.no_samples = RequireInt32(frame, "samples");
    if (frame_.sample_rate <= 0 || frame_.no_channels <= 0 || frame_.no_samples <= 0) {
      throw MakeRangeError(env, "sampleRate, channels and samples must be positive");
    }

    frame_.FourCC = NDIlib_FourCC_audio_type_FLTP;
    frame_.timecode = OptTimecode(frame, "timecode");
    frame_.channel_stride_in_bytes =
        OptInt32(frame, "channelStrideBytes").value_or(frame_.no_samples * static_cast<int>(sizeof(float)));
    if (frame_.channel_stride_in_bytes < frame_.no_samples * static_cast<int>(sizeof(float))) {
      throw MakeRangeError(env, "channelStrideBytes is smaller than samples * 4");
    }

    auto bytes = RequireBytes(frame, "data");
    size_t needed = static_cast<size_t>(frame_.channel_stride_in_bytes) * frame_.no_channels;
    if (bytes.length < needed) {
      throw MakeRangeError(env, "Audio data is " + std::to_string(bytes.length) + " bytes; the frame needs " +
                                    std::to_string(needed));
    }
    frame_.p_data = bytes.data;

    metadata_ = OptString(frame, "metadata");
    frame_.p_metadata = metadata_ ? metadata_->c_str() : nullptr;
  }

 private:
  void Send() override { NDIlib_send_send_audio_v3(handle_, &frame_); }

  NDIlib_audio_frame_v3_t frame_;
};

}  // namespace

Napi::Function Sender::Init(Napi::Env env) {
  return DefineClass(env, kClassName,
                     {
                         InstanceMethod<&Sender::Video>("video"),
                         InstanceMethod<&Sender::Audio>("audio"),
                         InstanceMethod<&Sender::Metadata>("metadata"),
                         InstanceMethod<&Sender::Connections>("connections"),
                         InstanceMethod<&Sender::Tally>("tally"),
                         InstanceMethod("destroy", &Sender::Destroy),
                         InstanceAccessor("destroyed", &Sender::Destroyed, nullptr),
                         InstanceAccessor<&Sender::Name>("name"),
                         InstanceAccessor<&Sender::Groups>("groups"),
                         InstanceAccessor<&Sender::SourceName>("sourceName"),
                         InstanceAccessor<&Sender::ClockVideo>("clockVideo"),
                         InstanceAccessor<&Sender::ClockAudio>("clockAudio"),
                     });
}

Sender::Sender(const Napi::CallbackInfo& info) : NdiObject(info) {
  Napi::Env env = info.Env();
  EnsureInitialized(env);
  auto options = OptionsArg(info, 0, "Sender options");

  name_ = RequireString(options, "name");
  groups_ = OptString(options, "groups");
  clockVideo_ = OptBool(options, "clockVideo").value_or(false);
  clockAudio_ = OptBool(options, "clockAudio").value_or(false);

  NDIlib_send_create_t config;
  config.p_ndi_name = name_.c_str();
  config.p_groups = groups_ ? groups_->c_str() : nullptr;
  config.clock_video = clockVideo_;
  config.clock_audio = clockAudio_;

  auto handle = NDIlib_send_create(&config);
  if (handle == nullptr) throw MakeError(env, kErrCreate, "Failed to create the NDI sender");
  SetHandle(handle);
}

Napi::Value Sender::Video(const Napi::CallbackInfo& info) {
  return StartWorker<VideoWorker>(this, OptionsArg(info, 0, "Video frame"));
}

Napi::Value Sender::Audio(const Napi::CallbackInfo& info) {
  return StartWorker<AudioWorker>(this, OptionsArg(info, 0, "Audio frame"));
}

void Sender::Metadata(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  if (!info[0].IsString()) throw MakeTypeError(env, "Metadata must be a string");
  std::string data = info[0].As<Napi::String>().Utf8Value();

  NDIlib_metadata_frame_t frame;
  frame.length = static_cast<int>(data.size() + 1);
  frame.timecode = NDIlib_send_timecode_synthesize;
  if (info.Length() > 1 && !info[1].IsUndefined()) {
    auto wrapper = Napi::Object::New(env);
    wrapper.Set("timecode", info[1]);
    frame.timecode = OptTimecode(wrapper, "timecode");
  }
  frame.p_data = data.data();
  NDIlib_send_send_metadata(Get(env), &frame);
}

Napi::Value Sender::Connections(const Napi::CallbackInfo& info) {
  return Napi::Number::New(info.Env(), NDIlib_send_get_no_connections(Get(info.Env()), 0));
}

Napi::Value Sender::Tally(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  NDIlib_tally_t tally;
  bool changed = NDIlib_send_get_tally(Get(env), &tally, 0);

  auto result = Napi::Object::New(env);
  result.Set("onProgram", Napi::Boolean::New(env, tally.on_program));
  result.Set("onPreview", Napi::Boolean::New(env, tally.on_preview));
  result.Set("changed", Napi::Boolean::New(env, changed));
  return result;
}

Napi::Value Sender::Name(const Napi::CallbackInfo& info) { return Napi::String::New(info.Env(), name_); }

Napi::Value Sender::Groups(const Napi::CallbackInfo& info) {
  return groups_ ? Napi::String::New(info.Env(), *groups_) : info.Env().Undefined();
}

Napi::Value Sender::SourceName(const Napi::CallbackInfo& info) {
  const NDIlib_source_t* source = NDIlib_send_get_source_name(Get(info.Env()));
  if (source == nullptr || source->p_ndi_name == nullptr) return info.Env().Undefined();
  return Napi::String::New(info.Env(), source->p_ndi_name);
}

Napi::Value Sender::ClockVideo(const Napi::CallbackInfo& info) { return Napi::Boolean::New(info.Env(), clockVideo_); }

Napi::Value Sender::ClockAudio(const Napi::CallbackInfo& info) { return Napi::Boolean::New(info.Env(), clockAudio_); }

}  // namespace grandiose
