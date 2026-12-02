#!/usr/bin/env node
// SPDX-License-Identifier: MIT OR Apache-2.0
// Usage: node Tools/release/binary-size.mjs <binary> [--max-bytes N]
import { stat } from 'node:fs/promises'

const [file, flag, value] = process.argv.slice(2)
if (!file) {
  console.error('usage: binary-size.mjs <binary> [--max-bytes N]')
  process.exit(64)
}
const bytes = (await stat(file)).size
const limit = flag === '--max-bytes' ? Number(value) : null
if (flag && (!Number.isSafeInteger(limit) || limit < 1)) {
  console.error('--max-bytes must be a positive integer')
  process.exit(64)
}
console.log(JSON.stringify({ file, bytes, kibibytes: Number((bytes / 1024).toFixed(2)), limit }, null, 2))
if (limit !== null && bytes > limit) {
  console.error(`binary-size: ${bytes} bytes exceeds ${limit} bytes`)
  process.exit(1)
}
