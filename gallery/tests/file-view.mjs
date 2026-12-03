// SPDX-License-Identifier: MIT
// Run with node file-view.mjs <packaged main.wasm>.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {WASI} from 'node:wasi';

const wasi = new WASI({version:'preview1'});
const pending = new Map();
const closed = [];
const fsCalls = [];
let generation, canvas, imageBox;
const imports = {wasi_snapshot_preview1:wasi.wasiImport, 'pxa.core.v2':{pxa_call(route,token,address,size) {
    const service = route & 0xffff, op = route >>> 16;
    const payload = Buffer.from(app.memory.buffer,address,size);
    if (service === 3 && op === 1) {
        generation=payload.readUInt32LE(4);
    } else if (service === 3 && op === 8) {
        canvas=payload.readUInt32LE(4);
        for (let at=12; at<payload.length; at+=4+payload.readUInt16LE(at+2)) {
            if (payload[at]===11) imageBox=[0,4,8,12].map(offset=>payload.readInt32LE(at+4+offset));
        }
    } else if (service === 21 && op === 6) {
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
assert.equal(event(17,0x8005,0n,Buffer.from([1])),1);
const originalBox=imageBox;
assert.ok(originalBox && originalBox[2]>0);
function pointer(id,phase,x,y) {
    const p=Buffer.alloc(36);
    p.writeUInt32LE(1); p.writeUInt32LE(canvas,4); p.writeUInt32LE(generation,8);
    p.writeUInt16LE(7,12); p[24]=id; p[25]=phase; p.writeInt32LE(x,28); p.writeInt32LE(y,32);
    assert.equal(event(3,0x8001,0n,p),1);
}
// Change orientation, distance and report order without lifting the fingers.
// All orientations describe the same circle around (160,285).
function pose(dx,dy,phase=1,order=[0,1]) {
    for (const id of order) {
        const sign=id ? 1 : -1;
        pointer(id,phase,160+sign*dx,285+sign*dy);
    }
}
pose(0,20,0);
pose(20,0); // Temporarily closer after only one MOVE, then back to the starting distance.
assert.deepEqual(imageBox,originalBox);
for (const [dx,dy] of [[0,40],[24,32],[40,0]]) {
    pose(dx,dy,1,[1,0]);
    assert.equal(imageBox[2],originalBox[2]*2);
}
pose(120,0); // 6x requested, 4x displayed.
assert.equal(imageBox[2],originalBox[2]*4);
pose(0,40);
assert.equal(imageBox[2],originalBox[2]*2);
pose(0,20); pose(0,20,2);
assert.deepEqual(imageBox,originalBox);
pose(0,20,0);
pointer(1,2,160,345); // A coalesced last movement can arrive with UP.
assert.equal(imageBox[2],originalBox[2]*2);
pointer(0,2,160,265);
view(empty,'空文件.png',0);
assert.ok(closed.includes(imgB));
assert.ok(!pending.has(empty));
assert.deepEqual(fsCalls,[]);
app.pxa_app_stop(0);
for (const handle of [first,second,empty,imgA,imgB]) assert.equal(closed.filter(h=>h===handle).length,1);
console.log('JPEG/PNG VIEW, resource lifetime and two-pointer zoom regressions passed.');
