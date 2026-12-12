import assert from 'node:assert/strict';
import {createServer} from 'node:http';
import {readFile} from 'node:fs/promises';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

const dir=resolve(process.env.MINVEX_WEB_DIR ?? 'out/build/wasm-wardrobe/web');
const {chromium}=await import(process.env.MINVEX_PLAYWRIGHT_MODULE
  ? pathToFileURL(process.env.MINVEX_PLAYWRIGHT_MODULE).href : 'playwright');
const files=new Map([
  ['wardrobe.html','text/html'],['minvex.js','text/javascript'],['minvex-native.js','text/javascript'],
  ['minvex-native.wasm','application/wasm'],['minvex-native.data','application/octet-stream']
]);
const server=createServer(async (req,res)=>{
  const name=new URL(req.url,'http://localhost').pathname.slice(1);
  try {
    if (name==='harness') {
      res.setHeader('Content-Type','text/html');
      res.end('<canvas id="wearer" width="384" height="320"></canvas>');
    } else if (files.has(name)) {
      const bytes=await readFile(resolve(dir,name));
      res.setHeader('Content-Type',files.get(name));
      res.end(bytes);
    } else { res.writeHead(404).end(); }
  } catch { res.writeHead(404).end(); }
});
await new Promise(done=>server.listen(0,'127.0.0.1',done));
const origin='http://127.0.0.1:'+server.address().port;
let browser;
try {
  browser=await chromium.launch({
    headless:true, channel:process.env.MINVEX_WARDROBE_BROWSER || undefined,
    args:['--use-angle=swiftshader','--enable-unsafe-swiftshader','--disable-gpu-sandbox']
  });
  const page=await browser.newPage({viewport:{width:900,height:720}});
  const failures=[];
  page.on('pageerror',error=>failures.push(error.message));
  await page.goto(origin+'/wardrobe.html');
  const male=page.getByRole('button',{name:'남성',exact:true});
  await male.waitFor({timeout:60000});
  await male.click();
  assert.equal(await male.getAttribute('aria-pressed'),'true');
  await page.getByRole('button',{name:'롱스커트',exact:true}).click();
  assert.equal(await page.getByRole('button',{name:'롱스커트',exact:true}).getAttribute('aria-pressed'),'true');
  assert.equal(await page.getByRole('alert').textContent(),'');

  await page.goto(origin+'/harness');
  const results=await page.evaluate(async expectAuthored=>{
    const {createViewer}=await import('/minvex.js');
    const canvas=document.querySelector('canvas');
    const viewer=await createViewer({
      canvas,autoStart:false,quality:{preset:'medium',shadow:'off',msaaSamples:1,maxRenderHeight:320}
    });
    const need=(ok,message)=>{if (!ok) throw Error(message);};
    const query=name=>JSON.parse(viewer.sceneQuery(name));
    const send=(name,payload)=>viewer.sceneCommand(name,payload===undefined?'':JSON.stringify(payload));
    const frame=()=>viewer.render(1/30,false);
    const state=()=>query('state');
    const outcomes=[];
    try {
      const controls=query('controls');
      need(viewer.quality.maxSkinJoints===48 && viewer.quality.maxCpuSkinJoints>=64,'missing wide skin fallback');
      need(controls.garments.length===4 && controls.motions.length===4,'incomplete control schema');
      for (const body of [0,1]) {
        send('body',body);
        if (expectAuthored) { need(state().authoredSitting,'the FBX sitting clip was not loaded'); }
        for (const [slot,group] of controls.garments.entries()) {
          for (const [option] of group.options.entries()) {
            send('garment',[slot,option]);
            need(state().garments[slot]===option,'garment selection did not reach C++');
            need(frame().drawCalls>=3,'garment selection did not render');
          }
          send('garment',[slot,0]);
        }
        send('garment',[1,1]);
        const before=canvas.toDataURL();
        send('motion',1);
        for(let i=0;i<8;i++) frame();
        need(state().time>.2 && state().handGoals===0,'walking did not advance once per frame');
        need(canvas.toDataURL()!==before,'the skinned and cloth render did not move');
        send('motion',2);
        for(let i=0;i<8;i++) frame();
        need(state().time>.2 && state().handGoals===0,'running did not preserve the raw arm pose');
        send('motion',3);
        let maxPenetration=0,contacts=0;
        for (let i=0;i<140 && !state().ended;i++) {
          const image=frame();
          need(image.drawCalls>=3,'the wearer or a garment did not render');
          if (state().handGoals===2 && i%3===0) {
            for (const hand of query('handContact')) {
              if (hand.fabric) {
                need(Number.isFinite(hand.errorMeters),'fabric surface has no contact height');
                // An authored hand can approach from above before settling.
                maxPenetration=Math.max(maxPenetration,hand.errorMeters);
                ++contacts;
              }
            }
          }
        }
        need(state().ended && contacts>6,'no supported hands during sitting');
        need(maxPenetration<.004,`moving hand penetrated the current fabric by ${1000*maxPenetration} mm (body ${body})`);
        send('garment',[1,3]);
        for(let i=0;i<18;i++) frame();
        const hands=query('handContact');
        need(state().ended && hands.every(hand=>hand.fabric && Number.isFinite(hand.errorMeters) && Math.abs(hand.errorMeters)<.004),
             'paused hands did not refit the new skirt');
        send('precise',true);
        need(state().precise,'precise mode is unavailable');
        need(frame().drawCalls>=3,'precise contact did not render');
        send('precise',false);
        outcomes.push({body,movingFabricContacts:contacts,maximumPenetrationMm:maxPenetration*1000});
      }
      return outcomes;
    } finally { viewer.dispose(); }
  },process.env.MINVEX_EXPECT_WARDROBE_FBX==='1');
  assert.deepEqual(failures,[]);
  console.log('WebGL2 wardrobe:',results);
} finally {
  await browser?.close();
  server.close();
}
