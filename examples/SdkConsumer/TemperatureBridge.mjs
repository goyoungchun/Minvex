// Node.js 24. The same CSV drives a tailing viewer and deterministic replay.
// Use one file per run. A reader must wait for a newline before consuming a row.
import { closeSync, existsSync, openSync, writeFileSync } from 'node:fs';
import { get as httpGet } from 'node:http';
import { get as httpsGet } from 'node:https';
import { setTimeout as wait } from 'node:timers/promises';
import { pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';

const identifier = /^[A-Za-z0-9_.-]{1,64}$/;
const clock = () => ({ms: Math.floor(performance.now()), unixMs: Date.now()});
const decoder = new TextDecoder('utf-8', {fatal: true});
export const temperatureHeader = 'time,session,sequence,tempC,receivedUnixMs';

async function readSample(url, signal, timestamp) {
    // No redirects, connection pool or overlapping retries. The deadline also
    // covers incomplete bodies and the socket closes after each request.
    const get = url.protocol === 'https:' ? httpsGet : httpGet;
    const response = await new Promise((resolve, reject) => {
        get(url, {agent:false, signal, headers:{'Cache-Control':'no-cache'}}, resolve)
            .once('error', reject);
    });
    try {
        if (response.statusCode !== 200) return {error:'unavailable'};
        const chunks = [];
        let size = 0;
        for await (const chunk of response) {
            if ((size += chunk.length) > 16384) return {error:'invalid'};
            chunks.push(chunk);
        }
        const received = timestamp();
        const device = response.headers['x-minvex-device'];
        const session = response.headers['x-minvex-session'];
        const raw = response.headers['x-minvex-sequence'];
        const sequence = Number(raw);
        if (!identifier.test(session ?? '') || !identifier.test(device ?? '') ||
            !/^[1-9]\d*$/.test(raw) || !Number.isSafeInteger(sequence))
            return {error:'invalid'};
        let body;
        try { body = JSON.parse(decoder.decode(Buffer.concat(chunks))); }
        catch { return {error:'invalid'}; }
        if (!Number.isFinite(body?.time) || body.time < 0 || !Number.isFinite(body.tempC) ||
            body.tempC < -273.15 || body.tempC > 1000)
            return {error:'invalid'};
        return {device, session, sequence, time:body.time, tempC:body.tempC, received};
    } finally {
        response.destroy();
    }
}

export async function recordTemperature({endpoint, device, output, signal, intervalMs = 1000, durationMs,
                                         timeoutMs = 950, simulateTime = false, onPoll = () => {}}) {
    const url = new URL(endpoint);
    if (!['http:', 'https:'].includes(url.protocol) || url.username || url.password || url.hash ||
        !identifier.test(device ?? '')) throw new Error('invalid endpoint or device');
    if (!Number.isSafeInteger(intervalMs) || intervalMs < 1) throw new Error('invalid poll interval');
    // Only local tests can advance a virtual clock. They still use the HTTP transport,
    // deadlines, validation and recorder. No sample receives a real epoch timestamp.
    if (simulateTime && !['127.0.0.1', '[::1]'].includes(url.hostname))
        throw new Error('simulation requires a loopback endpoint');
    let simulatedMs = 0;
    const timestamp = simulateTime ? () => ({ms:simulatedMs, unixMs:0}) : clock;
    const sessions = new Set();
    const report = {device, clock:simulateTime ? 'simulated' : 'host',
                    sessions:0, accepted:0, unavailable:0, invalid:0, wrongDevice:0,
                    duplicate:0, outOfOrder:0, retired:0, staleGaps:0, maxGapMs:0};
    const metadata = output + '.ndjson';
    if (existsSync(metadata)) throw Object.assign(new Error('recording exists'), {code:'EEXIST'});
    const fd = openSync(output, 'wx', 0o600);
    let bytes = temperatureHeader.length + 1;
    let log, last, start;
    function trace(status, received, frame = {}) {
        writeFileSync(log, JSON.stringify({
            status, device:frame.device ?? device, activeSession:report.sessions,
            time:start === undefined ? null : (received.ms - start) / 1000, receivedUnixMs:received.unixMs,
            sourceSession:frame.session, sourceTime:frame.time, sequence:frame.sequence, tempC:frame.tempC,
            clock:report.clock, runMs:report.runMs, simulatedMs:report.simulatedMs
        }) + '\n');
    }
    function accept(sample) {
        if (sample.error) return sample.error;
        if (sample.device !== device) return 'wrongDevice';
        const ms = sample.received.ms;
        if (last && ms <= last.received.ms) return 'outOfOrder';
        if (sample.session !== last?.session) {
            if (sessions.has(sample.session)) return 'retired';
            if (sessions.size >= 4096) throw new Error('session limit reached');
            sessions.add(sample.session);
            report.sessions = sessions.size;
        } else {
            if (sample.sequence === last.sequence) return 'duplicate';
            if (sample.sequence < last.sequence || sample.time <= last.time) return 'outOfOrder';
        }
        // Only accepted samples advance freshness. Retain the elapsed time of
        // every outage and source restart without trusting the device clock.
        start ??= ms;
        if (last) {
            const gap = ms - last.received.ms;
            report.maxGapMs = Math.max(report.maxGapMs, gap);
            if (gap >= 3000) ++report.staleGaps;
        }
        const row = [(ms - start) / 1000, report.sessions, sample.sequence,
                     sample.tempC, sample.received.unixMs].join(',') + '\n';
        if (report.accepted >= 65536 || (bytes += row.length) > 4 * 1024 * 1024)
            throw new Error('temperature recording limit reached');
        writeFileSync(fd, row);
        last = sample;
        return 'accepted';
    }

    try {
        log = openSync(metadata, 'wx', 0o600);
        writeFileSync(fd, temperatureHeader + '\n');
        const started = performance.now();
        if (durationMs && !simulateTime) signal = AbortSignal.any([signal, AbortSignal.timeout(durationMs)]);
        let next = started;
        while (!signal.aborted) {
            next += intervalMs;
            const deadline = AbortSignal.any([signal, AbortSignal.timeout(timeoutMs)]);
            let sample;
            try { sample = await readSample(url, deadline, timestamp); }
            catch { sample = {error:'unavailable'}; }
            if (signal.aborted) break;
            sample.received ??= timestamp();
            const status = accept(sample);
            ++report[status];
            trace(status, sample.received, sample);
            onPoll(status, report);
            if (!signal.aborted) {
                if (simulateTime) {
                    simulatedMs += intervalMs;
                    if (durationMs && simulatedMs >= durationMs) break;
                    continue;
                }
                // Anchor the 1 Hz cadence to the run start, skipping missed slots.
                const now = performance.now();
                if (now > next) next += Math.ceil((now - next) / intervalMs) * intervalMs;
                try { await wait(Math.max(1, Math.ceil(next - now)), undefined, {signal}); }
                catch (error) { if (!signal.aborted) throw error; }
            }
        }
        const end = timestamp();
        report.runMs = Math.round(performance.now() - started);
        if (simulateTime) report.simulatedMs = simulatedMs;
        trace('end', end);
        report.tailMs = last ? end.ms - last.received.ms : null;
    } finally {
        if (log !== undefined) closeSync(log);
        closeSync(fd);
    }
    return report;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    const usage = 'node TemperatureBridge.mjs http://HOST:8080/temperature DEVICE NEW.csv [--duration 1800]';
    const stop = new AbortController();
    try {
        const {positionals, values} = parseArgs({allowPositionals:true, options:{
            duration:{type:'string'}, help:{type:'boolean'}}});
        const [endpoint, device, output] = positionals;
        const duration = Number(values.duration);
        if (values.help) {
            console.log(usage + '\nPoll every second until interrupted or duration in seconds elapses.');
        } else {
            if (positionals.length !== 3 || (values.duration !== undefined &&
                (!Number.isInteger(duration) || duration < 1 || duration > 65536))) throw new Error();
            process.once('SIGINT', () => stop.abort());
            process.once('SIGTERM', () => stop.abort());
            let previous;
            const report = await recordTemperature({endpoint, device, output, signal:stop.signal,
                durationMs:duration * 1000,
                onPoll(status, counters) {
                    if (previous !== status)
                        console.error(new Date().toISOString(), status, 'session', counters.sessions);
                    previous = status;
                }});
            console.log(JSON.stringify(report));
            if (!report.accepted) process.exitCode = 1;
        }
    } catch (error) {
        console.error(error.code === 'EEXIST' ? 'Choose a new recording file.' : usage);
        process.exitCode = 1;
    }
}
