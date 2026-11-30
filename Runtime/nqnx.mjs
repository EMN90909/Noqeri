// F2/G1 JavaScript reader for the canonical NQNX container.
// All multi-byte fields are little-endian. Bit-packed fields are read least
// significant bit first, matching Include/noqeri/nqnx.hpp.

export const NQNX_HEADER_BYTES = 64
export const NQNX_SECTION_BYTES = 32
export const NQNX_VERSION = 1
export const NQNX_SECTION = Object.freeze({ TIDE: 1, ANCHOR: 2, WEAVE: 3, DYNAMIC_PRECISION: 4, USER: 0x100 })
export const NQNX_FLAG = Object.freeze({ TIDE: 1, ANCHOR: 2, WEAVE: 4, DYNAMIC_PRECISION: 8, BIT_PACKED: 16 })

export class NqnxError extends Error {
  constructor(message) { super(message); this.name = 'NqnxError' }
}

function bytesOf(input) {
  if (input instanceof Uint8Array) return input
  if (input instanceof ArrayBuffer) return new Uint8Array(input)
  throw new TypeError('NQNX input must be an ArrayBuffer or Uint8Array')
}

function align(value, boundary) {
  const remainder = value % boundary
  return remainder === 0 ? value : value + boundary - remainder
}

function hash64(bytes, start = 0, length = bytes.length - start) {
  let value = 1469598103934665603n
  for (let i = start; i < start + length; i++) {
    value ^= BigInt(bytes[i])
    value = BigInt.asUintN(64, value * 1099511628211n)
  }
  return value
}

export class BitPackedReader {
  constructor(input) { this.bytes = bytesOf(input); this.offset = 0 }
  get bitOffset() { return this.offset }
  get bitsRemaining() { return this.bytes.length * 8 - this.offset }
  alignToByte() { this.offset = (this.offset + 7) & ~7 }
  readBool() { return this.readBits(1) !== 0n }
  readUnsigned(bits) { return this.readBits(bits) }
  readSigned(bits) {
    if (!Number.isInteger(bits) || bits < 1 || bits > 64) throw new NqnxError('signed bit width must be between 1 and 64')
    const value = this.readBits(bits)
    if (bits === 64 || (value & (1n << BigInt(bits - 1))) === 0n) return BigInt.asIntN(64, value)
    return BigInt.asIntN(64, value | (BigInt.asUintN(64, -1n) << BigInt(bits)))
  }
  readBits(bits) {
    if (!Number.isInteger(bits) || bits < 0 || bits > 64) throw new NqnxError('bit-packed reads must contain 0 to 64 bits')
    if (bits > this.bitsRemaining) throw new NqnxError('bit-packed read exceeds the payload boundary')
    let value = 0n
    for (let i = 0; i < bits; i++) {
      const at = this.offset + i
      value |= BigInt((this.bytes[at >> 3] >> (at & 7)) & 1) << BigInt(i)
    }
    this.offset += bits
    return value
  }
}

function sectionFlags(kind) {
  if (kind === NQNX_SECTION.TIDE) return NQNX_FLAG.TIDE
  if (kind === NQNX_SECTION.ANCHOR) return NQNX_FLAG.ANCHOR
  if (kind === NQNX_SECTION.WEAVE) return NQNX_FLAG.WEAVE
  if (kind === NQNX_SECTION.DYNAMIC_PRECISION) return NQNX_FLAG.DYNAMIC_PRECISION
  return 0
}

