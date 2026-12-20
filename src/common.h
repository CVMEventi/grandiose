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

#include <napi.h>
#include <Processing.NDI.Lib.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace grandiose {

// Error codes attached to the `code` property of rejected or thrown errors.
inline constexpr const char* kErrInvalidArg = "ERR_INVALID_ARG_TYPE";
inline constexpr const char* kErrInvalidValue = "ERR_INVALID_ARG_VALUE";
inline constexpr const char* kErrDestroyed = "ERR_NDI_DESTROYED";
inline constexpr const char* kErrCreate = "ERR_NDI_CREATE_FAILED";
inline constexpr const char* kErrTimeout = "ERR_NDI_TIMEOUT";
inline constexpr const char* kErrConnectionLost = "ERR_NDI_CONNECTION_LOST";
inline constexpr const char* kErrUnsupported = "ERR_NDI_UNSUPPORTED";

// Builds an Error with a `code` property.
Napi::Error MakeError(Napi::Env env, const char* code, const std::string& message);
Napi::Error MakeTypeError(Napi::Env env, const std::string& message);
Napi::Error MakeRangeError(Napi::Env env, const std::string& message);

// Throws unless NDIlib_initialize() succeeded when the module was loaded.
void EnsureInitialized(Napi::Env env);
void SetInitialized(bool ok);

// --- Argument helpers ------------------------------------------------------

// Returns info[index] as an options object, or an empty object when it is
// undefined and `optional` is set.
Napi::Object OptionsArg(const Napi::CallbackInfo& info, size_t index, const char* what,
                        bool optional = false);

std::optional<std::string> OptString(const Napi::Object& obj, const char* key);
std::string RequireString(const Napi::Object& obj, const char* key);
std::optional<bool> OptBool(const Napi::Object& obj, const char* key);
std::optional<int32_t> OptInt32(const Napi::Object& obj, const char* key);
int32_t RequireInt32(const Napi::Object& obj, const char* key);
std::optional<double> OptNumber(const Napi::Object& obj, const char* key);

// Reads a timeout in milliseconds from a number argument.
uint32_t TimeoutArg(const Napi::Value& value, uint32_t fallback);

// Reads a timecode (number or bigint, in 100 ns units). Missing values map to
// NDIlib_send_timecode_synthesize.
int64_t OptTimecode(const Napi::Object& obj, const char* key);

// Converts a 64-bit NDI timecode or timestamp to a BigInt.
Napi::Value ToBigInt(Napi::Env env, int64_t value);

// A view on the bytes of a Buffer, TypedArray or DataView.
struct ByteView {
  uint8_t* data = nullptr;
  size_t length = 0;
};
ByteView RequireBytes(const Napi::Object& obj, const char* key);

// --- Sources ---------------------------------------------------------------

// An NDI source description that owns its strings.
struct Source {
  std::string name;
  std::optional<std::string> urlAddress;

  NDIlib_source_t ToNative() const {
    NDIlib_source_t source;
    source.p_ndi_name = name.c_str();
    source.p_url_address = urlAddress ? urlAddress->c_str() : nullptr;
    return source;
  }
};

Source SourceFromValue(Napi::Env env, const Napi::Value& value);
Napi::Object SourceToObject(Napi::Env env, const NDIlib_source_t& source);

// --- Frame layout ----------------------------------------------------------

// Size in bytes of a video frame's data, accounting for planar formats.
size_t VideoFrameSize(NDIlib_FourCC_video_type_e fourCC, int yres, int lineStride);

bool IsValidFourCC(int32_t value);
bool IsValidFrameFormat(int32_t value);

// --- Async work ------------------------------------------------------------

// Runs work items on the thread pool one at a time, in the order their
// tickets were taken on the JS thread. libuv starts queued work in FIFO
// order, so a ticket's predecessor has always started before it waits.
class Sequencer {
 public:
  uint64_t Take() { return next_++; }  // JS thread only

  template <typename Fn>
  void Run(uint64_t ticket, Fn&& fn) {
    std::unique_lock<std::mutex> lock(mutex_);
    ready_.wait(lock, [&] { return serving_ == ticket; });
    lock.unlock();
    fn();
    lock.lock();
    serving_++;
    lock.unlock();
    ready_.notify_all();
  }

