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

import { createRequire } from 'node:module'

const require = createRequire(import.meta.url)

let addon = null
let loadError = null
try {
  addon = require('./build/Release/grandiose.node')
} catch (error) {
  loadError = error
}

const fourCC = (code) =>
  (code.charCodeAt(0) | (code.charCodeAt(1) << 8) | (code.charCodeAt(2) << 16) | (code.charCodeAt(3) << 24)) >>> 0

/** Pixel formats of video frames. */
export const FourCC = Object.freeze({
  UYVY: fourCC('UYVY'),
  UYVA: fourCC('UYVA'),
  P216: fourCC('P216'),
  PA16: fourCC('PA16'),
  YV12: fourCC('YV12'),
  I420: fourCC('I420'),
  NV12: fourCC('NV12'),
  BGRA: fourCC('BGRA'),
  BGRX: fourCC('BGRX'),
  RGBA: fourCC('RGBA'),
  RGBX: fourCC('RGBX'),
  NA48: fourCC('NA48'),
  NB48: fourCC('NB48'),
  NA4G: fourCC('NA4G'),
  NB4G: fourCC('NB4G'),
})

/** Field layout of video frames. */
export const FrameType = Object.freeze({
  Interlaced: 0,
  Progressive: 1,
  Field0: 2,
  Field1: 3,
})

/** Pixel formats a receiver asks NDI to deliver. */
export const ColorFormat = Object.freeze({
  BGRX_BGRA: 0,
  UYVY_BGRA: 1,
  RGBX_RGBA: 2,
  UYVY_RGBA: 3,
  Fastest: 100,
  Best: 101,
  Best444: 102,
  /** Windows only: bottom-up BGRX/BGRA with a negative stride. */
  BGRX_BGRA_Flipped: 1000,
})

/** How much of a source a receiver asks for. */
export const Bandwidth = Object.freeze({
  MetadataOnly: -10,
  AudioOnly: 10,
  Lowest: 0,
  Highest: 100,
  VideoOnlyLowest: 1,
  VideoOnlyHighest: 101,
})

/** Sample layout of received audio. */
export const AudioFormat = Object.freeze({
  /** 32-bit float, one block per channel (NDI's native layout). */
  Float32Planar: 0,
  /** 32-bit float, channels interleaved. */
  Float32Interleaved: 1,
  /** 16-bit signed integer, channels interleaved. */
  Int16Interleaved: 2,
})

function unsupportedError() {
  const reason = loadError ? `: ${loadError.message}` : ''
  return Object.assign(
    new Error(`The grandiose native addon is not available on ${process.platform}-${process.arch}${reason}`),
    { code: 'ERR_NDI_UNSUPPORTED', cause: loadError ?? undefined },
  )
}

function unavailable() {
  return class {
    constructor() {
      throw unsupportedError()
    }
  }
}

const joinList = (value) => (Array.isArray(value) ? value.join(',') : value)

function withLists(options, ...keys) {
  if (options == null || typeof options !== 'object') return options
  const result = { ...options }
  for (const key of keys) if (key in result) result[key] = joinList(result[key])
  return result
}

/** Discovers NDI sources on the network. */
export class Finder extends (addon?.Finder ?? unavailable()) {
  constructor(options = {}) {
    super(withLists(options, 'groups', 'extraIPs'))
  }
}

/** Publishes an NDI source. */
export class Sender extends (addon?.Sender ?? unavailable()) {
  constructor(options) {
    super(withLists(options, 'groups'))
  }
}

/** Receives video, audio and metadata from an NDI source. */
export class Receiver extends (addon?.Receiver ?? unavailable()) {
  /** Yields every frame until the receiver is destroyed. */
  async *frames(options = {}) {
    while (!this.destroyed) {
      const frame = await this.capture(options)
      if (frame !== null) yield frame
    }
  }
}

/** Publishes an NDI source that forwards another source. */
export class Routing extends (addon?.Routing ?? unavailable()) {
  constructor(options) {
    super(withLists(options, 'groups'))
  }
}

for (const Class of [Finder, Sender, Receiver, Routing]) {
  Class.prototype[Symbol.asyncDispose] = function () {
    return this.destroy()
  }
}

/** Finds sources once: waits until at least one appears or the timeout passes. */
export async function find(options = {}) {
  const { timeout = 5000, ...finderOptions } = options
  await using finder = new Finder(finderOptions)
  const deadline = Date.now() + timeout
  let sources = finder.sources()
  while (sources.length === 0 && Date.now() < deadline) {
    await finder.wait(Math.max(0, deadline - Date.now()))
    sources = finder.sources()
  }
  return sources
}

/** Whether the native addon loaded and NDI supports this CPU. */
export function isSupported() {
  return addon !== null && addon.isSupportedCPU()
}

/** The version of the NDI runtime, or null when the addon is not available. */
export function version() {
  return addon?.version() ?? null
}

export default {
  Finder,
  Sender,
  Receiver,
  Routing,
  find,
  isSupported,
  version,
  FourCC,
  FrameType,
  ColorFormat,
  Bandwidth,
  AudioFormat,
}
