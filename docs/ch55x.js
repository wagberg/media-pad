// CH55x bootloader flasher over WebUSB.
// A port of chprog.py by Stefan Wagner (MIT, https://github.com/wagiminator), which is
// based on chflasher (Aaron Christophel) and wchprog. Bootloader v2.x only (CH552 chips
// sold in these pads have v2.50).

export const BOOTLOADER = { vendorId: 0x4348, productId: 0x55e0 };

const DETECT_V2 = [0xa1, 0x12, 0x00, 0x52, 0x11, 0x4d, 0x43, 0x55, 0x20, 0x49, 0x53, 0x50,
  0x20, 0x26, 0x20, 0x57, 0x43, 0x48, 0x2e, 0x43, 0x4e];   // "...MCU ISP & WCH.CN"
const READ_CONFIG = [0xa7, 0x02, 0x00, 0x1f, 0x00];
const MODE_WRITE = 0xa5, MODE_VERIFY = 0xa6;
const CHUNK = 0x38;

const CHIPS = {   // chip id -> code flash size, erase size (in 1 KB blocks)
  0x51: { flash: 10240, erase: 8 },
  0x52: { flash: 14336, erase: 8 },
  0x53: { flash: 10240, erase: 8 },
  0x54: { flash: 14336, erase: 8 },
  0x58: { flash: 32768, erase: 11 },
  0x59: { flash: 61440, erase: 11 },
};

export class CH55x {
  constructor(device) { this.dev = device; }

  async open() {
    const d = this.dev;
    await d.open();
    if (!d.configuration) await d.selectConfiguration(1);
    await d.claimInterface(0);
    const eps = d.configuration.interfaces[0].alternate.endpoints;
    this.epOut = eps.find(e => e.direction === 'out').endpointNumber;
    this.epIn = eps.find(e => e.direction === 'in').endpointNumber;
  }

  async send(bytes) {
    const out = await this.dev.transferOut(this.epOut, new Uint8Array(bytes));
    if (out.status !== 'ok') throw new Error('USB write failed (' + out.status + ')');
    const r = await this.dev.transferIn(this.epIn, 64);
    if (r.status !== 'ok') throw new Error('USB read failed (' + r.status + ')');
    return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
  }

  // Identify the chip and unlock writing. Sets chipId, chipName, bootloader.
  async detect() {
    const id = await this.send(DETECT_V2);
    if (id.length === 2) throw new Error('This chip has an old v1 bootloader, which this flasher does not support');
    if (id.length !== 6) throw new Error('Chip identification failed');
    this.chipId = id[4];
    this.chipName = 'CH5' + (this.chipId - 30);
    this.chip = CHIPS[this.chipId];
    if (!this.chip) throw new Error('Unknown chip id 0x' + this.chipId.toString(16));

    const cfg = await this.send(READ_CONFIG);
    if (cfg.length !== 30) throw new Error('Could not read the bootloader version');
    this.bootloader = cfg[19] + '.' + cfg[20] + cfg[21];

    // Key: the low byte of the sum of 4 config bytes, 0x30 times.
    const sum = (cfg[22] + cfg[23] + cfg[24] + cfg[25]) & 0xff;
    const key = new Uint8Array(64);
    key[0] = 0xa3; key[1] = 0x30; key[2] = 0x00;
    key.fill(sum, 3, 3 + 0x30);
    await this.send(key);
  }

  async erase() {
    const r = await this.send([0xa4, 0x01, 0x00, this.chip.erase]);
    if (r[4] !== 0x00) throw new Error('Erase failed');
  }

  // Write or verify `data` (Uint8Array). progress(doneBytes) is called per packet.
  async transfer(data, mode, progress) {
    if (data.length > this.chip.flash) throw new Error('Firmware too big for this chip');
    const buf = new Uint8Array(64);
    buf[0] = mode;
    let addr = 0, rest = data.length;
    while (addr < data.length) {
      const n = Math.min(rest, CHUNK);
      buf[1] = n + 5;
      buf[2] = 0x00;
      buf[3] = addr & 0xff;
      buf[4] = (addr >> 8) & 0xff;
      buf[5] = 0x00;
      buf[6] = 0x00;
      buf[7] = rest & 0xff;
      buf.set(data.subarray(addr, addr + n), 8);
      for (let x = 7; x < n + 8; x += 8) buf[x] ^= this.chipId;   // every 8th byte is scrambled
      const r = await this.send(buf);
      // Status in r[4]. Verify: 0x00 = match; a mismatch answers 0xf5, and every packet
      // after it 0xfe (tested on bootloader 2.50), so only 0x00 counts. Write: chprog
      // also accepts 0xfe / 0xf5; the strict verify afterwards catches a bad write.
      const st = r.length > 4 ? r[4] : -1;
      const ok = mode === MODE_VERIFY ? st === 0x00 : (st === 0x00 || st === 0xfe || st === 0xf5);
      if (!ok) throw new Error((mode === MODE_WRITE ? 'Write' : 'Verify') + ' failed at byte ' + addr);
      addr += n; rest -= n;
      if (progress) progress(addr);
    }
  }

  // Leave the bootloader and start the new firmware. The device disconnects.
  async run() {
    try { await this.dev.transferOut(this.epOut, new Uint8Array([0xa2, 0x01, 0x00, 0x01])); } catch (e) { /* gone */ }
    try { await this.dev.close(); } catch (e) { /* gone */ }
  }

  async close() { try { await this.dev.close(); } catch (e) { /* ignore */ } }
}

// Whole flash: detect, check chip, erase, write, verify, start. log(text) gets status
// lines, progress(fraction 0..1) the overall progress.
export async function flashFirmware(device, data, { log = () => {}, progress = () => {}, chipId = 0x52 } = {}) {
  // The bootloader works in 8-byte units: a last packet that is not a multiple of 8
  // gets compared with stale buffer bytes and fails verify. Pad the image with zeros
  // (they land in unused flash) so write and verify send exactly the same bytes.
  if (data.length % 8) {
    const padded = new Uint8Array(Math.ceil(data.length / 8) * 8);
    padded.set(data);
    data = padded;
  }
  const isp = new CH55x(device);
  await isp.open();
  try {
    await isp.detect();
    log('Found ' + isp.chipName + ' with bootloader ' + isp.bootloader + '.');
    if (chipId && isp.chipId !== chipId) throw new Error('This firmware is for a CH5' + (chipId - 30) + ', not a ' + isp.chipName);
    log('Erasing ...');
    progress(0.02);
    await isp.erase();
    log('Writing ' + data.length + ' bytes ...');
    await isp.transfer(data, MODE_WRITE, n => progress(0.05 + 0.6 * n / data.length));
    log('Verifying ...');
    await isp.transfer(data, MODE_VERIFY, n => progress(0.65 + 0.35 * n / data.length));
    progress(1);
  } catch (e) {
    await isp.close();
    throw e;
  }
  log('Done. Starting the new firmware ...');
  await isp.run();
}
