// Copyright 2026 CVM Eventi
// SPDX-License-Identifier: Apache-2.0

import assert from 'node:assert/strict'
import { describe, it } from 'node:test'

import grandiose, {
  AudioFormat,
  Bandwidth,
  ColorFormat,
  Finder,
  FourCC,
  FrameType,
  Receiver,
  Routing,
  Sender,
  isSupported,
  version,
} from '../index.js'

let counter = 0
const uniqueName = () => `grandiose-api-${process.pid}-${counter++}`

describe('module', () => {
  it('loads the native addon and NDI 6', () => {
    assert.equal(isSupported(), true)
    assert.match(version(), /\b6\.\d+\.\d+/)
  })

  it('exports the same API as named and default exports', () => {
    for (const [key, value] of Object.entries(grandiose)) {
      assert.ok(value, `${key} is set`)
    }
    assert.equal(grandiose.Sender, Sender)
  })

  it('defines FourCC codes the way the NDI SDK does', () => {
    const code = (s) => Buffer.from(s, 'latin1').readUInt32LE(0)
    for (const [name, value] of Object.entries(FourCC)) assert.equal(value, code(name), name)
  })

  it('freezes the enums', () => {
    for (const e of [FourCC, FrameType, ColorFormat, Bandwidth, AudioFormat]) assert.ok(Object.isFrozen(e))
  })
})

describe('argument validation', () => {
  it('requires a sender name', () => {
    assert.throws(() => new Sender(), { name: 'TypeError', code: 'ERR_INVALID_ARG_TYPE' })
    assert.throws(() => new Sender({}), { code: 'ERR_INVALID_ARG_TYPE' })
    assert.throws(() => new Sender({ name: 1 }), { code: 'ERR_INVALID_ARG_TYPE' })
  })

  it('rejects unknown enum values', () => {
    assert.throws(() => new Receiver({ colorFormat: 42 }), { name: 'RangeError', code: 'ERR_INVALID_ARG_VALUE' })
    assert.throws(() => new Receiver({ bandwidth: 42 }), { code: 'ERR_INVALID_ARG_VALUE' })
    assert.throws(() => new Receiver({ colorFormat: 1.5 }), { code: 'ERR_INVALID_ARG_VALUE' })
  })

  it('validates video frames before sending', async () => {
    await using sender = new Sender({ name: uniqueName() })
    const frame = { xres: 16, yres: 16, fourCC: FourCC.BGRA, data: Buffer.alloc(16 * 16 * 4) }
    await assert.rejects(async () => sender.video({ ...frame, fourCC: 1 }), { code: 'ERR_INVALID_ARG_VALUE' })
    await assert.rejects(async () => sender.video({ ...frame, xres: 0 }), { code: 'ERR_INVALID_ARG_VALUE' })
    await assert.rejects(async () => sender.video({ ...frame, data: 'pixels' }), { code: 'ERR_INVALID_ARG_TYPE' })
    await assert.rejects(async () => sender.video({ ...frame, data: Buffer.alloc(10) }), /needs 1024/)
    // Planar formats need room for every plane: 16 * 16 luma + 2 * 8 * 8 chroma.
    await assert.rejects(
      async () => sender.video({ ...frame, fourCC: FourCC.I420, data: Buffer.alloc(16 * 16) }),
      /needs 384/,
    )
    await sender.video(frame)
    await sender.video({ ...frame, data: new Uint8Array(16 * 16 * 4), timecode: 0n })
  })

  it('validates audio frames before sending', async () => {
    await using sender = new Sender({ name: uniqueName() })
    const frame = { sampleRate: 48000, channels: 2, samples: 480, data: new Float32Array(960) }
    await assert.rejects(async () => sender.audio({ ...frame, data: new Float32Array(10) }), /needs 3840/)
    await assert.rejects(async () => sender.audio({ ...frame, channelStrideBytes: 4 }), { code: 'ERR_INVALID_ARG_VALUE' })
    await sender.audio(frame)
  })

  it('validates timeouts', async () => {
    await using finder = new Finder()
    assert.throws(() => finder.wait(-1), { code: 'ERR_INVALID_ARG_VALUE' })
    assert.throws(() => finder.wait('soon'), { code: 'ERR_INVALID_ARG_TYPE' })
  })
})

describe('lifecycle', () => {
  it('describes the instance it was created with', async () => {
    const name = uniqueName()
    await using sender = new Sender({ name, groups: ['a', 'b'], clockVideo: true })
    assert.equal(sender.name, name)
    assert.equal(sender.groups, 'a,b')
    assert.equal(sender.clockVideo, true)
    assert.equal(sender.clockAudio, false)
    assert.match(sender.sourceName, new RegExp(`\\(${name}\\)$`))
    assert.equal(sender.connections(), 0)
    assert.deepEqual(Object.keys(sender.tally()).sort(), ['changed', 'onPreview', 'onProgram'])

    await using receiver = new Receiver({ bandwidth: Bandwidth.AudioOnly, name: 'probe' })
    assert.equal(receiver.source, undefined)
    assert.equal(receiver.bandwidth, Bandwidth.AudioOnly)
    assert.equal(receiver.colorFormat, ColorFormat.Fastest)
    assert.equal(receiver.name, 'probe')
  })

  it('rejects use after destroy and allows destroying twice', async () => {
    for (const instance of [
      new Sender({ name: uniqueName() }),
      new Receiver(),
      new Finder(),
      new Routing({ name: uniqueName() }),
    ]) {
      assert.equal(instance.destroyed, false)
      await instance.destroy()
      assert.equal(instance.destroyed, true)
      await instance.destroy()
      assert.throws(() => instance.connections?.() ?? instance.sources(), { code: 'ERR_NDI_DESTROYED' })
    }
  })

  it('waits for operations in progress before destroying', async () => {
    const receiver = new Receiver()
    const capture = receiver.video(300)
    const destroyed = receiver.destroy()
    assert.equal(receiver.destroyed, true)
    assert.throws(() => receiver.video(), { code: 'ERR_NDI_DESTROYED' })
    await assert.rejects(capture, { code: 'ERR_NDI_TIMEOUT' })
    await destroyed
  })

  it('resolves capture() with null on timeout', async () => {
    await using receiver = new Receiver()
    assert.equal(await receiver.capture({ timeout: 50 }), null)
  })

  it('creates a routing source', async () => {
    const name = uniqueName()
    await using routing = new Routing({ name })
    assert.equal(routing.name, name)
    assert.equal(routing.change({ name: 'NOWHERE (nothing)' }), true)
    assert.equal(routing.clear(), true)
    assert.throws(() => routing.change({}), { code: 'ERR_INVALID_ARG_TYPE' })
  })
})
