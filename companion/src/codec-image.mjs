// SPDX-License-Identifier: GPL-3.0-or-later
import { crc32 } from './protocol.mjs';

export const CODEC_OFFSET = 0x200000;
export const CODEC_SLOT_SIZE = 0x100000;
const LOAD_ADDRESS = 0x18200000;
const MIN_SIZE = 112;

export function parseCodecImage(source) {
    if (
        !(source instanceof Uint8Array) ||
        source.length < MIN_SIZE ||
        source.length > CODEC_SLOT_SIZE
    ) {
        throw new Error('Codec image size is outside its supported slot');
    }
    // Own a snapshot before validation or any asynchronous flash operation.
    const bytes = new Uint8Array(source);
    const view = new DataView(bytes.buffer);
    const u32 = offset => view.getUint32(offset, true);
    const magic = [72, 84, 67, 79, 68, 69, 67, 0];
    if (
        !bytes.subarray(0, 8).every((value, index) => value === magic[index]) ||
        u32(8) !== 1 ||
        u32(12) !== 0x43363201 ||
        u32(16) !== 1 ||
        u32(20) !== bytes.length ||
        u32(24) !== LOAD_ADDRESS ||
        u32(28) !== 64 ||
        bytes.subarray(36, 64).some(value => value !== 0)
    ) {
        throw new Error('Unsupported codec header, C62 target or ABI');
    }
    const checksum = u32(32);
    view.setUint32(32, 0, true);
    const actual = crc32(bytes);
    view.setUint32(32, checksum, true);
    if (actual !== checksum) {
        throw new Error('Codec image CRC32 mismatch');
    }
    const capabilities = u32(72);
    const alignment = u32(92);
    if (
        u32(64) !== 1 ||
        u32(68) !== 48 ||
        !capabilities ||
        (capabilities & ~3) ||
        u32(76) !== 8000 ||
        u32(80) !== 160 ||
        u32(84) !== 49 ||
        u32(88) < 1 ||
        u32(88) > 65536 ||
        !alignment ||
        alignment > 256 ||
        (alignment & (alignment - 1))
    ) {
        throw new Error('Unsupported codec API descriptor');
    }
    for (let index = 0; index < 4; index++) {
        const pointer = u32(96 + index * 4);
        const required = index < 2 || (capabilities & (index === 2 ? 1 : 2));
        const address = pointer & ~1;
        if (
            (!pointer && required) ||
            (pointer && (!(pointer & 1) || address < LOAD_ADDRESS + MIN_SIZE ||
                address >= LOAD_ADDRESS + bytes.length))
        ) {
            throw new Error('Invalid codec callback address');
        }
    }
    return { offset: CODEC_OFFSET, bytes };
}
