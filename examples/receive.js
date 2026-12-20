// Connects to the first source found and prints what arrives.
// Usage: node receive.js [part of a source name]
import { AudioFormat, ColorFormat, find, Receiver } from 'grandiose'

const filter = process.argv[2] ?? ''
const source = (await find({ timeout: 10000 })).find((s) => s.name.includes(filter))
if (!source) throw new Error(`No source matching "${filter}"`)

await using receiver = new Receiver({ source, colorFormat: ColorFormat.BGRX_BGRA })
console.log(`Receiving ${source.name}`)

for await (const frame of receiver.frames({ audioFormat: AudioFormat.Float32Interleaved })) {
  switch (frame.type) {
    case 'video':
      console.log(`video ${frame.xres}x${frame.yres} @ ${frame.frameRateN / frame.frameRateD} fps, ${frame.data.length} bytes`)
      break
    case 'audio':
      console.log(`audio ${frame.channels} ch x ${frame.samples} samples @ ${frame.sampleRate} Hz`)
      break
    case 'metadata':
      console.log(`metadata ${frame.data}`)
      break
    case 'statusChange':
      console.log('status changed')
      break
  }
}
