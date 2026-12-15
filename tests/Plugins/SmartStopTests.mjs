// Desktop-only integration. Use a fresh directory for each recorded run.
import assert from 'node:assert/strict';
import {execFile} from 'node:child_process';
import {mkdirSync, mkdtempSync, writeFileSync} from 'node:fs';
import {join, resolve} from 'node:path';
import {setTimeout as wait} from 'node:timers/promises';
import {promisify} from 'node:util';
import {auditTemperature} from '../../examples/SdkConsumer/AuditTemperature.mjs';

const run = promisify(execFile);
const [viewer, parent] = process.argv.slice(2);
if (!viewer || !parent) throw new Error('Usage: node SmartStopTests.mjs <minvex_smart_stop> <output-directory>');
mkdirSync(parent, {recursive:true});
const dir = mkdtempSync(join(parent, 'run-'));
console.log(dir);
const bridge = join(import.meta.dirname, 'TemperatureBridgeTests.mjs');
const options = {timeout:25000, windowsHide:true};
const expected = ['NORMAL','HIGH','NORMAL','DELAYED','HIGH'];
const results = {};
const simulated = join(dir, 'fixture.csv');
await run(process.execPath, [bridge, '--output', simulated], options);
for (const look of ['A','D']) {
    const csv = join(dir, look + '.csv');
    const audit = join(dir, look + '-submissions.csv');
    const start = args => run(resolve(viewer), ['--look',look,...args], options);
    const extract = ({stdout,stderr}, label) => {
        writeFileSync(join(dir, look + '-' + label + '.log'), stdout + stderr);
        assert.doesNotMatch(stderr, /Using A\./);
        return Array.from(stdout.matchAll(/ C (NORMAL|HIGH|DELAYED)/g), match => match[1]);
    };
    const fixed = extract(await start(['--exercise','--live',simulated,'--replay',simulated]), 'fixture');
    assert.deepEqual(fixed, [...expected,'NORMAL','HIGH','HIGH','NORMAL']);
    const [live] = await Promise.all([
        start(['--live',csv,'--audit',audit,'--seconds','11']),
        wait(1800).then(() => run(process.execPath, [bridge,'--live','--output',csv], options))
    ]);
    const states = extract(live, 'live');
    assert.deepEqual(states, expected);
    const replay = extract(await start(['--replay',csv,'--seconds','9']), 'replay');
    assert.deepEqual(replay, states);
    const report = auditTemperature(csv, audit);
    results[look] = {states,replay,report};
    writeFileSync(join(dir, 'results.json'), JSON.stringify(results, null, 2)+'\n');
    console.log(look, states.join(' -> '), report.submitted, 'submitted, steady p95', report.steadyP95Ms, 'ms');
    assert.equal(report.submitted, 5);
    assert.equal(report.staleGaps, 1);
    assert.equal(report.steadySamples, 3);
    assert.ok(report.ok, JSON.stringify(report));
}
