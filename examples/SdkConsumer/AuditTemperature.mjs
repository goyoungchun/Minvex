// Verify the first submitted frame for each accepted temperature sample.
import { existsSync, readFileSync, statSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
import { temperatureHeader } from './TemperatureBridge.mjs';

const viewerHeader = 'session,sequence,tempC,receivedUnixMs,submittedUnixMs,state';

function lines(path, limitMiB) {
    const stat = statSync(path);
    if (!stat.isFile() || stat.size > limitMiB * 1024 * 1024) throw new Error('Invalid audit file size.');
    const rows = readFileSync(path, 'utf8').split(/\r?\n/);
    if (rows.pop() !== '') throw new Error('Incomplete audit file.');
    return rows;
}

function csv(path, header) {
    const rows = lines(path, header === temperatureHeader ? 4 : 8);
    if (rows.shift() !== header || rows.length > 65536) throw new Error('Unexpected CSV header or row count.');
    const keys = header.split(',');
    return rows.map((line, index) => {
        const fields = line.split(',');
        const row = {};
        if (fields.length !== keys.length) throw new Error('Invalid column count on line ' + (index + 2));
        for (const [i, name] of keys.entries()) {
            const value = Number(fields[i]);
            const real = name === 'time' || name === 'tempC';
            const format = real ? /^-?\d+(\.\d+)?([eE][+-]?\d+)?$/ : /^-?\d+$/;
            if (!format.test(fields[i]) || !Number.isFinite(value) ||
                (!real && !Number.isSafeInteger(value)) ||
                (value < 0 && name !== 'state' && name !== 'tempC'))
                throw new Error('Invalid ' + name + ' on line ' + (index + 2));
            row[name] = value;
        }
        if (!row.session || row.session > 4096 || !row.sequence || row.tempC < -273.15 || row.tempC > 1000)
            throw new Error('Invalid sample on line ' + (index + 2));
        return row;
    });
}

function diagnostics(path, rows, clock) {
    if (!existsSync(path)) return null;
    const statuses = {};
    const sessions = new Set();
    let accepted = 0, runMs = null, simulatedMs = null, last;
    for (const line of lines(path, 64)) {
        const event = JSON.parse(line);
        if (typeof event?.status !== 'string' || runMs !== null) throw new Error('Invalid bridge log.');
        if (event.clock !== undefined && event.clock !== clock) throw new Error('Inconsistent bridge clock.');
        if (event.status === 'accepted') {
            const row = rows[accepted++];
            if (!row || row.session !== event.activeSession || row.sequence !== event.sequence ||
                row.tempC !== event.tempC || row.time !== event.time || row.receivedUnixMs !== event.receivedUnixMs)
                throw new Error('Bridge log and recording disagree.');
            if (!event.sourceSession || !event.device || !Number.isFinite(event.sourceTime) || event.sourceTime < 0 ||
                (last && event.device !== last.device)) throw new Error('Invalid source identity or time.');
            if (event.activeSession !== last?.activeSession) {
                if (sessions.has(event.sourceSession)) throw new Error('Retired source session was applied.');
                sessions.add(event.sourceSession);
            } else if (event.sourceSession !== last.sourceSession || event.sourceTime <= last.sourceTime) {
                throw new Error('Source changed or moved backwards in the active session.');
            }
            last = event;
        } else if (event.status === 'end') {
            if (!Number.isSafeInteger(event.runMs) || event.runMs < 0) throw new Error('Invalid run duration.');
            runMs = event.runMs;
            if (clock === 'simulated') {
                simulatedMs = event.simulatedMs ?? Math.round(event.time * 1000);
                if (!Number.isSafeInteger(simulatedMs) || simulatedMs < Math.round(rows.at(-1).time * 1000))
                    throw new Error('Invalid virtual duration.');
            }
        } else {
            if (!['unavailable','invalid','wrongDevice','duplicate','outOfOrder','retired'].includes(event.status))
                throw new Error('Invalid bridge status.');
            statuses[event.status] = (statuses[event.status] ?? 0) + 1;
        }
    }
    if (accepted !== rows.length || runMs === null) throw new Error('Incomplete bridge log.');
    return {runMs, simulatedMs, statuses};
}

const key = row => row.session + '/' + row.sequence;
const p95 = times => times.length ? times.sort((a,b) => a - b)[Math.ceil(.95 * times.length) - 1] : null;

export function auditTemperature(source, viewer) {
    const rows = csv(source, temperatureHeader);
    const frames = csv(viewer, viewerHeader);
    if (!rows.length) throw new Error('No accepted temperature samples.');
    const clock = rows[0].receivedUnixMs ? 'host' : 'simulated';
    if (rows.some(row => Boolean(row.receivedUnixMs) !== Boolean(rows[0].receivedUnixMs)))
        throw new Error('Mixed clocks in recording.');
    const log = diagnostics(source + '.ndjson', rows, clock);
    const spanMs = Math.round(rows.at(-1).time * 1000);
    const report = {
        accepted:rows.length, submitted:frames.length, sessions:rows.at(-1).session,
        // A recording span alone cannot certify wall-clock operation.
        clock, sampleSpanMs:spanMs, runMs:log?.runMs ?? null, simulatedMs:log?.simulatedMs ?? null,
        completed30Minutes:clock === 'host' && log?.runMs >= 1800000,
        bridgeDrops:log?.statuses ?? null, staleGaps:0, missing:0, unexpected:0, duplicate:0,
        retired:0, reordered:0, mismatched:0, wrongState:0, invalidClock:0, unstamped:0
    };
    const expected = new Map();
    rows.forEach((row, i) => {
        const prev = rows[i - 1];
        if (!prev ? row.time !== 0 || row.session !== 1 :
            row.time <= prev.time || row.session < prev.session || row.session > prev.session + 1 ||
            (row.session === prev.session && row.sequence <= prev.sequence))
            throw new Error('Out-of-order recording at sample ' + key(row));
        const gap = prev && Math.round((row.time - prev.time) * 1000) >= 3000;
        if (gap) ++report.staleGaps;
        expected.set(key(row), {...row, steady:!gap && prev?.session === row.session});
    });

    const all = [], steady = [], seen = new Set();
    let session = 0, sequence = 0, lastReceipt = 0, lastSubmit = 0;
    for (const frame of frames) {
        const id = key(frame);
        if (frame.session < session) ++report.retired;
        else if (frame.session === session && frame.sequence < sequence) ++report.reordered;
        else ({session, sequence} = frame);
        if (seen.has(id)) { ++report.duplicate; continue; }
        seen.add(id);
        const row = expected.get(id);
        if (!row) { ++report.unexpected; continue; }
        expected.delete(id);
        if (frame.tempC !== row.tempC || frame.receivedUnixMs !== row.receivedUnixMs) {
            ++report.mismatched;
            continue;
        }
        if (frame.state !== Number(row.tempC >= 30)) ++report.wrongState;
        if (!row.receivedUnixMs) { ++report.unstamped; continue; }
        const latency = frame.submittedUnixMs - row.receivedUnixMs;
        if (latency < 0 || row.receivedUnixMs < lastReceipt || frame.submittedUnixMs < lastSubmit) {
            ++report.invalidClock;
            continue;
        }
        lastReceipt = row.receivedUnixMs;
        lastSubmit = frame.submittedUnixMs;
        all.push(latency);
        if (row.steady) steady.push(latency);
    }
    report.missing = expected.size;
    report.steadySamples = steady.length;
    report.allP95Ms = p95(all);
    report.steadyP95Ms = p95(steady);
    report.within100ms = steady.length ? report.steadyP95Ms <= 100 : null;
    report.ok = !(report.missing || report.unexpected || report.duplicate || report.retired ||
        report.reordered || report.mismatched || report.wrongState || report.invalidClock ||
        report.within100ms === false);
    return report;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    try {
        if (process.argv.length !== 4) throw new Error('Usage: node AuditTemperature.mjs BRIDGE.csv VIEWER.csv');
        const report = auditTemperature(process.argv[2], process.argv[3]);
        console.log(JSON.stringify(report, null, 2));
        if (!report.ok) process.exitCode = 1;
    } catch (error) {
        console.error(error.message);
        process.exitCode = 1;
    }
}
