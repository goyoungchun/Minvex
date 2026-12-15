// Create a reproducible, offline review pack only from a successful capture.
import {createHash} from 'node:crypto';
import {readFileSync, writeFileSync} from 'node:fs';
import {join} from 'node:path';
import assert from 'node:assert/strict';

const folder=process.argv[2];
if(!folder) throw new Error('Usage: node tests/Plugins/BuildStopReview.mjs <scene-check-folder>');
const results=JSON.parse(readFileSync(join(folder,'results.json'),'utf8'));
assert.equal(results.format,'MinvexSceneResults');
assert.equal(results.status,'PASS');
assert.deepEqual([results.width,results.height],[1280,720]);
const checks=results.checks.filter(r=>r.scene==='smartstop');
assert.ok(checks.every(r=>r.pass===true));
for(const metric of ['stateColors','readableSigns','heatAlerts'])
    assert.equal(checks.find(r=>r.name===metric)?.actual,16);
const hash=data=>createHash('sha256').update(data).digest('hex');
const reference=readFileSync(join(import.meta.dirname,'fixtures','Red_bus_RI_jeh.jpg'));
const id=hash(reference);
// Jim Henderson, Red bus RI jeh.jpg, unmodified CC0 reference.
assert.equal(id,'08134479c9619ea7b0bdefaf9f12b16ad8d253fcd6f32fc9b8c59f305adf6c9c');
const images={},signatures={};
for(const look of 'ABCD') for(const state of ['hot','normal','late','recovered']){
    const name='stop-'+look+'-'+state;
    const file=name+'.png';
    assert.ok(checks.some(r=>r.name===name&&r.file===file&&r.unit==='image'&&r.actual===1),file);
    const bytes=readFileSync(join(folder,file));
    assert.equal(bytes.subarray(0,8).toString('hex'),'89504e470d0a1a0a');
    assert.equal(bytes.readUInt32BE(16),1280);
    assert.equal(bytes.readUInt32BE(20),720);
    signatures[name]=hash(bytes);
    images[name]='data:image/png;base64,'+bytes.toString('base64');
}
assert.equal(new Set(Object.values(signatures)).size,16);
const batch=hash(JSON.stringify({reference:id,signatures}));
function render(template,content) {
    const source=readFileSync(join(import.meta.dirname,template),'utf8');
    const marker='/*PACK*/null';
    assert.equal(source.split(marker).length,2);
    writeFileSync(join(folder,template),source.replace(marker,()=>JSON.stringify(content)));
}
const blind=Object.fromEntries(Object.entries(images).filter(([name])=>
    /^stop-([AD]-(hot|normal)|D-late)$/.test(name)));
render('StopReview.html',{batch,images:blind,reference:'data:image/jpeg;base64,'+reference.toString('base64')});
render('StopCompare.html',{batch,images});
writeFileSync(join(folder,'stop-review-manifest.json'),JSON.stringify({
    batch,reference:{sha256:id,source:'https://commons.wikimedia.org/wiki/File:Red_bus_RI_jeh.jpg',
                     author:'Jim Henderson',license:'CC0-1.0'},
    captures:signatures,automaticChecks:{readableSigns:16,stateColors:16,heatAlerts:16}
},null,2)+'\n');
console.log('Review pack:',batch);
