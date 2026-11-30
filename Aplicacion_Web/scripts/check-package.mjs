// Invocar con el ZIP extraído en un directorio temporal exclusivo para la prueba.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { readFile, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { chromium } from '@playwright/test';

const dir = process.argv[2];
const config = join(dir, 'config.json');
const original = await readFile(config);
const server = spawn('python3', [join(dir, 'serve.py'), '--port', '0']);
const stopped = once(server, 'exit');
let browser;
try {
  const [line] = await Promise.race([
    once(server.stdout, 'data'),
    stopped.then(() => {
      throw new Error('El servidor del paquete no arrancó');
    }),
  ]);
  const origin = line.toString().trim();
  browser = await chromium.launch();
  const page = await browser.newPage();
  const errors = [];
  page.on('pageerror', (error) => errors.push(error.message));
  page.on('console', (msg) => {
    if (msg.type() === 'error') errors.push(msg.text());
  });
  await page.route('https://fonts.**/**', (route) => route.fulfill({ body: '' }));
  const user = {
    id: 1,
    username: 'fixture',
    email: 'fixture@example.test',
    createdAt: '',
    usedBytes: 0,
    quotaBytes: 100,
  };
  const video = {
    id: 'demo',
    owner_id: '2',
    owner_name: 'fixture',
    title: 'Video',
    description: '',
    topic: '',
    tags: [],
    duration_seconds: 1,
    size_bytes: 10,
    visibility: 'public',
    uploaded_at: '2026-01-01',
  };
  const seen = new Map();
  await page.route('**/api/**', (route) => {
    const url = new URL(route.request().url());
    seen.set(url.pathname, url.origin);
    let json = { status: 'queued' };
    if (url.pathname === '/api/auth/login') json = { token: 'fixture', user };
    if (url.pathname === '/api/metadata/videos')
      json = { items: [], page: 1, page_size: 20, total: 0 };
    if (url.pathname === '/api/metadata/videos/demo') json = video;
    if (url.pathname.startsWith('/api/users/')) json = user;
    return route.fulfill({ json });
  });
  for (const [profile, base] of [
    ['direct', 8080],
    ['haproxy', 9280],
  ]) {
    if (profile === 'haproxy') await writeFile(config, JSON.stringify({ profile }));
    seen.clear();
    await page.goto(origin + '/login');
    await page.getByLabel('Nombre de usuario').fill('fixture');
    await page.getByLabel('Contraseña').fill('fixturepassword');
    await page.getByRole('button', { name: 'Iniciar sesión' }).click();
    await page.waitForURL('**/videos');
    await page.goto(origin + '/videos/demo');
    await page.getByText(/en cola para procesarse/).waitFor();
    for (const [offset, path] of [
      '/api/auth/login',
      '/api/metadata/videos/demo',
      '/api/videos/demo',
    ].entries()) {
      assert.equal(seen.get(path), 'http://localhost:' + (base + offset + 1));
    }
    await page.evaluate(() => sessionStorage.clear());
    assert.deepEqual(errors, []);
    console.log(profile, 'OK');
  }
  await writeFile(config, '{"profile":"desconocido"}');
  await page.reload();
  assert.match(await page.getByRole('alert').innerText(), /config.json.*direct o haproxy/);
  console.log('Diagnóstico OK');
} finally {
  server.kill();
  await stopped;
  await browser?.close();
  await writeFile(config, original);
}
