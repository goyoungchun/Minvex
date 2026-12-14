// Optional Node.js 24 bridge. One UTF-8 JSON sample per message or GET.
// Empty output lines delimit sessions. Diagnostics never include the URL.
import { randomBytes } from 'node:crypto';
import { connect } from 'node:net';
import { connect as connectTls } from 'node:tls';
import { setTimeout as wait } from 'node:timers/promises';
import { pathToFileURL } from 'node:url';

const limit = 16384;
const decoder = new TextDecoder('utf-8', {fatal: true});

async function poll(url, signal, emit, interval) {
    while (!signal.aborted) {
        const timeout = AbortSignal.timeout(10000);
        const result = await fetch(url, {signal: AbortSignal.any([timeout, signal]), redirect: 'error'});
        if (!result.ok || !result.body) {
            await result.body?.cancel();
            throw new Error('GET failed');
        }
        const chunks = [];
        let size = 0;
        for await (const chunk of result.body) {
            if ((size += chunk.length) > limit) throw new Error('response too large');
            chunks.push(chunk);
        }
        emit(decoder.decode(Buffer.concat(chunks)));
        await wait(interval, undefined, {signal});
    }
}

function webSocket(url, signal, emit) {
    return new Promise((resolve, reject) => {
        const ws = new WebSocket(url);
        const stop = () => ws.close();
        const timer = setTimeout(stop, 10000);
        signal.addEventListener('abort', stop, {once:true});
        ws.onopen = () => clearTimeout(timer);
        ws.onmessage = event => {
            try { emit(event.data); } catch (error) { stop(); reject(error); }
        };
        ws.onerror = stop;
        ws.onclose = () => {
            clearTimeout(timer);
            signal.removeEventListener('abort', stop);
            resolve();
        };
    });
}

// Minimal MQTT 3.1.1 subscriber for one exact topic. Clean session, QoS 0.
// Outbound control packets fit one remaining-length byte. No stored credentials.
async function subscribe(url, signal, emit) {
    const topic = Buffer.from(decodeURIComponent(url.pathname.slice(1)));
    if (!topic.length || topic.length > 120 || /[+#\0]/.test(topic.toString()))
        throw new Error('expected one short topic');
    const tls = url.protocol === 'mqtts:';
    const host = url.hostname.replace(/^\[|\]$/g, '');
    const options = {host, port: Number(url.port) || (tls ? 8883 : 1883), signal};
    const socket = tls ? connectTls({...options, servername:host}) : connect(options);
    const send = (type, body) => socket.write(Buffer.concat([Buffer.from([type, body.length]), body]));
    let state = 'connect', pending = Buffer.alloc(0);
    const id = Buffer.from(randomBytes(8).toString('hex'));
    socket.setTimeout(10000, () => socket.destroy());
    try {
        send(0x10, Buffer.concat([Buffer.from([0,4,77,81,84,84,4,2,0,0,0,id.length]), id]));
        for await (const chunk of socket) {
            pending = Buffer.concat([pending, chunk]);
            while (pending.length >= 2) {
                let length = 0, offset = 1, factor = 1;
                for (;;) {
                    if (offset >= pending.length) break;
                    const byte = pending[offset++];
                    length += (byte & 127) * factor;
                    if (length > limit + 122 || offset > 4) throw new Error('invalid packet size');
                    if (!(byte & 128)) break;
                    factor *= 128;
                }
                if ((pending[offset-1] & 128) || pending.length < offset + length) break;
                const type = pending[0];
                const body = pending.subarray(offset, offset + length);
                pending = pending.subarray(offset + length);
                if (state === 'connect' && type === 0x20 && body.equals(Buffer.from([0,0]))) {
                    send(0x82, Buffer.concat([Buffer.from([0,1,0,topic.length]), topic, Buffer.from([0])]));
                    state = 'subscribe';
                } else if (state === 'subscribe' && type === 0x90 && body.equals(Buffer.from([0,1,0]))) {
                    socket.setTimeout(0);
                    state = 'ready';
                } else if (state === 'ready' && (type === 0x30 || type === 0x31) &&
                           body.readUInt16BE(0) === topic.length && body.subarray(2,2+topic.length).equals(topic)) {
                    emit(decoder.decode(body.subarray(2 + topic.length)));
                } else {
                    throw new Error('unexpected broker response');
                }
            }
        }
    } finally {
        socket.destroy();
    }
}

export async function streamData(endpoint, signal, write, interval = 1000) {
    const url = new URL(endpoint);
    const transports = new Map([['http:',poll],['https:',poll],['ws:',webSocket],['wss:',webSocket],
                                ['mqtt:',subscribe],['mqtts:',subscribe]]);
    const run = transports.get(url.protocol);
    if (!run || url.username || url.password || url.hash || (run === subscribe && url.search))
        throw new Error('invalid endpoint');
    let failures = 0;
    while (!signal.aborted) {
        let fresh = true;
        const emit = text => {
            if (signal.aborted) return;
            if (typeof text !== 'string' || !text.trim() || Buffer.byteLength(text) > limit)
                throw new Error('expected a small text sample');
            const line = text.replace(/[\r\n]/g, ' ');
            if (fresh) write('');
            fresh = false;
            write(line);
            failures = 0;
        };
        try { await run(url, signal, emit, interval); }
        catch { if (signal.aborted) break; }
        if (signal.aborted) break;
        if (++failures > 5) throw new Error('reconnect limit reached');
        try { await wait(250 * 2 ** (failures - 1), undefined, {signal}); }
        catch { if (!signal.aborted) throw new Error('retry interrupted'); }
    }
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    const controller = new AbortController();
    process.once('SIGINT', () => controller.abort());
    process.stdout.on('error', () => controller.abort());
    try {
        await streamData(process.argv[2], controller.signal, line => {
            if (!process.stdout.write(line + '\n')) {
                controller.abort();
                process.exitCode = 1;
            }
        });
    } catch {
        console.error('Live input failed. Check the endpoint, topic and service availability.');
        process.exitCode = 1;
    }
}
