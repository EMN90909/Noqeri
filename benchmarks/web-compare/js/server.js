const http = require('http'), fs = require('fs'), path = require('path');
let last = 'none', count = 0;
const port = +process.argv[2];
http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  const p = u.pathname;
  const h = (b, c = 200) => { r.writeHead(c, { 'Content-Type': 'text/html' }); r.end(b); };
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
    return fs.readFile(path.join(__dirname, '../pub', decodeURIComponent(p.slice(8))), (e, d) => e ? h('nf', 404) : r.end(d));
  }
  h('nf', 404);
}).listen(port, '127.0.0.1');
