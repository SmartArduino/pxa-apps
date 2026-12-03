// SPDX-License-Identifier: MIT
// Run with node file-view.mjs <packaged main.wasm>.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {WASI} from 'node:wasi';

const wasi = new WASI({version:'preview1'});
const pending = new Map();
const closed = [];
const fsCalls = [];
const imports = {wasi_snapshot_preview1:wasi.wasiImport, 'pxa.core.v2':{pxa_call(route,token,address,size) {
    const service = route & 0xffff, op = route >>> 16;
    const payload = Buffer.from(app.memory.buffer,address,size);
    if (service === 21 && op === 6) {
        assert.equal(payload.readUInt16LE(8),3); // FILE
        pending.set(payload.readBigUInt64LE(),token);
    } else if (service === 1 && op === 2) {
        closed.push(payload.readBigUInt64LE());
    } else if (service === 5) {
        fsCalls.push(op);
    }
    return 0;
}}};
const {instance} = await WebAssembly.instantiate(readFileSync(process.argv[2]),imports);
const app = instance.exports;
wasi.initialize(instance);

function call(fn,data) {
    const address=app.malloc(data.length);
    Buffer.from(app.memory.buffer,address,data.length).set(data);
    const result=fn(address,data.length);
    app.free(address);
    return result;
}
function record(tag,value) {
    const header=Buffer.alloc(4);
    header.writeUInt16LE(tag); header.writeUInt16LE(value.length,2);
    return Buffer.concat([header,value]);
}
function u32(n) { const v=Buffer.alloc(4); v.writeUInt32LE(n); return v; }
const geometry=[1,480,854,98304,65536].map((n,i)=>record(i+1,u32(n)));
for (const [i,length] of [16,1,1,8,8,4].entries()) geometry.push(record(i+6,Buffer.alloc(length)));
assert.equal(call(app.pxa_app_start,record(8,Buffer.concat(geometry))),0);

function event(service,opcode,token,payload) {
    const h=Buffer.alloc(20);
    h.writeUInt16LE(service); h.writeUInt16LE(opcode,2); h.writeBigUInt64LE(token,4);
    h.writeUInt32LE(payload.length,12);
    return call(app.pxa_app_on_event,Buffer.concat([h,payload]));
}
function view(handle,name,size) {
    const header=Buffer.alloc(20);
    header.writeBigUInt64LE(handle,4); header.writeBigUInt64LE(BigInt(size),12);
    assert.equal(event(17,0x8006,0n,Buffer.concat([header,Buffer.from(name)])),1);
}
function complete(source,image) {
    const descriptor=Buffer.alloc(40);
    descriptor.writeBigUInt64LE(image,4);
    descriptor[12]=4; descriptor[13]=7; descriptor.writeUInt16LE(1,14);
    descriptor.writeUInt16LE(32,16); descriptor.writeUInt16LE(32,18);
    descriptor.writeUInt32LE(4170,20); descriptor.writeUInt32LE(4096,24); descriptor.writeUInt32LE(4200,28);
    descriptor.writeUInt16LE(64,32); descriptor.writeUInt16LE(64,34); descriptor.writeUInt32LE(100,36);
    assert.equal(event(21,6,pending.get(source),descriptor),1);
}
const [first,second,empty,imgA,imgB]=[1n,2n,3n,4n,5n].map(n=>0x100000000n+n);
view(first,'海边.jpg',100);
view(second,'夜景.png',100);
assert.deepEqual([...pending.keys()],[first,second]);
complete(second,imgB);
complete(first,imgA); // A late reply must release the old image and preserve the new one.
assert.ok(closed.includes(imgA));
assert.ok(!closed.includes(imgB));
view(empty,'空文件.png',0);
assert.ok(closed.includes(imgB));
assert.ok(!pending.has(empty));
assert.deepEqual(fsCalls,[]);
app.pxa_app_stop(0);
for (const handle of [first,second,empty,imgA,imgB]) assert.equal(closed.filter(h=>h===handle).length,1);
console.log('JPEG and PNG VIEW handles, superseded decode, zero size and exactly-once release passed.');
