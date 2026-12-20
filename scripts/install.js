#!/usr/bin/env node
// Copyright 2026 CVM Eventi
// SPDX-License-Identifier: Apache-2.0
//
// Downloads the NDI 6 SDK, keeps the headers and the runtime libraries this
// platform needs in ./ndi, then builds the native addon with node-gyp.
//
// Environment:
//   NDI_SDK_DIR          Use an SDK that is already installed instead of downloading one.
//   GRANDIOSE_CACHE_DIR  Where downloads are cached (default: the user cache directory).
//   GRANDIOSE_SKIP_BUILD Prepare ./ndi but do not run node-gyp.

import { spawnSync } from 'node:child_process'
import { createWriteStream } from 'node:fs'
import fs from 'node:fs/promises'
import os from 'node:os'
import path from 'node:path'
import { Readable } from 'node:stream'
import { pipeline } from 'node:stream/promises'
import { fileURLToPath } from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const ndiDir = path.join(root, 'ndi')
const manifestPath = path.join(ndiDir, 'sdk.json')

const SDK = {
  win32: {
    url: 'https://downloads.ndi.tv/SDK/NDI_SDK/NDI%206%20SDK.exe',
    file: 'NDI 6 SDK.exe',
  },
  darwin: {
    url: 'https://downloads.ndi.tv/SDK/NDI_SDK_Mac/Install_NDI_SDK_v6_Apple.pkg',
    file: 'Install_NDI_SDK_v6_Apple.pkg',
  },
  linux: {
    url: 'https://downloads.ndi.tv/SDK/NDI_SDK_Linux/Install_NDI_SDK_v6_Linux.tar.gz',
    file: 'Install_NDI_SDK_v6_Linux.tar.gz',
  },
}

const INNOEXTRACT = {
  url: 'https://constexpr.org/innoextract/files/innoextract-1.9-windows.zip',
  file: 'innoextract-1.9-windows.zip',
}

// Node arch -> directory of the NDI SDK for Linux that holds its library.
const LINUX_ARCH_DIRS = {
  x64: 'x86_64-linux-gnu',
  ia32: 'i686-linux-gnu',
  arm: 'arm-rpi4-linux-gnueabihf',
  arm64: 'aarch64-rpi4-linux-gnueabi',
}

// Node arch -> suffix NDI uses for Windows libraries.
const WINDOWS_ARCHES = { x64: 'x64', ia32: 'x86' }

const log = (message) => console.log(`grandiose: ${message}`)

function run(command, args, options = {}) {
  const result = spawnSync(command, args, { stdio: 'inherit', ...options })
  if (result.error) throw result.error
  if (result.status !== 0) {
    throw new Error(`${command} ${args.join(' ')} exited with code ${result.status}`)
  }
  return result
}

function targetArches() {
  const arches = new Set([process.arch])
  for (const name of ['npm_config_arch', 'npm_config_target_arch']) {
    if (process.env[name]) arches.add(process.env[name])
  }
  return [...arches]
}

function supportedArches(platform) {
  switch (platform) {
    case 'darwin':
      return ['x64', 'arm64']
    case 'linux':
      return Object.keys(LINUX_ARCH_DIRS)
    case 'win32':
      return Object.keys(WINDOWS_ARCHES)
    default:
      return []
  }
}

function cacheDir() {
  if (process.env.GRANDIOSE_CACHE_DIR) return process.env.GRANDIOSE_CACHE_DIR
  const home = os.homedir()
  switch (process.platform) {
    case 'darwin':
      return path.join(home, 'Library', 'Caches', 'grandiose')
    case 'win32':
      return path.join(process.env.LOCALAPPDATA ?? path.join(home, 'AppData', 'Local'), 'grandiose', 'Cache')
    default:
      return path.join(process.env.XDG_CACHE_HOME ?? path.join(home, '.cache'), 'grandiose')
  }
}

async function exists(file) {
  try {
    await fs.access(file)
    return true
  } catch {
    return false
  }
}

