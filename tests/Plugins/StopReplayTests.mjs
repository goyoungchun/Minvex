// Render each simulated second of the HTTP fixture, including the gaps.
// The sample clock and submission clock stay explicitly unmeasured.
import assert from 'node:assert/strict';
import {execFile} from 'node:child_process';
import {mkdirSync, mkdtempSync, readFileSync, writeFileSync} from 'node:fs';
import {join, resolve} from 'node:path';
import {promisify} from 'node:util';
import {auditTemperature} from '../../examples/SdkConsumer/AuditTemperature.mjs';

const run = promisify(execFile);
const [viewer, folder, mode] = process.argv.slice(2);
if (!viewer || !folder || (mode && mode !== '--generate'))
    throw new Error('Usage: node StopReplayTests.mjs <viewer> <soak folder> [--generate]');
let source = folder;
if (mode === '--generate') {
    mkdirSync(folder, {recursive:true});
    source = mkdtempSync(join(folder,'soak-'));
    await run(process.execPath,[join(import.meta.dirname,'TemperatureBridgeTests.mjs'),'--soak',source],
              {windowsHide:true,timeout:30000});
}
const fixture = JSON.parse(readFileSync(join(source, 'report.json'), 'utf8'));
assert.equal(fixture.simulatedSeconds, 1800);
const recording = join(source, 'bridge.csv');
const dir = mkdtempSync(join(source, 'render-'));
const table = path => readFileSync(path, 'utf8').trim().split(/\r?\n/).slice(1).map(line => line.split(',').map(Number));
const expected = table(join(source, 'expected-submissions.csv'));
const results = {clock:'simulated', realDeviceTested:false, samplePeriodSeconds:1, variants:{}};
console.log(dir);
for (const look of ['A','D']) {
    const submissions = join(dir, look + '.csv');
    const {stdout,stderr} = await run(resolve(viewer), ['--look', look, '--step-replay',
        '--seconds', String(fixture.simulatedSeconds), '--replay', recording, '--audit', submissions],
        {windowsHide:true,timeout:180000});
    assert.doesNotMatch(stderr, /Using A\./);
    writeFileSync(join(dir, look + '.log'), stdout + stderr);
    const report = auditTemperature(recording, submissions);
    assert.ok(report.ok && !report.completed30Minutes && report.within100ms === null);
    assert.deepEqual(table(submissions), expected);
    // At an exact three-second boundary recovery is effective on that same frame.
    const visibleGaps = fixture.expectedExpiryAndRecoverySeconds.filter(([start,end]) => start < end);
    const changes = Array.from(stdout.matchAll(/^t=([\d.]+) .* C (NORMAL|HIGH|DELAYED)$/gm),
                               ([,time,state]) => [Number(time),state]);
    const gaps = changes.flatMap(([t,state], i) => state === 'DELAYED' ? [[t,changes[i+1]?.[0]]] : []);
    assert.deepEqual(gaps, visibleGaps);
    results.variants[look] = {frames:fixture.simulatedSeconds, gaps, changes, report};
    console.log(look, report.submitted, 'matching submissions,', gaps.length, 'visible gaps');
}
assert.deepEqual(results.variants.A.changes, results.variants.D.changes);
writeFileSync(join(dir,'results.json'), JSON.stringify(results,null,2)+'\n');