export function encodeNqnx({ sections = [], schemaId = 0, containerKind = 0, abiVersion = 1 } = {}) {
  let cursor = align(NQNX_HEADER_BYTES + sections.length * NQNX_SECTION_BYTES, 8)
  const directory = []
  let flags = 0
  const normalized = sections.map(section => {
    const bytes = bytesOf(section.bytes || new Uint8Array())
    const alignment = section.alignment ?? 8
    if (!Number.isInteger(alignment) || alignment <= 0 || (alignment & (alignment - 1)) !== 0) throw new NqnxError('NQNX section alignment must be a power of two')
    cursor = align(cursor, alignment)
    const item = { kind: section.kind, flags: section.flags ?? 0, alignment, offset: cursor, size: bytes.length, elementCount: section.elementCount ?? 0, bytes }
    cursor += bytes.length
    flags |= sectionFlags(item.kind)
    directory.push(item)
    return item
  })
  const payloadOffset = align(NQNX_HEADER_BYTES + sections.length * NQNX_SECTION_BYTES, 8)
  const output = new Uint8Array(cursor)
  const view = new DataView(output.buffer)
  output.set([0x4e, 0x51, 0x4e, 0x58], 0)
  view.setUint16(4, NQNX_VERSION, true); view.setUint16(6, NQNX_HEADER_BYTES, true)
  view.setUint32(8, flags, true); view.setUint16(12, containerKind, true); view.setUint16(14, abiVersion, true)
  view.setUint32(16, schemaId, true); view.setUint32(20, directory.length, true)
  view.setBigUint64(24, BigInt(NQNX_HEADER_BYTES), true); view.setBigUint64(32, BigInt(directory.length * NQNX_SECTION_BYTES), true)
  view.setBigUint64(40, BigInt(payloadOffset), true); view.setBigUint64(48, BigInt(cursor - payloadOffset), true)
  for (let i = 0; i < directory.length; i++) {
    const section = directory[i]; const at = NQNX_HEADER_BYTES + i * NQNX_SECTION_BYTES
    view.setUint16(at, section.kind, true); view.setUint16(at + 2, section.flags, true); view.setUint32(at + 4, section.alignment, true)
    view.setBigUint64(at + 8, BigInt(section.offset), true); view.setBigUint64(at + 16, BigInt(section.size), true); view.setBigUint64(at + 24, BigInt(section.elementCount), true)
    output.set(section.bytes, section.offset)
  }
  view.setBigUint64(56, hash64(output, payloadOffset), true)
  return output
}

export function decodeNqnx(input) {
  const bytes = bytesOf(input); const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
  if (bytes.length < NQNX_HEADER_BYTES) throw new NqnxError('NQNX input is smaller than the fixed header')
  if (String.fromCharCode(...bytes.subarray(0, 4)) !== 'NQNX') throw new NqnxError('invalid NQNX magic')
  const header = {
    formatVersion: view.getUint16(4, true), headerSize: view.getUint16(6, true), flags: view.getUint32(8, true),
    containerKind: view.getUint16(12, true), abiVersion: view.getUint16(14, true), schemaId: view.getUint32(16, true),
    sectionCount: view.getUint32(20, true), directoryOffset: Number(view.getBigUint64(24, true)), directoryBytes: Number(view.getBigUint64(32, true)),
    payloadOffset: Number(view.getBigUint64(40, true)), payloadBytes: Number(view.getBigUint64(48, true)), payloadHash: view.getBigUint64(56, true)
  }
  if (header.formatVersion < 1 || header.formatVersion > NQNX_VERSION) throw new NqnxError('unsupported NQNX version')
  if (header.headerSize !== NQNX_HEADER_BYTES) throw new NqnxError('NQNX header size is not canonical')
  if (header.directoryOffset < header.headerSize || header.directoryBytes !== header.sectionCount * NQNX_SECTION_BYTES || header.directoryOffset + header.directoryBytes > bytes.length) throw new NqnxError('invalid NQNX section directory bounds')
  if (header.payloadOffset < header.directoryOffset + header.directoryBytes || header.payloadOffset % 8 !== 0 || header.payloadOffset + header.payloadBytes > bytes.length) throw new NqnxError('invalid NQNX payload bounds')
  const sections = []
  for (let i = 0; i < header.sectionCount; i++) {
    const at = header.directoryOffset + i * NQNX_SECTION_BYTES
    const section = { kind: view.getUint16(at, true), flags: view.getUint16(at + 2, true), alignment: view.getUint32(at + 4, true), offset: Number(view.getBigUint64(at + 8, true)), size: Number(view.getBigUint64(at + 16, true)), elementCount: Number(view.getBigUint64(at + 24, true)) }
    if (!section.alignment || (section.alignment & (section.alignment - 1)) !== 0 || section.offset < header.payloadOffset || section.offset + section.size > header.payloadOffset + header.payloadBytes || section.offset % section.alignment !== 0) throw new NqnxError('invalid NQNX section bounds or alignment')
    sections.push(section)
  }
  const ranges = [...sections].sort((a, b) => a.offset - b.offset)
  for (let i = 1; i < ranges.length; i++) if (ranges[i].offset < ranges[i - 1].offset + ranges[i - 1].size) throw new NqnxError('NQNX sections overlap')
  if (hash64(bytes, header.payloadOffset, header.payloadBytes) !== header.payloadHash) throw new NqnxError('NQNX payload hash mismatch')
  return { bytes, header, sections,
    section(kind) { const section = sections.find(item => item.kind === kind); return section ? bytes.subarray(section.offset, section.offset + section.size) : null },
    bitPacked(kind) { const section = this.section(kind); if (!section) throw new NqnxError('requested NQNX section is absent'); return new BitPackedReader(section) }
  }
}