// Downloads `url` into the cache, reusing the cached copy while the server
// reports the same size and modification time.
async function download({ url, file }) {
  const dir = cacheDir()
  await fs.mkdir(dir, { recursive: true })
  const target = path.join(dir, file)
  const metaFile = `${target}.json`

  const head = await fetch(url, { method: 'HEAD', redirect: 'follow' })
  if (!head.ok) throw new Error(`HEAD ${url} failed with HTTP ${head.status}`)
  const meta = {
    length: head.headers.get('content-length'),
    modified: head.headers.get('last-modified'),
  }

  if (await exists(target)) {
    try {
      const cached = JSON.parse(await fs.readFile(metaFile, 'utf8'))
      const { size } = await fs.stat(target)
      if (cached.length === meta.length && cached.modified === meta.modified && String(size) === meta.length) {
        log(`using cached ${file}`)
        return target
      }
    } catch {
      // Fall through and download again.
    }
  }

  log(`downloading ${url}`)
  const response = await fetch(url, { redirect: 'follow' })
  if (!response.ok || !response.body) throw new Error(`GET ${url} failed with HTTP ${response.status}`)
  const partial = `${target}.partial`
  await pipeline(Readable.fromWeb(response.body), createWriteStream(partial))
  await fs.rename(partial, target)
  await fs.writeFile(metaFile, JSON.stringify(meta))
  return target
}

// Returns the root of an extracted SDK with include/ and lib/ (or Lib/).
async function extractSdk(work) {
  const archive = await download(SDK[process.platform])

  switch (process.platform) {
    case 'darwin': {
      const expanded = path.join(work, 'pkg')
      run('pkgutil', ['--expand', archive, expanded])
      const payload = path.join(expanded, 'NDI_SDK_Component.pkg', 'Payload')
      const out = path.join(work, 'sdk')
      await fs.mkdir(out)
      run('tar', ['-xf', payload, '-C', out])
      return path.join(out, 'NDI SDK for Apple')
    }
    case 'linux': {
      run('tar', ['-xzf', archive, '-C', work])
      // The installer shows the NDI SDK license and extracts the SDK once it
      // is accepted.
      run('sh', ['-c', 'echo y | PAGER=cat sh ./Install_NDI_SDK_v6_Linux.sh'], {
        cwd: work,
        stdio: ['ignore', 'ignore', 'inherit'],
      })
      return path.join(work, 'NDI SDK for Linux')
    }
    case 'win32': {
      const zip = await download(INNOEXTRACT)
      const tools = path.join(work, 'innoextract')
      await fs.mkdir(tools)
      // The bsdtar that ships with Windows 10 and later reads zip archives;
      // GNU tar from Git for Windows, which may come first on PATH, does not.
      const tar = path.join(process.env.SystemRoot ?? 'C:\\Windows', 'System32', 'tar.exe')
      run(tar, ['-xf', zip, '-C', tools])
      const out = path.join(work, 'sdk')
      run(path.join(tools, 'innoextract.exe'), [
        '--quiet', '--output-dir', out,
        '--include', 'app/Include', '--include', 'app/Lib',
        '--include', 'app/Bin/x64', '--include', 'app/Bin/x86',
        archive,
      ])
      return await locateSdk(out)
    }
    default:
      throw new Error(`Unsupported platform ${process.platform}`)
  }
}

// Returns the SDK root: the folder whose include directory holds the main header.
async function locateSdk(dir) {
  const files = await fs.readdir(dir, { recursive: true })
  const header = files.find((file) => path.basename(file) === 'Processing.NDI.Lib.h')
  if (!header) {
    const listing = files.slice(0, 40).join('\n  ')
    throw new Error(`The NDI SDK headers were not found in ${dir}. It contains:\n  ${listing || '(nothing)'}`)
  }
  return path.dirname(path.dirname(path.join(dir, header)))
}

async function copyInto(dir, from, name = path.basename(from)) {
  await fs.mkdir(dir, { recursive: true })
  await fs.copyFile(from, path.join(dir, name))
}

async function findFile(dir, pattern) {
  const match = (await fs.readdir(dir)).filter((name) => pattern.test(name)).sort().at(-1)
  if (!match) throw new Error(`No file matching ${pattern} in ${dir}`)
  return path.join(dir, match)
}

