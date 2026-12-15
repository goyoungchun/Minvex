// Original mathematical textures and metre-scale geometry for Minvex.
// Regenerate with node make-surfaces.mjs. No source images, fonts or packages.
import { writeFileSync } from 'node:fs';
import { deflateSync, crc32 } from 'node:zlib';

const gltf = {
    asset: {
        version: '2.0', generator: 'Minvex stop/make-surfaces.mjs',
        extras: {
            source: 'Original procedural geometry and PBR maps. No third-party assets.',
            distribution: 'Same terms as the Minvex QuickStart example.',
            units: 'metres', up: '+Y', origin: 'junction centre', uv: 'TEXCOORD_0'
        }
    },
    scene: 0, scenes: [{ nodes: [0] }], nodes: [{ name: 'street.surfaces', mesh: 0 }],
    meshes: [{ name: 'street.surfaces', primitives: [] }],
    materials: [], images: [], textures: [], accessors: [], bufferViews: []
};

// GLB and PNG each need length-prefixed chunks, in opposite byte orders.
const chunks = [];
let bytes = 0;
function view(data) {
    const pad = (4 - data.length % 4) % 4;
    const index = gltf.bufferViews.push({ buffer: 0, byteOffset: bytes, byteLength: data.length }) - 1;
    chunks.push(data, Buffer.alloc(pad));
    bytes += data.length + pad;
    return index;
}
function png(type, data) {
    const chunk = Buffer.concat([Buffer.from(type), data]);
    const length = Buffer.alloc(4), checksum = Buffer.alloc(4);
    length.writeUInt32BE(data.length);
    checksum.writeUInt32BE(crc32(chunk));
    return Buffer.concat([length, chunk, checksum]);
}
function texture(name, w, h, rgb) {
    const header = Buffer.alloc(13);
    header.writeUInt32BE(w); header.writeUInt32BE(h, 4);
    header[8] = 8; header[9] = 2;
    const scan = Buffer.alloc(h * (1 + 3*w));
    for (let y = 0; y < h; ++y) {
        const row = y * (1 + 3*w);
        for (let x = 0; x < w; ++x) {
            const pixel = rgb(x, y, y*w + x);
            for (let k = 0; k < 3; ++k) {
                scan[row + 3*x + 1 + k] = Math.max(0, Math.min(255, Math.round(pixel[k])));
            }
        }
    }
    const data = Buffer.concat([Buffer.from([137,80,78,71,13,10,26,10]), png('IHDR', header),
        png('IDAT', deflateSync(scan, {level: 9})), png('IEND', Buffer.alloc(0))]);
    const source = gltf.images.push({ name, mimeType: 'image/png', bufferView: view(data) }) - 1;
    return { index: gltf.textures.push({ source }) - 1 };
}

function random(x, y, seed) {
    let n = Math.imul(x, 374761393) ^ Math.imul(y, 668265263) ^ seed;
    n = Math.imul(n ^ (n >>> 13), 1274126177);
    return ((n ^ (n >>> 16)) >>> 0) / 4294967296 - 0.5;
}
const mix = (a,b,t) => a + (b-a)*t;
const smooth = x => x*x*(3-2*x);
// Periodic noise includes the neighbour over the texture boundary. Different
// wavelengths break up repeated marks without seams or extra shader work.
function noise(u, v, count, seed) {
    const x = u*count, y = v*count, i = Math.floor(x), j = Math.floor(y);
    const s = smooth(x-i), t = smooth(y-j);
    const sample = (a,b) => random(a%count, b%count, seed);
    return mix(mix(sample(i,j),sample(i+1,j),s), mix(sample(i,j+1),sample(i+1,j+1),s), t);
}
function maps(name, w, h) {
    const rgb = [], height = [], rough = [];
    const paving = name === 'sidewalk', red = name === 'busLane';
    for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) {
        const u = x/w, v = y/h;
        const weather = noise(u,v,4,293) + noise(u,v,12,817)*.6 + noise(u,v,37,251)*.25;
        const stone = random(x,y,20051) + noise(u,v,158,71)*.8;
        const grit = (stone + Math.max(0,stone-.39)*1.7);
        if (paving) {
            // Staggered 750 x 375 mm pavers with a recessed, chipped bed joint.
            const row = Math.floor(v*12), a = u*6 + .5*(row%2), b = v*12;
            const edge = Math.min(Math.abs(a-Math.round(a))*2, Math.abs(b-Math.round(b))) + stone*.009;
            const seam = smooth(Math.max(0, 1-edge*22));
            const slab = random(Math.floor(a)%6,row,124);
            const color = 164 + slab*25 + weather*22 + grit*31 - seam*68;
            rgb.push([color+4+slab*4, color, color-8]);
            height.push(grit*.18 + .14*slab - seam*.58);
            rough.push(191 + stone*37 + 22*seam);
        } else {
            // Exposed aggregate in resin and worn tyre tracks across the red lane.
            const dist = Math.abs(Math.abs(v-.5+noise(u,v,4,517)*.023)-.346);
            const track = red ? Math.exp(-Math.pow(dist/.055, 2)) : 0;
            const wear = red ? Math.min(1, .12 + .38*track + .68*Math.max(0,grit-.32)) : 0;
            const tone = 78 + 23*weather + grit*35;
            rgb.push([tone + (red ? 88*(1-wear) : -3), tone + (red ? -16+5*wear : 1),
                      tone + (red ? -26+11*wear : 5)]);
            height.push(.21*grit + weather*.46);
            rough.push(203 + stone*45 + weather*39 - track*26);
        }
    }
    const baseColorTexture = texture(name+'.baseColor',w,h,(_x,_y,i) => rgb[i]);
    const normalTexture = texture(name+'.normal',w,h,(x,y) => {
        const z = (a,b) => height[((b+h)%h)*w+(a+w)%w];
        const dx = z(x-1,y)-z(x+1,y), dy = z(x,y-1)-z(x,y+1);
        const k = 127 / Math.hypot(dx,dy,1);
        return [128+k*dx,128+k*dy,128+k];
    });
    const metallicRoughnessTexture = texture(name+'.roughness',w,h,(_x,_y,i) => [255,rough[i],0]);
    return gltf.materials.push({ name, normalTexture,
        pbrMetallicRoughness: { baseColorTexture, metallicRoughnessTexture, metallicFactor: 0 } }) - 1;
}

