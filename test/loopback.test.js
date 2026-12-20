// Copyright 2026 CVM Eventi
// SPDX-License-Identifier: Apache-2.0
//
// Sends to and receives from a source on this machine. Needs local NDI
// discovery (mDNS); set GRANDIOSE_SKIP_LOOPBACK=1 where that is unavailable.

import assert from 'node:assert/strict'
import { after, before, describe, it } from 'node:test'

import { AudioFormat, ColorFormat, Finder, FourCC, FrameType, Receiver, Sender } from '../index.js'

const skip = process.env.GRANDIOSE_SKIP_LOOPBACK ? 'GRANDIOSE_SKIP_LOOPBACK is set' : false

async function discover(name, timeout = 15000) {
  await using finder = new Finder({ extraIPs: ['127.0.0.1'] })
  const deadline = Date.now() + timeout
  while (Date.now() < deadline) {
    const source = finder.sources().find((s) => s.name.endsWith(`(${name})`))
    if (source) return source
    await finder.wait(250)
  }
  throw new Error(`Source ${name} was not found`)
}

// Sends frames until stop() is called, so a receiver that connects late
// still gets one.
function pump(send, interval = 20) {
  let running = true
  const loop = (async () => {
    while (running) {
      await send()
      await new Promise((resolve) => setTimeout(resolve, interval))
    }
  })()
  return async () => {
    running = false
    await loop
  }
}