async function assemble(sdk, arches) {
  await fs.rm(ndiDir, { recursive: true, force: true })
  const libDir = path.join(ndiDir, 'lib')

  const include = path.join(sdk, process.platform === 'win32' ? 'Include' : 'include')
  await fs.cp(include, path.join(ndiDir, 'include'), { recursive: true })

  switch (process.platform) {
    case 'darwin': {
      const dir = path.join(libDir, 'darwin-universal')
      await copyInto(dir, path.join(sdk, 'lib', 'macOS', 'libndi.dylib'))
      await copyInto(dir, path.join(sdk, 'lib', 'macOS', 'libndi_licenses.txt'))
      break
    }
    case 'linux': {
      for (const arch of arches) {
        const dir = path.join(libDir, `linux-${arch}`)
        const library = await findFile(path.join(sdk, 'lib', LINUX_ARCH_DIRS[arch]), /^libndi\.so\.6(\.\d+)*$/)
        // The library's soname is libndi.so.6; libndi.so is for the linker.
        await copyInto(dir, library, 'libndi.so.6')
        await fs.symlink('libndi.so.6', path.join(dir, 'libndi.so'))
        await copyInto(dir, path.join(sdk, 'licenses', 'libndi_licenses.txt'))
      }
      break
    }
    case 'win32': {
      for (const arch of arches) {
        const suffix = WINDOWS_ARCHES[arch]
        const dir = path.join(libDir, `win32-${arch}`)
        await copyInto(dir, path.join(sdk, 'Lib', suffix, `Processing.NDI.Lib.${suffix}.lib`))
        await copyInto(dir, path.join(sdk, 'Bin', suffix, `Processing.NDI.Lib.${suffix}.dll`))
        await copyInto(dir, path.join(sdk, 'Bin', suffix, 'Processing.NDI.Lib.Licenses.txt'))
      }
      break
    }
  }
}

async function readManifest() {
  try {
    return JSON.parse(await fs.readFile(manifestPath, 'utf8'))
  } catch {
    return null
  }
}

async function prepareSdk(arches) {
  const manifest = await readManifest()
  if (manifest?.platform === process.platform && arches.every((arch) => manifest.arches.includes(arch))) {
    log('NDI SDK already prepared')
    return
  }

  const work = await fs.mkdtemp(path.join(os.tmpdir(), 'grandiose-'))
  try {
    const sdk = process.env.NDI_SDK_DIR ? path.resolve(process.env.NDI_SDK_DIR) : await extractSdk(work)
    log(`preparing NDI SDK from ${sdk}`)
    await assemble(sdk, arches)
    const versionFile = path.join(sdk, 'Version.txt')
    const version = (await exists(versionFile)) ? (await fs.readFile(versionFile, 'utf8')).trim() : undefined
    await fs.writeFile(manifestPath, JSON.stringify({ platform: process.platform, arches, version }, null, 2))
  } finally {
    await fs.rm(work, { recursive: true, force: true })
  }
}

function nodeGyp() {
  // npm and pnpm say where their bundled node-gyp is; otherwise use the one
  // installed with this package, then whatever is on PATH.
  if (process.env.npm_config_node_gyp) return [process.execPath, [process.env.npm_config_node_gyp]]
  try {
    const script = fileURLToPath(import.meta.resolve('node-gyp/bin/node-gyp.js'))
    return [process.execPath, [script]]
  } catch {
    return [process.platform === 'win32' ? 'node-gyp.cmd' : 'node-gyp', [], { shell: process.platform === 'win32' }]
  }
}

async function build() {
  const [command, prefix, options] = nodeGyp()
  log('building the native addon')
  run(command, [...prefix, 'rebuild'], { cwd: root, ...options })
  // node-gyp links the Python it used here; packagers reject the dangling link.
  await fs.rm(path.join(root, 'build', 'node_gyp_bins'), { recursive: true, force: true })
}

const supported = supportedArches(process.platform)
// The macOS library is universal, so prepare it for both architectures.
const arches = process.platform === 'darwin' && supported.includes(process.arch)
  ? supported
  : targetArches().filter((arch) => supported.includes(arch))
if (arches.length === 0) {
  log(`NDI is not available for ${process.platform}-${process.arch}; skipping the native build`)
} else {
  await prepareSdk(arches)
  if (!process.env.GRANDIOSE_SKIP_BUILD) await build()
}
