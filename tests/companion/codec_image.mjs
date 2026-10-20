// SPDX-License-Identifier: GPL-3.0-or-later
import assert from 'node:assert/strict';
import { parseCodecImage } from '../../companion/src/codec-image.mjs';
import { crc32 } from '../../companion/src/protocol.mjs';

export function codecImage() {
    const bytes = new Uint8Array(4101);
    bytes.set([72, 84, 67, 79, 68, 69, 67, 0]);
    const view = new DataView(bytes.buffer);
    [1, 0x43363201, 1, bytes.length, 0x18200000, 64].forEach((value, i) =>
        view.setUint32(8 + 4 * i, value, true));
    [1, 48, 3, 8000, 160, 49, 32, 4, 0x18200071, 0x18200073,
        0x18200075, 0x18200077].forEach((value, i) =>
        view.setUint32(64 + 4 * i, value, true));
    return checksum(bytes);
}

export function checksum(bytes) {
    const view = new DataView(bytes.buffer);
    view.setUint32(32, 0, true);
    view.setUint32(32, crc32(bytes), true);
    return bytes;
}

export const invalidCodecs = [new Uint8Array(), codecImage().slice(0, 111),
    new Uint8Array(0x100001)];
for (const [offset, value] of [[0, 0], [8, 2], [12, 0], [16, 2], [20, 112],
    [24, 0], [28, 68], [36, 1], [64, 2], [68, 52], [72, 0], [72, 4],
    [76, 48000], [80, 159], [84, 48], [88, 0], [88, 65537], [92, 3], [92, 512],
    [96, 0], [100, 0], [104, 0], [108, 0], [96, 0x18200070],
    [96, 0x1820006f], [108, 0x18300001]]) {
    const bytes = codecImage();
    new DataView(bytes.buffer).setUint32(offset, value, true);
    invalidCodecs.push(checksum(bytes));
}
const corrupt = codecImage();
corrupt[200] ^= 1;
invalidCodecs.push(corrupt);
for (const bytes of invalidCodecs) {
    assert.throws(() => parseCodecImage(bytes));
}
const valid = codecImage();
const parsed = parseCodecImage(valid);
assert.equal(parsed.offset, 0x200000);
assert.deepEqual(parsed.bytes, valid);
valid[200] ^= 1;
assert.notDeepEqual(parsed.bytes, valid);
for (const capability of [1, 2]) {
    const bytes = codecImage();
    const view = new DataView(bytes.buffer);
    view.setUint32(72, capability, true);
    view.setUint32(capability === 1 ? 108 : 104, 0, true);
    assert.doesNotThrow(() => parseCodecImage(checksum(bytes)));
}
const maximum = new Uint8Array(0x100000);
maximum.set(codecImage());
new DataView(maximum.buffer).setUint32(20, maximum.length, true);
assert.doesNotThrow(() => parseCodecImage(checksum(maximum)));
console.log('PASS: codec header, CRC, descriptor, callbacks, bounds and owned snapshot validation');
