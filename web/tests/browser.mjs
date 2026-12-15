import {createServer} from 'node:http';
import {readFile} from 'node:fs/promises';
import {resolve, join} from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

const root = fileURLToPath(new URL('../../', import.meta.url));
const artifact = resolve(process.env.MINVEX_WEB_DIR ?? join(root, 'out/build/wasm-release/web'));
function unavailable(reason) {
  console.log(reason);
  process.exit(77);
}
const playwright = process.env.MINVEX_PLAYWRIGHT_MODULE ? pathToFileURL(process.env.MINVEX_PLAYWRIGHT_MODULE).href : 'playwright';
const {chromium, firefox} = await import(playwright).catch(error => {
  if (error.code === 'ERR_MODULE_NOT_FOUND' && error.message.includes("Cannot find package 'playwright'"))
    unavailable('Playwright is not installed. Install the web test dependencies.');
  throw error;
});
const ribbon = JSON.parse(await readFile(join(root, 'examples/assets/MorphRibbon.gltf'), 'utf8'));
ribbon.scenes[0].nodes = ribbon.scenes[0].nodes.filter(node => node !== 4);
const external = structuredClone(ribbon);
const binary = Buffer.from(external.buffers[0].uri.split(',')[1], 'base64');
external.buffers[0].uri = '../shared/ribbon%20data.bin';
const virtual = new Map([
  ['/fixtures/morph.gltf', Buffer.from(JSON.stringify(ribbon))],
  ['/fixtures/nested/model.gltf', Buffer.from(JSON.stringify(external))],
  ['/fixtures/shared/ribbon data.bin', binary],
]);
const server = createServer(async (request, response) => {
  try {
    const path = decodeURIComponent(new URL(request.url, 'http://local').pathname);
    if (path === '/harness') {response.setHeader('Content-Type', 'text/html');response.end('<canvas id="test" style="width:256px;height:256px" width="256" height="256"></canvas>');return;}
    if (path === '/slow.glb') {await new Promise(done => setTimeout(done, 200));}
    let data = virtual.get(path), file;
    if (!data) {
      const base = path.startsWith('/assets/') || path === '/slow.glb' ? join(root, 'examples/assets') : artifact;
      file = resolve(base, path === '/slow.glb' ? 'SharedBox.glb' : path.replace(/^\/assets\//, '').replace(/^\//, ''));
      if (!file.startsWith(base + '/') && !file.startsWith(base + '\\')) throw Error('outside root');
      data = await readFile(file);
    }
    response.setHeader('Content-Type', path.endsWith('.wasm') ? 'application/wasm' : path.endsWith('.js') ? 'text/javascript' : path.endsWith('.html') ? 'text/html' : 'application/octet-stream');
    response.end(data);
  } catch {response.writeHead(404);response.end('missing');}
});
await new Promise(done => server.listen(0, '127.0.0.1', done));
const url = `http://127.0.0.1:${server.address().port}`;
const requested = process.env.MINVEX_BROWSERS?.split(',') ?? ['chromium'];
const testScene = process.env.MINVEX_TEST_WEB_SCENE === '1';

// Install after the viewer has created its WebGL context. Keep both frames
// inside the page so the test only transfers the number of changed pixels.
function installPixelChecks() {
  const canvas = document.querySelector('canvas');
  const gl = canvas.getContext('webgl2');
  if (!gl) throw Error('Missing WebGL2 context');
  window.readCanvas = () => {
    if (gl.isContextLost()) throw Error('WebGL context lost during readback');
    const data = new Uint8Array(canvas.width * canvas.height * 4);
    gl.readPixels(0, 0, canvas.width, canvas.height, gl.RGBA, gl.UNSIGNED_BYTE, data);
    const code = gl.getError();
    if (code !== gl.NO_ERROR) throw Error(`WebGL readback error ${code.toString(16)}`);
    return data;
  };
  window.changed = (a, b) => {
    if (a.length !== b.length) throw Error('Canvas size changed during comparison');
    let count = 0;
    for (let i = 0; i < a.length; i += 4) {
      if (Math.abs(a[i]-b[i]) + Math.abs(a[i+1]-b[i+1]) + Math.abs(a[i+2]-b[i+2]) > 12) ++count;
    }
    return count;
  };
}

try {
  for (const name of requested) {
    const launch = name === 'firefox' ? firefox.launch({headless: true, firefoxUserPrefs: {'webgl.force-enabled': true, 'gfx.webrender.software': true}}) : chromium.launch({headless: true, channel: name === 'edge' ? 'msedge' : name === 'chromium' ? undefined : 'chrome', args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--disable-gpu-sandbox']});
    const browser = await launch.catch(error => {
      if (/Executable doesn't exist|distribution .* is not found/i.test(error.message))
        unavailable(name + ' browser executable is not installed.');
      throw error;
    });
    try {
      const page = await browser.newPage();const errors = [];
      page.on('pageerror', error => errors.push(error.message));
      page.on('console', message => {if ((message.type()==='error' || message.text().includes('INVALID_')) && !message.text().includes('404')) console.error(message.text());});
      await page.goto(`${url}/harness`);
      await page.evaluate(async () => {
        const {createViewer, MinvexError} = await import('/minvex.js');
        const check = (condition, message) => {if (!condition) throw Error(message);};
        const expect = async (code, work) => {try {await work();} catch (error) {check(error instanceof MinvexError && error.code === code, `Expected ${code}: ${error.code} ${error.message}`);return error;}throw Error(`Missing ${code}`);};
        const canvas = document.querySelector('canvas');
        window.viewer = await createViewer({canvas, autoStart: false});
        const startup = viewer.quality;
        check(startup.pbr && startup.fxaa && !startup.postProcessing && startup.shadow===0 && startup.adjustments.some(({field}) => field==='shadow'),
          'Default Web quality retains PBR and LDR FXAA and reports unavailable shadows');
        viewer.render();
        viewer.setQuality({preset:'medium', shadow:'off', targetFps:0, pbr:true});
        window.check = check;window.expect = expect;
        window.pixels = () => {viewer.render();return readCanvas();};
        check(!crossOriginIsolated, 'Single-thread build must work without COOP/COEP');
        await expect('InvalidState',()=>createViewer({canvas}));
      });
      await page.evaluate(installPixelChecks);
      if (testScene) {
        await page.evaluate(async () => {
          const {createViewer} = await import('/minvex.js');
          const canvas = document.querySelector('canvas');
          const initial = pixels();
          const corner = initial.subarray(0, 4);
          check(initial.some((value, index) => index % 4 !== 3 && value !== corner[index % 4]), 'C++ initialization did not render geometry');
          await expect('InvalidArgument', () => viewer.sceneCommand('turn', 'up'));
          await expect('InvalidArgument', () => viewer.sceneCommand('', 'right'));
          check(changed(initial, pixels()) === 0, 'Rejected command moved the scene');
          viewer.sceneCommand('turn', 'right');
          check(changed(initial, pixels()) === 0, 'A zero-delta tick advanced the arm');
          viewer.render(.2);
          const moved = pixels();
          check(changed(initial, moved) > 100, 'C++ frame callback did not move the arm');

          const extension = canvas.getContext('webgl2').getExtension('WEBGL_lose_context');
          check(extension, 'Context loss extension');
          const contextEvent = (name, action) => new Promise(done => {
            canvas.addEventListener(name, () => setTimeout(done, 20), {once: true});
            action();
          });
          await contextEvent('webglcontextlost', () => extension.loseContext());
          await expect('InvalidState', () => viewer.render());
          await contextEvent('webglcontextrestored', () => extension.restoreContext());
          check(changed(moved, pixels()) === 0, 'Restoration reset the C++ scene');
          viewer.sceneCommand('turn', 'left');
          viewer.render(.2);
          check(changed(initial, pixels()) === 0, 'C++ commands did not resume after restoration');

          viewer.sceneCommand('turn', 'right');
          viewer.render(.2);
          viewer.dispose();
          await expect('InvalidState', () => viewer.sceneCommand('turn', 'right'));
          window.viewer = await createViewer({canvas, autoStart: false, quality: {preset:'medium', shadow:'off', targetFps:0, pbr:true}});
          check(changed(initial, pixels()) === 0, 'A new Viewer inherited the previous C++ scene');
          viewer.dispose();
        });
        // Keep both controls visible while bounding software rendering cost on CI.
        await page.setViewportSize({width:368,height:480});
        await page.goto(`${url}/procedural.html`);
        const turn = page.getByRole('button', {name: 'Turn right'});
        const alert = page.getByRole('alert');
        await page.waitForFunction(() => !document.querySelector('[data-turn="right"]').disabled ||
          document.querySelector('[role="alert"]').textContent);
        assert.equal(await alert.textContent(), '');
        await page.evaluate(installPixelChecks);
        const turnStart = performance.now();
        const before = await page.evaluateHandle(() => readCanvas());
        await turn.click();
        // The click handler renders the first step synchronously. Read the
        // preserved drawing buffer once, without waiting for another rAF.
        assert.equal(await alert.textContent(), '');
        assert.equal(errors.length,0,errors.join('\n'));
        const {width, height, turnPixels} = await page.evaluate(initial => {
          const {width, height} = document.querySelector('canvas');
          return {width, height, turnPixels: changed(initial, readCanvas())};
        }, before);
        const turnMs = Math.round(performance.now() - turnStart);
        await before.dispose();
        assert.ok(turnPixels > 100, `Turn right changed only ${turnPixels} pixels at ${width}x${height} in ${turnMs}ms`);
        console.log(JSON.stringify({browser:name,cppScene:true,contextRestored:true,disposed:true,width,height,turnPixels,turnMs}));
        continue;
      }
      const rack = {};
      for (const name of ['rack.bindings.json','rack.json','rack.behavior.json','rack.scene.behavior.json'])
        rack[name] = await readFile(join(root, 'examples/SdkConsumer', name), 'utf8');
      const core = await page.evaluate(async rack => {
        await expect('UnsupportedFeature', () => viewer.sceneCommand('turn', 'right'));
        const base = pixels();
        const box = await viewer.loadModel('/assets/SharedBox.glb');
        const image = pixels();check(changed(base,image)>100,'GLB did not produce Canvas pixels');
        box.setUserKey('box');
        check(box.info.userKey==='box','Missing scene key');
        if (viewer.pluginsAvailable) {
          const bindings = JSON.stringify({format:'MinvexDataBindings',version:1,bindings:[
            {object:'box',channel:'level',property:'scale.y',scale:0.5}]});
          const samples = '[{"time":0,"level":2},{"time":1,"level":4}]';
          const script = JSON.stringify({format:'MinvexBehavior',version:1,steps:[
            {id:'hide',event:'hide',object:'box',actions:[{kind:'show',object:'box',visible:false}]},
            {id:'show',event:'show',object:'box',actions:[{kind:'show',object:'box',visible:true}]}]});
          await expect('InvalidData',()=>viewer.registerReplay('r',bindings,'[]'));
          await expect('InvalidData',()=>viewer.registerBehavior('b','{"version":1,"version":2}'));
          check(viewer.plugins.length===0,'Invalid plugins were retained');
          viewer.registerReplay('r',bindings,samples);
          viewer.registerBehavior('b',script);
          await expect('InvalidArgument',()=>viewer.registerBehavior('r',script));
          const stopped=viewer.plugins;
          viewer.startPlugins();
          check(stopped.map(p=>p.module).join(',')==='data_binding,behavior' && !stopped[0].active &&
            viewer.plugins.every(p=>p.active && p.apiVersion===1),'Incorrect registry snapshot');
          await expect('InvalidState',()=>viewer.clearPlugins());
          viewer.tickPlugins(1);
          check(box.info.scale[1]===2 && changed(image,pixels())>50,'Replay did not change WebGL output');
          viewer.postPluginEvent('hide','box');
          viewer.tickPlugins(0);
          check(!box.info.visible && changed(image,pixels())>100,'Behavior did not hide the model');
          viewer.postPluginEvent('show','box');
          viewer.postPluginEvent('seek','r',0);
          viewer.tickPlugins(0);
          check(box.info.visible && changed(image,pixels())===0,'Plugin reset did not restore the image');
          viewer.stopPlugins();
          viewer.clearPlugins();
          check(viewer.plugins.length===0,'Registry not cleared');

          const warning = box.clone();
          box.setUserKey('rack');
          warning.setUserKey('warning');
          viewer.registerReplay('sensors',rack['rack.bindings.json'],rack['rack.json']);
          const original = JSON.stringify(viewer.plugins);
          const error = await expect('UnsupportedFeature',()=>viewer.registerBehavior('layout',rack['rack.behavior.json']));
          for (const token of ['behavior','layout','ready','text','UiCanvas'])
            check(error.message.includes(token), 'Missing diagnostic: '+token);
          check(JSON.stringify(viewer.plugins)===original && box.info.scale[1]===1 && warning.info.visible,
            'Rejected script changed the registry or scene');
          viewer.registerBehavior('scene',rack['rack.scene.behavior.json']);
          box.setTransform({position:[1,0,0]});
          viewer.startPlugins();
          check(!warning.info.visible,'Unexpected warning at time zero');
          viewer.postPluginEvent('reset');
          viewer.tickPlugins(1);
          check(box.info.position[0]===0 && box.info.scale[1]===2.5 && warning.info.visible,'Rack replay or reset failed');
          viewer.stopPlugins();
          viewer.registerBehavior('late',JSON.stringify({format:'MinvexBehavior',version:1,steps:[
            {id:'bad',at:1,actions:[{kind:'show',object:'missing',visible:false}]}]}));
          viewer.startPlugins();
          check(!warning.info.visible && box.info.scale[1]===1,'Replay did not restart');
          await expect('InvalidHandle',()=>viewer.tickPlugins(1));
          check(viewer.plugins.every(p=>!p.active) && box.info.scale[1]===2.5 && warning.info.visible,
            'Runtime failure did not preserve earlier writes and stop all plugins');
          viewer.clearPlugins();
          warning.remove();
          box.setTransform({scale:[1,1,1]});
        } else {
          await expect('UnsupportedFeature',()=>viewer.startPlugins());
        }
        box.setUserKey('');
        const quality = viewer.quality;check(quality.backend==='WebGL2' && quality.pbr && quality.maxSkinJoints===48,'Web capability contract');
        box.setMaterial({metallic:.2,roughness:.3,baseColor:[.9,.2,.1,1]});check(changed(image,pixels())>50,'PBR override did not affect pixels');
        const beforeEmission=pixels();
        box.setMaterial({emissiveFactor:[.05,.7,.3],emissiveStrength:2});
        const emission=pixels();check(changed(beforeEmission,emission)>50,'emissive factor did not affect WebGL pixels');
        viewer.setQuality({preset:'medium',pbr:false,shadow:'off',targetFps:0});
        check(!viewer.quality.pbr && changed(emission,pixels())>50,'PBR off did not bypass WebGL emission');
        viewer.setQuality({preset:'medium',pbr:true,shadow:'off',targetFps:0});
        check(viewer.quality.pbr && changed(emission,pixels())===0,'PBR reactivation did not restore WebGL emission');
        box.setMaterial({emissiveStrength:0});
        const materialPixels=pixels();
        for (const index of [.5,4294967296,-4294967296]) await expect('InvalidArgument',()=>box.setMaterial({metallic:1},index));
        check(changed(materialPixels,pixels())===0,'Rejected material index mutated another material');
        const beforeCamera=pixels();viewer.setCamera({position:[3,2,4],target:[0,0,0]});check(changed(beforeCamera,pixels())>50,'Camera edit did not affect pixels');
        const beforeWheel=pixels();document.querySelector('canvas').dispatchEvent(new WheelEvent('wheel',{deltaY:100,cancelable:true}));check(changed(beforeWheel,pixels())>10,'Canvas wheel control');
        await expect('UnsupportedFeature',()=>viewer.setQuality({preset:'medium',shadow:'pcss',allowFallback:false}));
        check(viewer.quality.shadow===0,'Rejected quality modified applied state');
        await expect('InvalidArgument',()=>viewer.setQuality({unknown:true}));
        for (const value of [{targetFps:1.5},{msaaSamples:1.9},{targetFps:4294967296}]) await expect('InvalidArgument',()=>viewer.setQuality(value));
        viewer.setQuality({preset:'high',allowFallback:true});check(viewer.quality.shadow===0 && !viewer.quality.postProcessing && viewer.quality.adjustments.length>=2,'Web High fallback did not report disabled native features');
        viewer.setQuality({preset:'medium',shadow:'off',targetFps:0,pbr:true});box.remove();
        await expect('InvalidHandle',()=>box.info);
        window.model = await viewer.loadModel('/fixtures/nested/model.gltf');
        model.playAnimation('Bend');model.seekAnimation(0);const start=pixels();model.seekAnimation(.5);check(changed(start,pixels())>15,'GPU Skinning did not animate');
        model.pauseAnimation();model.stopAnimation();const noMorph=pixels();model.setMorphWeights(3,[.8,.2]);check(changed(noMorph,pixels())>15,'CPU Morph did not affect WebGL geometry');
        for (const node of [3.5,4294967299,-4294967293]) {
          await expect('InvalidArgument',()=>model.setMorphWeights(node,[0,0]));
          await expect('InvalidArgument',()=>model.clearMorphWeights(node));
        }
        check(Math.abs(model.info.morphNodes[0].weights[0]-.8)<.001,'Rejected node index mutated a valid Morph node');
        for (const clip of [.5,4294967296,-4294967296]) await expect('InvalidArgument',()=>model.playAnimation(clip));
        const clone=model.clone();model.setTransform({position:[-1.3,0,0]});clone.setTransform({position:[1.3,0,0]});clone.setMorphWeights(3,[0,0]);viewer.setCamera({position:[0,1,6],target:[0,1,0],orthographicHeight:4});const paired=pixels();
        model.setMorphWeights(3,[.1,0]);const isolated=pixels();check(changed(paired,isolated)>10,'Shared model Morph update had no effect');check(clone.info.morphNodes[0].weights[0]===0,'Instance Morph state leaked');
        let independent=true;for(let y=0;y<256;y++)for(let x=128;x<256;x++)for(let c=0;c<4;c++)independent&&=paired[(y*256+x)*4+c]===isolated[(y*256+x)*4+c];check(independent,'Independent instance pixels changed');
        clone.remove();model.setTransform({position:[0,0,0]});
        model.playBlendTree({samples:[{clip:0,x:0},{clip:1,x:1}]});model.setBlendParameter('Speed',.25);model.seekBlendTree(.5);check(Math.abs(model.info.blendWeights[0]-.75)<.001,'Blend Tree weights');pixels();
        model.setAdditiveAnimation(1,.5);model.seekAdditive(.5);pixels();model.clearAdditiveAnimation();
        model.playAnimation(0);model.setAnimationEvents(0,[{time:.2,name:'step',payload:'왼발'}]);model.seekAnimation(.4,true);viewer.render();const events=viewer.pollAnimationEvents();check(events.length===1 && events[0].payload==='왼발','Animation polling event');
        await expect('InvalidArgument',()=>model.setMorphWeights(3,[NaN,0]));
        await expect('AssetLoad',()=>viewer.loadModel('/assets/missing.glb'));
        await expect('InvalidData',()=>viewer.loadBuffer(new Uint8Array([0,1,2]),{name:'bad.glb'}));
        await expect('InsufficientResource',()=>viewer.loadBuffer(new ArrayBuffer(64*1024*1024+1)));
        const gltfDocument=await (await fetch('/fixtures/nested/model.gltf')).json();await expect('AssetLoad',()=>viewer.loadBuffer(new TextEncoder().encode(JSON.stringify(gltfDocument)),{name:'missing.gltf'}));
        return {pixelChecks:true,plugins:viewer.pluginsAvailable,events:events.length};
      }, rack);
      assert.equal(core.plugins,process.env.MINVEX_EXPECT_PLUGINS!=='off','Unexpected Web plugin configuration');
      const lifecycle = await page.evaluate(async () => {
        const json=await (await fetch('/fixtures/morph.gltf')).arrayBuffer();const file=new File([json],'사용자.gltf');const input=document.createElement('input');input.type='file';input.multiple=true;const transfer=new DataTransfer();transfer.items.add(file);input.files=transfer.files;
        const fromFile=await viewer.loadFiles(input.files);check(fromFile.info.clips.length>0,'Browser File Input');fromFile.remove();
        class Unreadable extends File {async arrayBuffer(){throw new DOMException('read failed','NotReadableError');}}
        await expect('AssetLoad',()=>viewer.loadFiles([new Unreadable([''],'unreadable.gltf')]));
        model.seekAnimation(0);viewer.start();await new Promise(done=>setTimeout(done,100));viewer.stop();check(model.info.time>0,'Browser frame loop did not advance animation');const stoppedTime=model.info.time;await new Promise(done=>setTimeout(done,40));check(model.info.time===stoppedTime,'stop did not cancel animation frames');
        viewer.start();
        const extension=document.querySelector('canvas').getContext('webgl2').getExtension('WEBGL_lose_context');check(extension,'Context loss extension');
        await new Promise(done=>{document.querySelector('canvas').addEventListener('webglcontextlost',()=>setTimeout(done,20),{once:true});extension.loseContext();});
        await expect('InvalidState',()=>viewer.render());
        viewer.stop();const lostTime=model.info.time;
        const lostError=document.querySelector('canvas').getContext('webgl2').getError();check(lostError===0x9242 || lostError===0,'Unexpected context-loss error');
        await new Promise(done=>{document.querySelector('canvas').addEventListener('webglcontextrestored',()=>setTimeout(done,20),{once:true});extension.restoreContext();});
        check(model.info.clips.length>0 && pixels().length>0,'Context restoration lost CPU state or rendering');
        await new Promise(done=>setTimeout(done,40));check(model.info.time===lostTime,'Explicit stop during context loss was not preserved');
        check(viewer.lastError===null,'Expected context loss became an asynchronous rendering error');
        const deferred=await (await fetch('/fixtures/nested/model.gltf')).json();deferred.images=[...(deferred.images??[]),{uri:'must-not-resolve.png'}];
        let release,resolveCalls=0;
        const resolving=viewer.loadBuffer(new TextEncoder().encode(JSON.stringify(deferred)),{name:'cancel.gltf',resolve:()=>++resolveCalls===1 ? new Promise(done=>{release=done;}):new Uint8Array()});
        let releaseFile;class Deferred extends File {arrayBuffer(){return new Promise(done=>{releaseFile=done;});}}
        const reading=viewer.loadFiles([new Deferred([''],'pending.gltf')]);
        const pending=viewer.loadModel('/slow.glb');viewer.dispose();release(new Uint8Array());releaseFile(json);
        await expect('InvalidState',()=>resolving);check(resolveCalls===1,'Disposed load started another dependency resolver');
        await expect('InvalidState',()=>reading);
        await expect('InvalidState',()=>pending);await expect('InvalidState',()=>model.info);viewer.dispose();
        const {createViewer}=await import('/minvex.js');
        let callbacks=0;window.next=await createViewer({canvas:document.querySelector('canvas'),autoStart:false,onEvent:()=>{if(callbacks++===0)throw new Error('callback detail');throw 0;}});
        const animated=await next.loadModel('/fixtures/morph.gltf');animated.playAnimation(0);animated.setAnimationEvents(0,[{time:.2,name:'step'}]);animated.seekAnimation(.4,true);
        try {next.render();throw Error('Missing callback failure');}catch(error){check(error.code==='CallbackFailure' && error.cause.message==='callback detail','JS callback cause');}
        animated.seekAnimation(0);animated.seekAnimation(.4,true);try {next.render();throw Error('Missing primitive callback failure');}catch(error){check(error.code==='CallbackFailure' && error.cause===0,'Primitive callback cause');}
        next.dispose();return {fileInput:true,contextRestored:true,disposed:true};
      });
      assert.equal(errors.length,0,errors.join('\n'));
      console.log(JSON.stringify({browser:name,browserVersion:browser.version(),...core,...lifecycle}));
    } finally {await browser.close();}
  }
} finally {await new Promise(done=>server.close(done));}
