import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
let last: string | null = 'none', count: number = 0;
const port: number = +process.argv[2];
http.createServer((q: http.IncomingMessage, r: http.ServerResponse) => {
  const u = new URL(q.url!, 'http://x');
  const p = u.pathname;
  const h = (b: string, c: number = 200) => { r.writeHead(c, { 'Content-Type': 'text/html' }); r.end(b); };
  if (p === '/hello') return h('<p>hello</p>');
  if (p.startsWith('/echo/')) return h('<p>' + decodeURIComponent(p.slice(6)) + '</p>');
  if (p === '/read') return h(`<p>${last}:${count}</p>`);
  if (p === '/write' && q.method === 'POST') {
    let b = '';
    q.on('data', d => b += d);
    q.on('end', () => { last = new URLSearchParams(b).get('v'); count++; h('ok'); });
    return;
  }
  if (p.startsWith('/static/')) {
    return fs.readFile(path.join(import.meta.dirname, '../pub', decodeURIComponent(p.slice(8))), (e, d) => e ? h('nf', 404) : r.end(d));
  }
  h('nf', 404);
}).listen(port, '127.0.0.1');
