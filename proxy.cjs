'use strict';

const http = require('node:http');
const socketPath = '/dashboard/socket.io/';

function allowed(req, upgrade = false) {
    const path = req.url.split('?')[0];
    if (!path.startsWith('/dashboard/') || /[^a-zA-Z0-9/._~-]|\/\.{1,2}(?:\/|$)|\/\//.test(path)) return false;
    if (upgrade) return req.method === 'GET' && path === socketPath;
    return req.method === 'GET' || req.method === 'HEAD' || (req.method === 'POST' && path === socketPath);
}

function upstream(req) {
    const headers = { ...req.headers, host: '127.0.0.1:1880' };
    for (const header of Object.keys(headers)) {
        if (/^(cookie|authorization|proxy-authorization|cf-|x-forwarded-|forwarded)/i.test(header)) delete headers[header];
    }
    return http.request({ hostname: '127.0.0.1', port: 1880, method: req.method, path: req.url, headers });
}

const server = http.createServer((req, res) => {
    if (!allowed(req)) {
        res.writeHead(404).end();
        return;
    }
    const outgoing = upstream(req);
    outgoing.on('response', incoming => {
        const headers = { ...incoming.headers, 'cache-control': 'no-store' };
        delete headers['set-cookie'];
        res.writeHead(incoming.statusCode, headers);
        incoming.pipe(res);
    });
    outgoing.on('error', () => {
        if (!res.headersSent) res.writeHead(502);
        res.end();
    });
    res.on('close', () => outgoing.destroy());
    req.pipe(outgoing);
});

server.on('upgrade', (req, client, pendingClientData) => {
    if (!allowed(req, true)) {
        client.end('HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n');
        return;
    }
    const outgoing = upstream(req);
    outgoing.on('upgrade', (incoming, socket, pendingUpstreamData) => {
        client.write('HTTP/1.1 101 Switching Protocols\r\n' +
            incoming.rawHeaders.reduce((lines, name, i, entries) =>
                i % 2 === 0 ? lines + name + ': ' + entries[i + 1] + '\r\n' : lines, '') + '\r\n');
        if (pendingClientData.length) socket.write(pendingClientData);
        if (pendingUpstreamData.length) client.write(pendingUpstreamData);
        client.on('close', () => socket.destroy());
        socket.on('close', () => client.destroy());
        socket.on('error', () => client.destroy());
        client.pipe(socket).pipe(client);
    });
    outgoing.on('response', incoming => { incoming.resume(); client.end(); });
    outgoing.on('error', () => client.destroy());
    client.on('error', () => outgoing.destroy());
    outgoing.end();
});

server.listen(12720, '127.0.0.1');
