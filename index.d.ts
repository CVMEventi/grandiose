// Copyright 2026 CVM Eventi
// SPDX-License-Identifier: Apache-2.0

/// <reference types="node" />

type ValueOf<T> = T[keyof T]

export declare const FourCC: Readonly<{
  UYVY: number
  UYVA: number
  P216: number
  PA16: number
  YV12: number
  I420: number
  NV12: number
  BGRA: number
  BGRX: number
  RGBA: number
  RGBX: number
  NA48: number
  NB48: number
  NA4G: number
  NB4G: number
}>
export type FourCC = ValueOf<typeof FourCC>

export declare const FrameType: Readonly<{
  Interlaced: 0
  Progressive: 1
  Field0: 2
  Field1: 3
}>
export type FrameType = ValueOf<typeof FrameType>

export declare const ColorFormat: Readonly<{
  BGRX_BGRA: 0
  UYVY_BGRA: 1
  RGBX_RGBA: 2
  UYVY_RGBA: 3
  Fastest: 100
  Best: 101
  Best444: 102
  /** Windows only: bottom-up BGRX/BGRA with a negative stride. */
  BGRX_BGRA_Flipped: 1000
}>
export type ColorFormat = ValueOf<typeof ColorFormat>

export declare const Bandwidth: Readonly<{
  MetadataOnly: -10
  AudioOnly: 10
  Lowest: 0
  Highest: 100
  VideoOnlyLowest: 1
  VideoOnlyHighest: 101
}>
export type Bandwidth = ValueOf<typeof Bandwidth>

export declare const AudioFormat: Readonly<{
  Float32Planar: 0
  Float32Interleaved: 1
  Int16Interleaved: 2
}>
export type AudioFormat = ValueOf<typeof AudioFormat>

/** Bytes of a frame: a Buffer, any TypedArray or a DataView. */
export type FrameData = ArrayBufferView

/**
 * A timecode in 100 ns units. A number is accepted when sending; received
 * timecodes are always bigint.
 */
export type Timecode = bigint | number

export interface Source {
  name: string
  urlAddress?: string
}

export interface FinderOptions {
  /** Include sources running on this machine. Default true. */
  showLocalSources?: boolean
  /** Only find sources in these groups. */
  groups?: string | string[]
  /** Also query these addresses, for sources that mDNS cannot see. */
  extraIPs?: string | string[]
}

export interface SenderOptions {
  name: string
  groups?: string | string[]
  /** Rate-limit video sends to the frame rate. Default false. */
  clockVideo?: boolean
  /** Rate-limit audio sends to the sample rate. Default false. */
  clockAudio?: boolean
}

export interface ReceiverOptions {
  /** The source to connect to. Can be set later with connect(). */
  source?: Source
  colorFormat?: ColorFormat
  bandwidth?: Bandwidth
  allowVideoFields?: boolean
  /** The name this receiver shows to senders. */
  name?: string
}

export interface RoutingOptions {
  name: string
  groups?: string | string[]
}

export interface VideoFrameInput {
  xres: number
  yres: number
  fourCC: FourCC
  /** Default 30000. */
  frameRateN?: number
  /** Default 1001. */
  frameRateD?: number
  /** Width / height; 0 (the default) means square pixels. */
  pictureAspectRatio?: number
  /** Default FrameType.Progressive. */
  frameFormatType?: FrameType
  /** Default: synthesized by NDI. */
  timecode?: Timecode
  /** Bytes per row of the first plane. Default: derived from fourCC and xres. */
  lineStrideBytes?: number
  /** Must stay unchanged until the returned promise settles. */
  data: FrameData
  metadata?: string
}

export interface AudioFrameInput {
  sampleRate: number
  channels: number
  samples: number
  /** Default: samples * 4. */
  channelStrideBytes?: number
  timecode?: Timecode
  /** 32-bit float samples, one block of channelStrideBytes per channel. */
  data: FrameData
  metadata?: string
}

export interface VideoFrame {
  type: 'video'
  xres: number
  yres: number
  frameRateN: number
  frameRateD: number
  pictureAspectRatio: number
  fourCC: FourCC
  frameFormatType: FrameType
  lineStrideBytes: number
  /** In 100 ns units. */
  timecode: bigint
  /** When the frame was sent, in 100 ns units since the Unix epoch, if the sender set one. */
  timestamp?: bigint
  metadata?: string
  data: Buffer
}

export interface AudioFrame {
  type: 'audio'
  audioFormat: AudioFormat
  sampleRate: number
  channels: number
  samples: number
  /** Only for AudioFormat.Float32Planar. */
  channelStrideBytes?: number
  /** Only for AudioFormat.Int16Interleaved. */
  referenceLevel?: number
  timecode: bigint
  timestamp?: bigint
  metadata?: string
  data: Buffer
}