 private:
  uint64_t next_ = 0;
  uint64_t serving_ = 0;
  std::mutex mutex_;
  std::condition_variable ready_;
};

// An AsyncWorker that settles a promise. Subclasses do their blocking NDI
// call in Execute() and build the resolution value in Result().
class PromiseWorker : public Napi::AsyncWorker {
 public:
  Napi::Promise Promise() { return deferred_.Promise(); }

 protected:
  PromiseWorker(Napi::Env env, const char* name);
  PromiseWorker(const Napi::Object& owner, const char* name);

  // Reports a failure from Execute(); the promise is rejected with `code`.
  void Fail(const char* code, std::string message);

  virtual Napi::Value Result(Napi::Env env) = 0;
  // Runs on the JS thread after the promise has been settled.
  virtual void Done() {}

 private:
  void OnOK() final;
  void OnError(const Napi::Error& error) final;

  Napi::Promise::Deferred deferred_;
  // Keeps the object whose native instance the work uses from being collected.
  Napi::ObjectReference owner_;
  const char* code_ = nullptr;
};

// Base for classes that own an NDI instance. Asynchronous operations hold
// the instance with Begin()/End(); destroy() waits until none are running
// before handing the instance to Derived::Release().
template <typename Derived, typename Handle>
class NdiObject : public Napi::ObjectWrap<Derived> {
 public:
  explicit NdiObject(const Napi::CallbackInfo& info) : Napi::ObjectWrap<Derived>(info) {}

  ~NdiObject() override {
    // Pending workers keep the JS object alive, so nothing can be running.
    if (handle_ != nullptr) Derived::Release(handle_);
  }

  // Marks the start of an asynchronous operation and returns the handle.
  Handle Begin(Napi::Env env) {
    Handle handle = Get(env);
    ++pending_;
    return handle;
  }

  void End() {
    if (--pending_ == 0 && closing_) Close();
  }

 protected:
  Handle Get(Napi::Env env) const {
    if (handle_ == nullptr || closing_) {
      throw MakeError(env, kErrDestroyed, std::string(Derived::kClassName) + " has been destroyed");
    }
    return handle_;
  }

  void SetHandle(Handle handle) { handle_ = handle; }
  bool IsOpen() const { return handle_ != nullptr && !closing_; }

  Napi::Value Destroy(const Napi::CallbackInfo& info) {
    auto deferred = Napi::Promise::Deferred::New(info.Env());
    if (handle_ == nullptr) {
      deferred.Resolve(info.Env().Undefined());
      return deferred.Promise();
    }
    waiters_.push_back(deferred);
    closing_ = true;
    if (pending_ == 0) Close();
    return deferred.Promise();
  }

  Napi::Value Destroyed(const Napi::CallbackInfo& info) {
    return Napi::Boolean::New(info.Env(), !IsOpen());
  }

 private:
  void Close() {
    if (handle_ != nullptr) {
      Derived::Release(handle_);
      handle_ = nullptr;
    }
    auto waiters = std::move(waiters_);
    for (auto& waiter : waiters) waiter.Resolve(waiter.Env().Undefined());
  }

  Handle handle_ = nullptr;
  bool closing_ = false;
  int pending_ = 0;
  std::vector<Napi::Promise::Deferred> waiters_;
};

// A PromiseWorker bound to an NdiObject: keeps the owner alive and its
// instance checked out for the duration of the work.
template <typename Owner, typename Handle>
class OwnedWorker : public PromiseWorker {
 public:
  // Checks the instance out and queues the work. Call it once the worker is
  // fully constructed, so a constructor that throws leaves nothing pending.
  Napi::Promise Start() {
    handle_ = owner_->Begin(Env());
    BeforeQueue();
    Queue();
    return Promise();
  }

 protected:
  OwnedWorker(Owner* owner, const char* name) : PromiseWorker(owner->Value(), name), owner_(owner) {}

  virtual void BeforeQueue() {}
  void Done() override { owner_->End(); }

  Owner* owner_;
  Handle handle_ = nullptr;
};

// Creates a worker and starts it; frees it if construction or start throws.
template <typename Worker, typename... Args>
Napi::Promise StartWorker(Args&&... args) {
  auto* worker = new Worker(std::forward<Args>(args)...);
  try {
    return worker->Start();
  } catch (...) {
    delete worker;
    throw;
  }
}

}  // namespace grandiose
