const fs = require('node:fs');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');

const manifest = JSON.parse(fs.readFileSync('analysis/originals-manifest.json', 'utf8').replace(/^\uFEFF/, ''));
function sample(name) {
  const item = manifest.samples.find(entry => entry.path.endsWith('/' + name));
  const data = fs.readFileSync(item.path);
  assert.equal(crypto.createHash('sha256').update(data).digest('hex'), item.sha256, name);
  return data;
}

function peReader(exe) {
  const pe = exe.readUInt32LE(60);
  const base = exe.readUInt32LE(pe + 52);
  const table = pe + 24 + exe.readUInt16LE(pe + 20);
  assert.equal(base, 0x400000);
  const sections = [];
  for (let i = 0; i < exe.readUInt16LE(pe + 6); i++) {
    const pos = table + 40 * i;
    sections.push({ va: base + exe.readUInt32LE(pos + 12), size: exe.readUInt32LE(pos + 16), offset: exe.readUInt32LE(pos + 20) });
  }
  return (va, length) => {
    const s = sections.find(s => s.va <= va && va + length <= s.va + s.size);
    assert.ok(s, 'Unmapped VA ' + va.toString(16));
    return exe.subarray(s.offset + va - s.va, s.offset + va - s.va + length);
  };
}

function check(game, exeName, datName, descriptor, main, processTable, tick, countWidth, stride) {
  const read = peReader(sample(exeName));
  const data = sample(datName);
  assert.equal(read(descriptor + 24, 4).readUInt32LE(), main);
  assert.equal(read(processTable + 4, 4).readUInt32LE(), tick);
  const list = fs.readFileSync('decompiled/s01-initial/' + game + '/disassembly.tsv', 'utf8').trimEnd().split('\n').slice(1);
  for (const row of list) {
    const [address, hex] = row.split('\t');
    assert.equal(read(parseInt(address, 16), hex.length / 2).toString('hex'), hex, address);
  }
  const count = data.readUIntLE(0, countWidth);
  const nameLength = stride - 14;
  let previousEnd = countWidth + count * stride;
  for (let i = 0; i < count; i++) {
    const p = countWidth + i * stride;
    const size = data.readUInt32LE(p + nameLength);
    const start = data.readUInt32LE(p + nameLength + 4);
    assert.ok(data.subarray(p, p + nameLength).includes(0), 'unterminated name');
    assert.ok(start >= previousEnd && start + size <= data.length, 'invalid resource extent');
    previousEnd = start + size;
  }
  console.log(game, list.length, 'instructions match PE,', count, 'bounded DAT entries, WinMain and process callback verified');
  sample(exeName);
  sample(datName);
}
check('smuta', 'SMUTA.EXE', 'SMUTA.DAT', 0x43402c, 0x405fe4, 0x434e14, 0x4052c8, 2, 30);
check('raising-dead', 'Rd.EXE', 'Rd-1.dat', 0x43810c, 0x403db8, 0x438588, 0x4032a4, 4, 270);