export interface MetadataFrame {
  type: 'metadata'
  timecode: bigint
  data: string
}

export interface StatusChange {
  type: 'statusChange'
}

export type Frame = VideoFrame | AudioFrame | MetadataFrame | StatusChange

export interface AudioOptions {
  /** Default AudioFormat.Float32Planar. */
  audioFormat?: AudioFormat
  /** Headroom in dB for AudioFormat.Int16Interleaved. Default 20. */
  referenceLevel?: number
}

export interface CaptureOptions extends AudioOptions {
  /** Milliseconds. Default 10000. */
  timeout?: number
}

export interface Tally {
  onProgram: boolean
  onPreview: boolean
}

interface NdiObject extends AsyncDisposable {
  /** Releases the NDI instance once operations in progress have finished. */
  destroy(): Promise<void>
  readonly destroyed: boolean
}

/** Errors carry one of these codes. */
export type ErrorCode =
  | 'ERR_INVALID_ARG_TYPE'
  | 'ERR_INVALID_ARG_VALUE'
  | 'ERR_NDI_DESTROYED'
  | 'ERR_NDI_CREATE_FAILED'
  | 'ERR_NDI_TIMEOUT'
  | 'ERR_NDI_CONNECTION_LOST'
  | 'ERR_NDI_UNSUPPORTED'

export declare class Finder implements NdiObject {
  constructor(options?: FinderOptions)
  /** The sources found so far. */
  sources(): Source[]
  /** Resolves true when the list of sources changes, false on timeout. Default 5000 ms. */
  wait(timeout?: number): Promise<boolean>
  destroy(): Promise<void>
  readonly destroyed: boolean
  [Symbol.asyncDispose](): Promise<void>
}

export declare class Sender implements NdiObject {
  constructor(options: SenderOptions)
  video(frame: VideoFrameInput): Promise<void>
  audio(frame: AudioFrameInput): Promise<void>
  metadata(data: string, timecode?: Timecode): void
  /** The number of receivers connected now. */
  connections(): number
  tally(): Tally & { changed: boolean }
  readonly name: string
  readonly groups: string | undefined
  /** The full source name, as receivers see it. */
  readonly sourceName: string | undefined
  readonly clockVideo: boolean
  readonly clockAudio: boolean
  destroy(): Promise<void>
  readonly destroyed: boolean
  [Symbol.asyncDispose](): Promise<void>
}

export declare class Receiver implements NdiObject {
  constructor(options?: ReceiverOptions)
  /** Rejects with ERR_NDI_TIMEOUT when no frame arrives in time. Default 10000 ms. */
  video(timeout?: number): Promise<VideoFrame>
  audio(options?: AudioOptions, timeout?: number): Promise<AudioFrame>
  metadata(timeout?: number): Promise<MetadataFrame>
  /** Resolves the next frame of any type, or null on timeout. */
  capture(options?: CaptureOptions): Promise<Frame | null>
  /** Yields frames of any type until the receiver is destroyed. */
  frames(options?: CaptureOptions): AsyncGenerator<Frame, void, undefined>
  /** Switches to another source, or disconnects with no argument. */
  connect(source?: Source | null): void
  tally(tally: Partial<Tally>): void
  sendMetadata(data: string): void
  connections(): number
  readonly source: Source | undefined
  readonly name: string | undefined
  readonly colorFormat: ColorFormat
  readonly bandwidth: Bandwidth
  readonly allowVideoFields: boolean
  destroy(): Promise<void>
  readonly destroyed: boolean
  [Symbol.asyncDispose](): Promise<void>
}

export declare class Routing implements NdiObject {
  constructor(options: RoutingOptions)
  change(source: Source): boolean
  clear(): boolean
  connections(): number
  readonly name: string
  readonly groups: string | undefined
  readonly sourceName: string | undefined
  destroy(): Promise<void>
  readonly destroyed: boolean
  [Symbol.asyncDispose](): Promise<void>
}

/** Waits until at least one source appears or the timeout passes. Default 5000 ms. */
export declare function find(options?: FinderOptions & { timeout?: number }): Promise<Source[]>

/** Whether the native addon loaded and NDI supports this CPU. */
export declare function isSupported(): boolean

/** The NDI runtime version, or null when the addon is not available. */
export declare function version(): string | null

declare const grandiose: {
  Finder: typeof Finder
  Sender: typeof Sender
  Receiver: typeof Receiver
  Routing: typeof Routing
  find: typeof find
  isSupported: typeof isSupported
  version: typeof version
  FourCC: typeof FourCC
  FrameType: typeof FrameType
  ColorFormat: typeof ColorFormat
  Bandwidth: typeof Bandwidth
  AudioFormat: typeof AudioFormat
}
export default grandiose
