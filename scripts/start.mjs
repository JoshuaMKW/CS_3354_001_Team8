import { spawn } from 'node:child_process';
import { createServer, request } from 'node:http';
import { readFile, stat, mkdir } from 'node:fs/promises';
import { resolve, dirname, extname, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const env = { ...process.env };
try {
  for (const line of (await readFile(resolve(root, 'backend/.env'), 'utf8')).split(/\r?\n/)) {
    const match = line.match(/^\s*([A-Z_][A-Z_0-9]*)\s*=\s*(.*?)\s*$/);
    if (match && !(match[1] in env)) env[match[1]] = match[2].replace(/^(['"])(.*)\1$/, '$2');
  }
} catch (error) { if (error.code !== 'ENOENT') throw error; }
const testing = process.argv.includes('--test');
const liveAi = testing && process.argv.includes('--live-ai');
if (testing) {
  await mkdir(resolve(root, 'test-results'), { recursive: true });
  Object.assign(env, { CRAMBERRY_DATABASE_URL: '', CRAMBERRY_SQLITE_PATH: resolve(root, 'test-results/e2e.db') });
  env.BREVO_API_KEY = '';
  if (!liveAi) Object.assign(env, { OPENROUTER_API_KEY: '', GEMINI_API_KEY: '' });
  if (liveAi) env.CRAMBERRY_AUTO_REPLAN = '0';
}
env.CRAMBERRY_HOST = '127.0.0.1';
env.CRAMBERRY_PORT ||= '8080';
env.CRAMBERRY_SQLITE_PATH = resolve(root, 'backend', env.CRAMBERRY_SQLITE_PATH || 'cramberry.db');
const binary = resolve(root, process.platform === 'win32' ? 'backend/out/build/Release/cramberry_server.exe' : 'backend/out/build/cramberry_server');
await stat(binary).catch(() => { throw new Error('Build the backend first; see RUN-LOCAL.md.'); });
const assets = resolve(root, 'frontend/dist');
await stat(resolve(assets, 'index.html'));
const backend = spawn(binary, [], { cwd: resolve(root, 'backend'), env, stdio: 'inherit', windowsHide: true });
const mime = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.png': 'image/png', '.ico': 'image/x-icon', '.woff2': 'font/woff2' };
const server = createServer(async (req, res) => {
  res.setHeader('X-Content-Type-Options', 'nosniff');
  res.setHeader('Referrer-Policy', 'same-origin');
  res.setHeader('X-Frame-Options', 'DENY');
  res.setHeader('Cache-Control', 'no-store');
  if (req.url.startsWith('/api/')) {
    const proxy = request({ hostname: '127.0.0.1', port: Number(env.CRAMBERRY_PORT), path: req.url, method: req.method, headers: { ...req.headers, host: `127.0.0.1:${env.CRAMBERRY_PORT}` } }, upstream => {
      res.writeHead(upstream.statusCode, upstream.headers); upstream.pipe(res);
    });
    proxy.on('error', () => { if (!res.headersSent) res.writeHead(502, { 'Content-Type': 'application/json' }); res.end('{"error":"Backend is starting or unavailable"}'); });
    req.pipe(proxy); return;
  }
  if (!['GET', 'HEAD'].includes(req.method)) { res.writeHead(405); res.end(); return; }
  try {
    const pathname = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
    let target = resolve(assets, '.' + pathname);
    if (target !== assets && !target.startsWith(assets + sep)) { res.writeHead(403); res.end(); return; }
    if (!(await stat(target).catch(() => null))?.isFile()) {
      if (extname(pathname)) { res.writeHead(404); res.end(); return; }
      target = resolve(assets, 'index.html');
    }
    res.setHeader('Content-Type', mime[extname(target)] || 'application/octet-stream');
    res.end(req.method === 'HEAD' ? undefined : await readFile(target));
  } catch { res.writeHead(400); res.end('Invalid request'); }
});
server.on('error', error => { console.error(error.message); backend.kill(); process.exitCode = 1; });
server.listen(3000, '127.0.0.1', () => console.log(`Cramberry: http://127.0.0.1:3000 (${testing ? (liveAi ? 'isolated test data; live AI' : 'isolated test data; AI disabled') : 'local app'}). Ctrl+C to stop.`));
backend.on('exit', code => { server.close(); if (code) process.exitCode = code; });
for (const signal of ['SIGINT', 'SIGTERM']) process.on(signal, () => { backend.kill(); server.close(); });
