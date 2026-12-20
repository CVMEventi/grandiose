// Lists the NDI sources on the network as they appear and disappear.
import { Finder } from 'grandiose'

await using finder = new Finder({ showLocalSources: true })
for (;;) {
  if (await finder.wait(5000)) console.table(finder.sources())
}
