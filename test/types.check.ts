// Copyright 2026 CVM Eventi
// SPDX-License-Identifier: Apache-2.0
//
// Compile-only checks of index.d.ts (npm run typecheck).

import grandiose, {
  AudioFormat, ColorFormat, FourCC, FrameType, Receiver, Sender,
  type Frame, type VideoFrame, type VideoFrameInput,
} from '../index.js'

export async function usage(): Promise<void> {
  await using sender = new Sender({ name: 'types', groups: ['a'], clockVideo: true })
  const input: VideoFrameInput = {
    xres: 2, yres: 2, fourCC: FourCC.BGRA, frameFormatType: FrameType.Progressive,
    timecode: 1n, data: new Uint8Array(16),
  }
  await sender.video(input)
  await sender.audio({ sampleRate: 48000, channels: 1, samples: 4, data: new Float32Array(4) })
  sender.metadata('<x/>', 0)
  const count: number = sender.connections()
  void count

  await using receiver = new Receiver({ colorFormat: ColorFormat.BGRX_BGRA })
  const video: VideoFrame = await receiver.video(100)
  const timecode: bigint = video.timecode
  void timecode
  const audio = await receiver.audio({ audioFormat: AudioFormat.Int16Interleaved })
  void audio.referenceLevel

  for await (const frame of receiver.frames({ timeout: 100 })) {
    const f: Frame = frame
    if (f.type === 'metadata') f.data.toUpperCase()
  }

  const sources = await grandiose.find({ extraIPs: ['10.0.0.1'] })
  receiver.connect(sources[0])

  // @ts-expect-error a sender needs a name
  new Sender({})
  // @ts-expect-error FourCC values are not arbitrary strings
  input.fourCC = 'BGRA'
}
