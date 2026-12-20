// Publishes a moving colour bar test pattern as "grandiose example".
import { FourCC, Sender } from 'grandiose'

const xres = 1280
const yres = 720
const fps = 30

await using sender = new Sender({ name: 'grandiose example', clockVideo: true })
console.log(`Sending as ${sender.sourceName}`)

const frame = Buffer.alloc(xres * yres * 4)
for (let n = 0; ; n++) {
  for (let y = 0; y < yres; y++) {
    for (let x = 0; x < xres; x++) {
      const i = (y * xres + x) * 4
      const hue = ((x + n * 8) % xres) / xres
      frame[i] = 255 * hue // blue
      frame[i + 1] = 255 * (1 - hue) // green
      frame[i + 2] = (y / yres) * 255 // red
      frame[i + 3] = 255
    }
  }
  // clockVideo makes each send wait for the next frame slot.
  await sender.video({ xres, yres, fourCC: FourCC.BGRA, frameRateN: fps, frameRateD: 1, data: frame })
}
