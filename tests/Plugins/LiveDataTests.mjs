import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { createServer as httpServer } from 'node:http';
import { createServer as tcpServer } from 'node:net';
import { once } from 'node:events';
import { spawnSync } from 'node:child_process';
import { streamData } from '../../examples/SdkConsumer/LiveData.mjs';

const sample = i => JSON.stringify({time:0, powerW:i * 1000, tempC:i * 15});
async function check(protocol, server) {
    const sockets = new Set();
    server.on('connection', socket => {
        sockets.add(socket);
        socket.on('close', () => sockets.delete(socket));
        socket.on('error', () => {});
    });
    server.listen(0, '127.0.0.1');
    await once(server, 'listening');
    const lines = [];
    const cancel = new AbortController();
    const timer = setTimeout(() => cancel.abort(), 6000);
    try {
        await streamData(protocol + '://127.0.0.1:' + server.address().port + '/rack', cancel.signal, line => {
            lines.push(line);
            if (lines.length === 4) cancel.abort();
        }, 10);
        assert.deepEqual(lines, ['', sample(1), '', sample(2)]);
        const result = spawnSync(process.argv[2], [process.argv[3], '--stdin'],
            {input:lines.join('\n') + '\n', encoding:'utf8', timeout:3000});
        assert.equal(result.status, 0, result.stderr);
        assert.deepEqual(result.stdout.trim().split(/\r?\n/), ['height=1 warning=0','height=2 warning=1']);
        console.log(protocol + ' reconnect and C++ binding passed');
    } finally {
        clearTimeout(timer);
        for (const socket of sockets) socket.destroy();
        server.close();
    }
}

let requests = 0;
await check('http', httpServer((req, res) => {
    ++requests;
    if (requests === 2) res.writeHead(503).end();
    else res.end(sample(requests === 1 ? 1 : 2));
}));

let connections = 0;
const ws = httpServer();
ws.on('upgrade', (request, socket) => {
    const key = request.headers['sec-websocket-key'];
    const answer = createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
    socket.write('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n' +
                 'Sec-WebSocket-Accept: ' + answer + '\r\n\r\n');
    const text = Buffer.from(sample(++connections));
    socket.write(Buffer.concat([Buffer.from([129,text.length]),text]));
    if (connections === 1) socket.end(Buffer.from([136,0]));
    else socket.once('data', () => socket.end(Buffer.from([136,0])));
});
await check('ws', ws);

let subscriptions = 0;
await check('mqtt', tcpServer(socket => {
    let pending = Buffer.alloc(0);
    socket.on('data', chunk => {
        pending = Buffer.concat([pending, chunk]);
        if (pending.length < 2 || pending.length < pending[1]+2) return;
        if (pending[0] === 0x10) {
            socket.write(Buffer.from([0x20,2,0,0]));
        } else {
            assert.equal(pending[0], 0x82);
            assert.equal(pending.subarray(6,-1).toString(), 'rack');
            const payload = Buffer.from(sample(++subscriptions));
            socket.write(Buffer.from([0x90,3,0,1,0,0x30]));
            socket.write(Buffer.concat([Buffer.from([payload.length + 6,0,4]),Buffer.from('rack'),payload]));
            if (subscriptions === 1) socket.end();
        }
        pending = Buffer.alloc(0);
    });
}));
