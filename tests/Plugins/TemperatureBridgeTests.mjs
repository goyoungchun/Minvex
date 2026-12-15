import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
import { once } from 'node:events';
import { mkdirSync, mkdtempSync, readFileSync, readdirSync, rmdirSync, unlinkSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createInterface } from 'node:readline';
import { setTimeout as wait } from 'node:timers/promises';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { recordTemperature, temperatureHeader } from '../../examples/SdkConsumer/TemperatureBridge.mjs';
import { auditTemperature } from '../../examples/SdkConsumer/AuditTemperature.mjs';

const {values} = parseArgs({options:{
    python:{type:'string'}, output:{type:'string'}, live:{type:'boolean'}, soak:{type:'string'}}});
const samplePath = name => fileURLToPath(new URL('../../examples/SdkConsumer/' + name, import.meta.url));
const content = path => readFileSync(path, 'utf8').replaceAll('\r\n', '\n');
const metadata = output => content(output + '.ndjson').trim().split('\n').map(line => JSON.parse(line));
const device = 'stop-1';
const submissionHeader = 'session,sequence,tempC,receivedUnixMs,submittedUnixMs,state\n';
const frame = (sequence, tempC, session = 'bootA', time = sequence - 1) => ({
    sequence, session, body:JSON.stringify({time, tempC})
});

async function scripted(output, script, live = false, durationMs) {
    let requests = 0;
    const server = createServer((req, res) => {
        assert.equal(req.url, '/temperature');
        const step = script[requests++];
        if (step.stall) return;
        if (step.disconnect) return req.socket.destroy();
        if (!step.body) return res.writeHead(503).end();
        res.writeHead(200, {
            'X-Minvex-Device':step.device ?? device,
            'X-Minvex-Session':step.session,
            'X-Minvex-Sequence':step.sequence,
            'Content-Type':'application/json'
        }).end(step.body);
    });
    const sockets = new Set();
    server.on('connection', socket => {
        sockets.add(socket);
        socket.once('close', () => sockets.delete(socket));
    });
    server.listen(0, '127.0.0.1');
    await once(server, 'listening');
    const cancel = new AbortController();
    const timer = setTimeout(() => cancel.abort(), durationMs ? 20000 : live ? 15000 : 5000);
    const statuses = [];
    try {
        const report = await recordTemperature({
            endpoint:'http://127.0.0.1:' + server.address().port + '/temperature',
            device, output, signal:cancel.signal, durationMs, simulateTime:!live,
            timeoutMs:durationMs ? 3000 : live ? 950 : 500,
            onPoll(status) {
                statuses.push(status);
                if (!durationMs && statuses.length === script.length) cancel.abort();
            }
        });
        assert.equal(requests, script.length);
        assert.deepEqual(statuses, script.map(step => step.expect ?? 'accepted'));
        for (let i = 0; i < 50 && sockets.size; ++i) await wait(10);
        assert.equal(sockets.size, 0, 'open sockets after shutdown');
        return {...report, remainingConnections:sockets.size};
    } finally {
        clearTimeout(timer);
        for (const socket of sockets) socket.destroy();
        server.close();
    }
}

async function timeline(output, live) {
    const report = await scripted(output, [
        frame(1, 29.8), frame(2, 30), frame(3, 31.2), frame(4, 29.4),
        {...frame(4, 29.4), expect:'duplicate'},
        {expect:'unavailable'},
        {...frame(3, 31.2), expect:'outOfOrder'},
        frame(1, 30.4, 'bootB'),
        {...frame(5, 29.5), expect:'retired'}
    ], live);
    assert.equal(report.accepted, 5);
    assert.equal(report.sessions, 2);
    assert.equal(report.staleGaps, 1);
    const records = metadata(output);
    assert.deepEqual(records.filter(row => row.status === 'accepted').map(row => row.sourceTime), [0,1,2,3,0]);
    assert.equal(records[7].sourceSession, 'bootB');
    assert.equal(records.at(-1).status, 'end');
    if (live) {
        assert.ok(records[0].receivedUnixMs > 0);
    } else {
        assert.equal(content(output), content(samplePath('temperature.csv')));
        assert.equal(report.maxGapMs, 4000);
        assert.equal(report.tailMs, 1000);
    }
    console.log(JSON.stringify(report));
}

async function rejectBadData(output) {
    const good = frame(2, 40);
    const report = await scripted(output, [
        frame(1, 15),
        {...frame(2, 40, 'bootB'), device:'other', expect:'wrongDevice'},
        {...frame(2, 40, 'bootB'), body:'{}', expect:'invalid'},
        {...good, body:'{', expect:'invalid'},
        {...good, body:'x'.repeat(16385), expect:'invalid'},
        {...good, sequence:'1e2', expect:'invalid'},
        {...good, session:'', expect:'invalid'},
        {...frame(2, '40'), expect:'invalid'},
        {...frame(2, -274), expect:'invalid'},
        {...frame(2, 40, 'bootA', 0), expect:'outOfOrder'},
        {stall:true, expect:'unavailable'}, good
    ]);
    assert.equal(report.sessions, 1);
    assert.equal(report.accepted, 2);
    assert.equal(report.maxGapMs, 11000);
    const saved = content(output);
    const options = {output, device, endpoint:'http://127.0.0.1/', signal:AbortSignal.abort()};
    await assert.rejects(recordTemperature(options), {code:'EEXIST'});
    await assert.rejects(recordTemperature({...options, endpoint:'http://user:pwd@127.0.0.1/'}), /invalid/);
    await assert.rejects(recordTemperature({...options, endpoint:'http://sensor.invalid/', simulateTime:true}),
                         /loopback/);
    assert.equal(content(output), saved);
}