function accessor(values, components, bounds = false) {
    const indices = components === 1;
    const data = Buffer.alloc(values.length*(indices ? 2 : 4));
    values.forEach((v,i) => indices ? data.writeUInt16LE(v,i*2) : data.writeFloatLE(v,i*4));
    const entry = { bufferView: view(data), componentType: indices ? 5123 : 5126,
        count: values.length/components, type: indices ? 'SCALAR' : 'VEC'+components };
    if (bounds) {
        const coords = [0,1,2].map(k => values.filter((_,i) => i%3 === k));
        entry.min = coords.map(v => Math.min(...v));
        entry.max = coords.map(v => Math.max(...v));
    }
    return gltf.accessors.push(entry) - 1;
}

// Preserve the positions and winding of the untextured studio::Parts boxes.
// Top UVs are world anchored. The bus lanes use local forward/right instead.
function surface(name, w, h, populate) {
    const pos = [], normal = [], uv = [], indices = [];
    const box = (center, size, vertical = false) => {
        for (let axis=0; axis<3; ++axis) for (const sign of [-1,1]) {
            const a=(axis+1)%3, b=(axis+2)%3, n=[0,0,0];
            n[axis]=sign;
            const j=pos.length/3;
            for (const v of [-.5,.5]) for (const u of [-.5,.5]) {
                const p = [...center];
                p[axis]+=sign*size[axis]*.5; p[a]+=u*sign*size[a]; p[b]+=v*size[b];
                pos.push(...p);
                normal.push(...n);
                if (axis===1 && name==='busLane') {
                    const along=vertical ? 2 : 0, across=vertical ? 0 : 2;
                    uv.push((p[along]-center[along])/4.66, .5+(p[across]-center[across])/2.28);
                } else {
                    const metres = name==='sidewalk' ? 4.5 : 5.36;
                    uv.push(p[axis===0?2:0]/metres, p[axis===1?2:1]/metres);
                }
            }
            indices.push(j,j+1,j+3,j,j+3,j+2);
        }
    };
    populate(box);
    const attributes = { POSITION: accessor(pos,3,true), NORMAL: accessor(normal,3), TEXCOORD_0: accessor(uv,2) };
    gltf.meshes[0].primitives.push({ attributes, indices: accessor(indices,1), material: maps(name,w,h) });
}
const edge=54, block=31.5;
surface('asphalt',512,512,box => box([0,-.07,0],[2*edge,.13,2*edge]));
surface('sidewalk',512,512,box => {
    const lo = i => i ? (i-2)*block + (i===2 ? 2.6 : 3.25) : -edge;
    for (let i=0;i<4;++i) for (let j=0;j<4;++j) {
        const x=(lo(i)-lo(3-i))*.5, z=(lo(j)-lo(3-j))*.5;
        box([x,.092,z],[-lo(3-i)-lo(i)-.53,.04,-lo(3-j)-lo(j)-.53]);
    }
});
surface('busLane',512,256,box => {
    for (const bay of [-10.85,10.85]) {
        box([bay,.007,1.37],[9.32,.01,2.28]);
        box([-1.37,.007,bay],[2.28,.01,9.32],true);
    }
});
gltf.buffers = [{ byteLength: bytes }];
let json = JSON.stringify(gltf);
json = json.padEnd((json.length+3)&~3);
const prefix = Buffer.alloc(20), binary = Buffer.alloc(8);
prefix.write('glTF'); prefix.writeUInt32LE(2,4);
prefix.writeUInt32LE(28+json.length+bytes,8); prefix.writeUInt32LE(json.length,12);
prefix.write('JSON',16);
binary.writeUInt32LE(bytes); binary.write('BIN',4);
writeFileSync(new URL('surfaces.glb',import.meta.url),Buffer.concat([prefix,Buffer.from(json),binary,...chunks]));