describe('loopback', { skip, timeout: 60000 }, () => {
  const name = `grandiose-loopback-${process.pid}`
  let sender
  let source

  before(async () => {
    sender = new Sender({ name })
    source = await discover(name)
  })

  after(async () => {
    await sender?.destroy()
  })

  it('receives video with its timing and metadata', async () => {
    await using receiver = new Receiver({ source, colorFormat: ColorFormat.BGRX_BGRA })
    assert.deepEqual(receiver.source, source)

    const xres = 64
    const yres = 32
    const data = Buffer.alloc(xres * yres * 4, 0x80)
    const stop = pump(() =>
      sender.video({
        xres, yres, fourCC: FourCC.BGRA, frameRateN: 50, frameRateD: 1,
        frameFormatType: FrameType.Progressive, timecode: 42_000_000_000n, metadata: '<frame n="1"/>', data,
      }),
    )
    try {
      const frame = await receiver.video(10000)
      assert.equal(frame.type, 'video')
      assert.equal(frame.xres, xres)
      assert.equal(frame.yres, yres)
      assert.equal(frame.frameRateN, 50)
      assert.equal(frame.frameRateD, 1)
      assert.ok([FourCC.BGRA, FourCC.BGRX].includes(frame.fourCC))
      assert.equal(frame.lineStrideBytes, xres * 4)
      assert.equal(frame.data.length, xres * yres * 4)
      assert.equal(frame.timecode, 42_000_000_000n)
      assert.equal(typeof frame.timestamp, 'bigint')
      assert.equal(frame.metadata, '<frame n="1"/>')
      assert.ok(sender.connections() >= 1)
    } finally {
      await stop()
    }
  })

  it('receives audio in each sample layout', async () => {
    await using receiver = new Receiver({ source })
    const channels = 2
    const samples = 480
    const planar = new Float32Array(channels * samples)
    for (let i = 0; i < samples; i++) {
      planar[i] = 0.25 // left
      planar[samples + i] = -0.5 // right
    }
    const stop = pump(() => sender.audio({ sampleRate: 48000, channels, samples, data: planar }), 10)
    try {
      const plain = await receiver.audio({}, 10000)
      assert.equal(plain.audioFormat, AudioFormat.Float32Planar)
      assert.equal(plain.sampleRate, 48000)
      assert.equal(plain.channels, channels)
      const stride = plain.channelStrideBytes / 4
      const floats = new Float32Array(plain.data.buffer, plain.data.byteOffset, plain.data.length / 4)
      assert.ok(Math.abs(floats[0] - 0.25) < 1e-3)
      assert.ok(Math.abs(floats[stride] + 0.5) < 1e-3)

      const interleaved = await receiver.audio({ audioFormat: AudioFormat.Float32Interleaved }, 10000)
      const ifloats = new Float32Array(interleaved.data.buffer, interleaved.data.byteOffset, interleaved.data.length / 4)
      assert.equal(ifloats.length, interleaved.samples * channels)
      assert.ok(Math.abs(ifloats[0] - 0.25) < 1e-3)
      assert.ok(Math.abs(ifloats[1] + 0.5) < 1e-3)

      const shorts = await receiver.audio({ audioFormat: AudioFormat.Int16Interleaved, referenceLevel: 0 }, 10000)
      assert.equal(shorts.referenceLevel, 0)
      assert.equal(shorts.data.length, shorts.samples * channels * 2)
    } finally {
      await stop()
    }
  })

  it('receives metadata', async () => {
    await using receiver = new Receiver({ source })
    const stop = pump(async () => sender.metadata('<ping/>'))
    try {
      const frame = await receiver.metadata(10000)
      assert.deepEqual([frame.type, frame.data], ['metadata', '<ping/>'])
      assert.equal(typeof frame.timecode, 'bigint')
    } finally {
      await stop()
    }
  })

  it('iterates over frames of every type', async () => {
    await using receiver = new Receiver({ source })
    const data = Buffer.alloc(16 * 16 * 2)
    const stop = pump(() => sender.video({ xres: 16, yres: 16, fourCC: FourCC.UYVY, data }))
    const seen = new Set()
    try {
      for await (const frame of receiver.frames({ timeout: 1000 })) {
        seen.add(frame.type)
        if (frame.type === 'video') break
      }
    } finally {
      await stop()
    }
    assert.ok(seen.has('video'))
  })

  it('sends video frames in the order they were submitted', async () => {
    await using receiver = new Receiver({ source, colorFormat: ColorFormat.BGRX_BGRA })
    const frame = (n) => ({
      xres: 16, yres: 16, fourCC: FourCC.BGRA, timecode: BigInt(n), data: Buffer.alloc(16 * 16 * 4),
    })
    // Warm the connection up, then submit a burst without awaiting each send.
    const stop = pump(() => sender.video(frame(0)))
    await receiver.video(10000)
    await stop()

    const burst = Array.from({ length: 20 }, (_, i) => sender.video(frame(i + 1)))
    // NDI may drop frames of an unclocked burst; the ones that arrive must
    // still be in order. Read until the last frame or a quiet second.
    const received = []
    for (;;) {
      let timecode
      try {
        ;({ timecode } = await receiver.video(1000))
      } catch (error) {
        if (error.code === 'ERR_NDI_TIMEOUT') break
        throw error
      }
      if (timecode > 0n) received.push(Number(timecode))
      if (timecode === 20n) break
    }
    await Promise.all(burst)
    assert.ok(received.length > 0, 'no frame of the burst arrived')
    assert.deepEqual(received, [...received].sort((a, b) => a - b))
  })

  it('switches source and reports tally to the sender', async () => {
    await using receiver = new Receiver()
    receiver.connect(source)
    assert.deepEqual(receiver.source, source)
    const stop = pump(() => sender.video({ xres: 16, yres: 16, fourCC: FourCC.UYVY, data: Buffer.alloc(512) }))
    try {
      await receiver.video(10000)
      receiver.tally({ onProgram: true })
      let tally = sender.tally()
      for (let i = 0; i < 50 && !tally.onProgram; i++) {
        await new Promise((resolve) => setTimeout(resolve, 100))
        tally = sender.tally()
      }
      assert.equal(tally.onProgram, true)
    } finally {
      await stop()
    }
    receiver.connect()
    assert.equal(receiver.source, undefined)
  })
})