function auditRuns(dir, timelineFile) {
    const source = join(dir, 'source.csv');
    const viewer = join(dir, 'viewer.csv');
    const columns = metadata(timelineFile).filter(row => row.status === 'accepted').map(row =>
        [row.activeSession, row.sequence, row.tempC, row.receivedUnixMs, 0, Number(row.tempC >= 30)]);
    const saveFrames = rows => writeFileSync(viewer, submissionHeader + rows.join('\n') + '\n');
    saveFrames(columns);
    const cli = spawnSync(process.execPath, [samplePath('AuditTemperature.mjs'), timelineFile, viewer],
        {encoding:'utf8', timeout:5000});
    assert.equal(cli.status, 0, cli.stderr);
    const simulated = JSON.parse(cli.stdout);
    assert.equal(simulated.bridgeDrops.retired, 1);
    assert.equal(simulated.completed30Minutes, false);
    assert.equal(simulated.clock, 'simulated');
    assert.equal(simulated.unstamped, 5);
    assert.equal(simulated.steadyP95Ms, null);
    const reused = join(dir, 'reused.csv');
    writeFileSync(reused, content(timelineFile));
    writeFileSync(reused + '.ndjson', content(timelineFile + '.ndjson').replaceAll('bootB', 'bootA'));
    assert.throws(() => auditTemperature(reused, viewer), /Retired/);
    writeFileSync(reused + '.ndjson', content(timelineFile + '.ndjson').replaceAll('"simulated"', '"host"'));
    assert.throws(() => auditTemperature(reused, viewer), /Inconsistent bridge clock/);
    saveFrames([columns[0], columns[4], columns[1], columns[1]]);
    const wrong = auditTemperature(timelineFile, viewer);
    assert.ok(!wrong.ok && wrong.missing === 2 && wrong.duplicate === 1 && wrong.retired > 0);

    const samples = [], frames = [];
    for (let i = 0; i <= 20; ++i) {
        const receipt = 1700000000000 + i * 1000;
        samples.push([i, 1, i + 1, 30, receipt]);
        frames.push([1, i + 1, 30, receipt, receipt + (i === 20 ? 500 : 100), 1]);
    }
    writeFileSync(source, temperatureHeader + '\n' + samples.join('\n') + '\n');
    saveFrames(frames);
    const good = auditTemperature(source, viewer);
    assert.ok(good.ok && good.steadySamples === 20 && good.steadyP95Ms === 100);
    frames[19][4]++;
    saveFrames(frames);
    const slow = auditTemperature(source, viewer);
    assert.ok(!slow.ok && !slow.within100ms && slow.steadyP95Ms === 101);
    frames[1][4] -= 101;
    frames[2][2] = 31;
    frames[3][5] = -1;
    saveFrames(frames);
    const bad = auditTemperature(source, viewer);
    assert.ok(!bad.ok && bad.mismatched === 1 && bad.wrongState === 1 && bad.invalidClock === 1);
    writeFileSync(source, temperatureHeader + '\n0,1,1,20,0\n1800,1,2,20,0\n');
    saveFrames([[1,1,20,0,0,0], [1,2,20,0,0,0]]);
    assert.equal(auditTemperature(source, viewer).completed30Minutes, false);
    writeFileSync(source, temperatureHeader + '\n0,1,1,20,0\n1800,1,2,20,1700001800000\n');
    assert.throws(() => auditTemperature(source, viewer), /Mixed clocks/);
}

