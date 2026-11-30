import test from 'node:test'
import assert from 'node:assert/strict'
import { BitPackedReader, NQNX_SECTION, decodeNqnx, encodeNqnx, NqnxError } from '../Runtime/nqnx.mjs'

test('F2 reads least-significant-bit-first fields across bytes', () => {
  const reader = new BitPackedReader(Uint8Array.of(0b10110001, 0b00000011))
  assert.equal(reader.readBits(1), 1n)
  assert.equal(reader.readBits(3), 0n)
  assert.equal(reader.readBits(5), 0b11011n)
  assert.equal(reader.readBits(3), 1n)
  assert.equal(reader.bitsRemaining, 4)
})

test('G1 encodes and validates the NQNX header and directory', () => {
  const image = encodeNqnx({ schemaId: 0x4e514e58, containerKind: 7, sections: [
    { kind: NQNX_SECTION.TIDE, bytes: Uint8Array.of(1, 2), elementCount: 1 },
    { kind: NQNX_SECTION.DYNAMIC_PRECISION, bytes: Uint8Array.of(0xb1, 0x03), elementCount: 2 }
  ] })
  const reader = decodeNqnx(image)
  assert.equal(reader.header.headerSize, 64)
  assert.equal(reader.sections.length, 2)
  assert.equal(reader.section(NQNX_SECTION.TIDE).length, 2)
  assert.equal(reader.bitPacked(NQNX_SECTION.DYNAMIC_PRECISION).readBits(8), 0xb1n)
  const corrupt = image.slice(); corrupt[reader.sections[0].offset] ^= 0x80
  assert.throws(() => decodeNqnx(corrupt), NqnxError)
})
