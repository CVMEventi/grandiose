# grandiose

Node.js bindings to the [NDI®](https://ndi.video/) 6 SDK: find NDI sources on the network, receive their video, audio and metadata, and publish your own.

```js
import { find, Receiver, ColorFormat } from 'grandiose'

const [source] = await find()
await using receiver = new Receiver({ source, colorFormat: ColorFormat.BGRX_BGRA })
const frame = await receiver.video()
console.log(frame.xres, frame.yres, frame.data.length)
```

Blocking NDI calls (sending and capturing frames, waiting for sources) run on the libuv thread pool and return promises, so they never block the event loop.

This is CVM Eventi's fork of [Streampunk's grandiose](https://github.com/Streampunk/grandiose), by way of the [rse](https://github.com/rse/grandiose), [danjenkins](https://github.com/danjenkins/grandiose) and [ianshade](https://github.com/ianshade/grandiose) forks. Version 1 rewrites the native code on node-addon-api, moves to NDI 6 and ESM, and changes the API; see [Migrating from 0.x](#migrating-from-0x).

## Requirements

- Node.js 26 or later to install and build. The compiled addon uses Node-API 9, so it also loads in Electron.
- A C++20 compiler and Python, as [node-gyp](https://github.com/nodejs/node-gyp#installation) needs.
- One of these platforms:

  | Platform | Architectures | Notes |
  | --- | --- | --- |
  | macOS 13 or later | x64, arm64 | |
  | Linux (glibc) | x64, arm64, arm, ia32 | Needs the Avahi client library: `apt install libavahi-client3` |
  | Windows | x64, ia32 | |

On other platforms the package installs without building, `isSupported()` returns `false`, and constructors throw an `ERR_NDI_UNSUPPORTED` error.

## Installation

```sh
npm install github:CVMEventi/grandiose
```

The install script downloads the NDI 6 SDK from ndi.video, accepts the [NDI SDK license](https://ndi.video/sdk/) on your behalf, keeps the headers and the runtime library this platform needs, and builds the addon. The runtime library and its license file are copied next to the addon in `build/Release`.

These environment variables change what it does:

| Variable | Effect |
| --- | --- |
| `NDI_SDK_DIR` | Use an NDI SDK that is already installed (the folder with `include/` and `lib/`) instead of downloading one. |
| `GRANDIOSE_CACHE_DIR` | Where downloads are cached. The default is the user cache directory. The macOS SDK is about 450 MB, so caching it in CI saves time. |
| `GRANDIOSE_SKIP_BUILD` | Prepare the SDK in `ndi/` but do not build. |

To rebuild for Electron, use [@electron/rebuild](https://github.com/electron/rebuild) as usual: the SDK is already in `ndi/`.

## API

Everything is available as named exports and on the default export.

### Finding sources

```js
import { find, Finder } from 'grandiose'

// Once: resolves when at least one source is found, or after the timeout.
const sources = await find({ timeout: 5000 })
// [{ name: 'STUDIO (Camera 1)', urlAddress: '192.168.1.20:5961' }, ...]

// Continuously:
await using finder = new Finder({ groups: ['public'], extraIPs: ['10.0.0.12'] })
while (await finder.wait(10000)) console.log(finder.sources())
```

`Finder` options: `showLocalSources` (default `true`), `groups` and `extraIPs` (a string or an array of strings). `find()` also takes `timeout` in milliseconds.

### Receiving

```js
import { Receiver, ColorFormat, Bandwidth, AudioFormat } from 'grandiose'

await using receiver = new Receiver({
  source,                              // from find(); can also be set later with connect()
  colorFormat: ColorFormat.UYVY_RGBA,  // default ColorFormat.Fastest
  bandwidth: Bandwidth.Highest,        // default
  allowVideoFields: true,              // default
  name: 'my receiver',
})

const video = await receiver.video(5000)  // timeout in ms, default 10000
const audio = await receiver.audio({ audioFormat: AudioFormat.Float32Interleaved }, 5000)
const metadata = await receiver.metadata(5000)
```

`video()`, `audio()` and `metadata()` reject with `ERR_NDI_TIMEOUT` when no frame of that type arrives in time, and with `ERR_NDI_CONNECTION_LOST` when the connection fails.

To handle every frame type in one loop, use `capture()`, which resolves `null` on timeout, or the `frames()` iterator:

```js
for await (const frame of receiver.frames({ audioFormat: AudioFormat.Int16Interleaved, referenceLevel: 20 })) {
  if (frame.type === 'video') render(frame)
  else if (frame.type === 'audio') play(frame)
}
```

Frames look like this. Timecodes and timestamps are `bigint`s in 100 ns units; `timestamp` is missing when the sender did not set one.

```js
{
  type: 'video', xres: 1920, yres: 1080, frameRateN: 30000, frameRateD: 1001,
  pictureAspectRatio: 1.777, fourCC: FourCC.UYVY, frameFormatType: FrameType.Progressive,
  lineStrideBytes: 3840, timecode: 0n, timestamp: 17977356046061310n,
  metadata: '<optional/>', data: <Buffer ...>
}
{
  type: 'audio', audioFormat: AudioFormat.Float32Planar, sampleRate: 48000, channels: 2, samples: 1602,
  channelStrideBytes: 6408,  // Float32Planar only
  referenceLevel: 20,        // Int16Interleaved only
  timecode: 0n, timestamp: 0n, data: <Buffer ...>
}
{ type: 'metadata', timecode: 0n, data: '<ndi_tally ... />' }
{ type: 'statusChange' }  // from capture() and frames() only
```

Video `data` covers every plane of planar formats (`I420`, `NV12`, `UYVA`, `P216`, `PA16`, ...).

Receivers also have `connect(source)` (or `connect()` to disconnect), `tally({ onProgram, onPreview })`, `sendMetadata(xml)` and `connections()`.

### Sending

```js
import { Sender, FourCC } from 'grandiose'

await using sender = new Sender({ name: 'My Output', clockVideo: true })
console.log(sender.sourceName)  // 'HOSTNAME (My Output)'

await sender.video({
  xres: 1280, yres: 720, fourCC: FourCC.BGRA,
  frameRateN: 30, frameRateD: 1,  // default 30000 / 1001
  data: pixels,                   // a Buffer, TypedArray or DataView
  // optional: lineStrideBytes, pictureAspectRatio, frameFormatType, timecode, metadata
})

await sender.audio({
  sampleRate: 48000, channels: 2, samples: 1600,
  data: samples,  // Float32Array, one block of `samples` floats per channel
})

sender.metadata('<my_metadata/>')
sender.connections()  // receivers connected now
sender.tally()        // { onProgram, onPreview, changed }
```

The frame's `data` is sent without copying: leave it unchanged until the promise settles. Frames are sent in the order `video()` (or `audio()`) was called, even when you do not await each one. `clockVideo` and `clockAudio` (default `false`) make sends wait so frames go out at the frame or sample rate.

### Routing

A `Routing` publishes a source that forwards another one, without receiving it:

```js
await using router = new Routing({ name: 'Program' })
router.change(source)
router.clear()
```

### Cleaning up

`Finder`, `Receiver`, `Sender` and `Routing` hold native NDI instances. Release them with `await x.destroy()`, or declare them with `await using` as above. `destroy()` waits for sends and captures in progress; after it is called, other methods throw `ERR_NDI_DESTROYED`. Instances that are garbage-collected are released too, but when that happens is up to the garbage collector.

### Other exports

- `isSupported()`: whether the addon loaded and NDI supports this CPU.
- `version()`: the NDI runtime version, such as `'NDI SDK APPLE ... 6.4.0.2'`, or `null`.
- Enums: `FourCC`, `FrameType`, `ColorFormat`, `Bandwidth`, `AudioFormat`.

### Errors

Errors carry a `code`: `ERR_INVALID_ARG_TYPE` or `ERR_INVALID_ARG_VALUE` for bad arguments (thrown synchronously), `ERR_NDI_TIMEOUT`, `ERR_NDI_CONNECTION_LOST`, `ERR_NDI_DESTROYED`, `ERR_NDI_CREATE_FAILED` and `ERR_NDI_UNSUPPORTED`.

## Migrating from 0.x

| 0.x | 1.x |
| --- | --- |
| `require('grandiose')` | `import` only (the package is ESM) |
| `initialize()` / `destroy()` | Not needed: NDI initializes when the module loads |
| `await grandiose.send(opts)` | `new Sender(opts)` |
| `await grandiose.receive(opts)` | `new Receiver(opts)` |
| `await grandiose.find(opts)`, then `.sources()` | `await find(opts)` returns the sources, or use `new Finder(opts)` |
| `await grandiose.routing(opts)` | `new Routing(opts)` |
| `receiver.data()` | `receiver.capture()` or `receiver.frames()` |
| `sender.sourcename()`, `routing.sourcename()` | `sourceName` property |
| `tally()` returned `on_program`, `on_preview` | `onProgram`, `onPreview` |
| Received `timecode` and `timestamp` as `[seconds, nanoseconds]` | `bigint` in 100 ns units, the same as sent |
| Audio `channelStrideInBytes`, `AudioFormat.Float32Separate` | `channelStrideBytes`, `AudioFormat.Float32Planar` |
| `ColorFormat.BGRX_BGRA_FLIPPED` (wrongly 200) | `ColorFormat.BGRX_BGRA_Flipped` (1000) |
| Sender audio frame `noChannels`, `noSamples`, `fourCC` | `channels`, `samples`; always 32-bit float planar |
| `embedded` property | Removed |

## Development

```sh
npm install         # downloads the SDK and builds
npm test            # node:test suite; loopback tests need local NDI discovery
npm run typecheck   # checks index.d.ts
```

Set `GRANDIOSE_SKIP_LOOPBACK=1` to skip the tests that send to and receive from a source on the same machine. Examples are in [`examples/`](examples).

NDI 6.4 hangs in `NDIlib_send_create` when one process holds about 75 or more senders and finders at the same time; this happens in the SDK itself, without grandiose.

## License

Apache-2.0; see [LICENSE](LICENSE). Copyright 2018 Streampunk Media Ltd., 2022 Dr. Ralf S. Engelschall, 2026 CVM Eventi.

The NDI SDK and runtime that the install script downloads are under the [NDI SDK license](https://ndi.video/sdk/), which applies to apps that ship them. NDI® is a registered trademark of Vizrt NDI AB.
