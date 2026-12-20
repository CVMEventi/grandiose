// Publishes "grandiose router", which forwards the first source found.
import { find, Routing } from 'grandiose'

const [source] = await find()
if (!source) throw new Error('No NDI source found')

await using router = new Routing({ name: 'grandiose router' })
router.change(source)
console.log(`${router.sourceName} -> ${source.name}`)

setInterval(() => console.log(`${router.connections()} receiver(s) connected`), 2000)
await new Promise(() => {})