async function soak(dir) {
    mkdirSync(dir, {recursive:true});
    const source = join(dir, 'bridge.csv');
    const viewer = join(dir, 'expected-submissions.csv');
    const script = [], samples = [], expected = [];
    // Independent source and submission fixtures. One attempted GET per virtual
    // second. Repeated packets must not keep the display fresh during the outage.
    for (let t = 0; t < 1800; ++t) {
        const slot = Math.floor(t / 60) % 4;
        const temp = [29.8, 30, 31.2, 29.4][slot];
        const session = t < 900 ? 1 : 2;
        const sequence = (t % 900) + 1;
        if (t >= 180 && t < 186) script.push({disconnect:true, expect:'unavailable'});
        else if ((t >= 420 && t < 424) || (t >= 898 && t < 900)) script.push({expect:'unavailable'});
        else if (t >= 300 && t < 304) script.push({...script[299], expect:'duplicate'});
        else if (t === 901 || t === 1798) script.push({...frame(t + 1, 99), expect:'retired'});
        else if (t === 1200) script.push({...script[t - 2], expect:'outOfOrder'});
        else if (t === 1300) script.push({...script[t - 1], expect:'duplicate'});
        else {
            script.push(frame(sequence, temp, session === 1 ? 'bootA' : 'bootB'));
            samples.push([t, session, sequence, temp, 0]);
            expected.push([session, sequence, temp, 0, 0, [0,1,1,0][slot]]);
        }
    }
    const {remainingConnections, ...bridge} = await scripted(source, script, false, 1800000);
    assert.equal(content(source), temperatureHeader + '\n' + samples.join('\n') + '\n');
    assert.equal(bridge.simulatedMs, 1800000);
    assert.equal(bridge.accepted, 1780);
    assert.equal(bridge.maxGapMs, 7000);
    assert.equal(bridge.staleGaps, 4);
    writeFileSync(viewer, submissionHeader + expected.join('\n') + '\n', {flag:'wx'});
    const audit = auditTemperature(source, viewer);
    assert.deepEqual(audit.bridgeDrops, {unavailable:12, duplicate:5, retired:2, outOfOrder:1});
    assert.ok(audit.ok && audit.sessions === 2 && audit.staleGaps === 4);
    assert.equal(audit.simulatedMs, 1800000);
    assert.equal(audit.unstamped, 1780);
    assert.equal(audit.completed30Minutes, false);
    assert.equal(audit.within100ms, null);
    const staleIntervals = [];
    for (let i = 1; i < samples.length; ++i) {
        const expiry = samples[i - 1][0] + 3;
        if (expiry <= samples[i][0]) staleIntervals.push([expiry, samples[i][0]]);
    }
    assert.deepEqual(staleIntervals, [[182,186], [302,304], [422,424], [900,900]]);
    const result = {transport:'loopback HTTP', attempts:script.length, intervalMs:1000,
                    simulatedSeconds:1800, realDeviceTested:false, renderedFramesTested:false,
                    submissions:'expected-submissions.csv', expectedExpiryAndRecoverySeconds:staleIntervals,
                    remainingConnections, bridge, audit};
    writeFileSync(join(dir, 'report.json'), JSON.stringify(result, null, 2) + '\n', {flag:'wx'});
    console.log('1800 simulated seconds over loopback HTTP passed', JSON.stringify(bridge));
}

async function pythonSender(python, dir) {
    const sensor = join(dir, 'temp1_input');
    const output = join(dir, 'sensor.csv');
    writeFileSync(sensor, '29800\n');
    const child = spawn(python, ['-B', samplePath('PiTemperature.py'), '--device', device,
        '--sensor', sensor, '--port', '0', '--repeat-every', '2'], {stdio:['ignore','pipe','inherit']});
    const exit = once(child, 'exit');
    const lines = createInterface({input:child.stdout});
    try {
        const [ready] = await once(lines, 'line', {signal:AbortSignal.timeout(5000)});
        const [endpoint, id, boot] = ready.split(' ');
        assert.equal(id, device);
        const cancel = new AbortController();
        const statuses = [];
        await recordTemperature({endpoint, device, output, intervalMs:20,
            signal:AbortSignal.any([cancel.signal, AbortSignal.timeout(5000)]),
            onPoll(status) {
                statuses.push(status);
                if (statuses.length === 2) writeFileSync(sensor, 'unavailable');
                if (statuses.length === 3) writeFileSync(sensor, '30400\n');
                if (statuses.length === 5) cancel.abort();
            }});
        assert.deepEqual(statuses, ['accepted', 'duplicate', 'unavailable', 'accepted', 'accepted']);
        const accepted = metadata(output).filter(row => row.status === 'accepted');
        assert.deepEqual(accepted.map(row => row.tempC), [29.8, 30.4, 30.4]);
        assert.ok(accepted.every(row => row.sourceSession === boot && row.receivedUnixMs > 0));
        const cli = spawnSync(process.execPath, [samplePath('TemperatureBridge.mjs'), endpoint,
            device, join(dir, 'run.csv'), '--duration', '1'], {encoding:'utf8', timeout:5000});
        assert.equal(cli.status, 0, cli.stderr);
        assert.equal(JSON.parse(cli.stdout).accepted, 1);
        console.log('Python sender with a simulated millidegree sensor and Node CLI passed');
    } finally {
        child.kill();
        await exit;
        lines.close();
    }
}

if (values.live && !values.output) throw new Error('Use --live --output NEW.csv');
if (values.live && values.soak) throw new Error('Use --soak separately from --live');
const dir = mkdtempSync(join(tmpdir(), 'minvex-temperature-'));
try {
    const output = values.output ?? join(dir, 'timeline.csv');
    await timeline(output, values.live);
    if (!values.live) {
        await rejectBadData(join(dir, 'bad.csv'));
        auditRuns(dir, output);
        await soak(values.soak ?? dir);
    }
    if (values.python) await pythonSender(values.python, dir);
} finally {
    for (const name of readdirSync(dir)) unlinkSync(join(dir, name));
    rmdirSync(dir);
}
