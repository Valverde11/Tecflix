import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { expect, test, type Page } from '@playwright/test';

const PASSWORD = 'clave-segura-e2e';
const VIDEO_TITLE = 'Clase de arboles B';
const UPDATED_VIDEO_TITLE = 'Clase de arboles B editada';
// Con las APIs reales hace falta un video de verdad para transcodificar (E2E_VIDEO_FILE).
const VIDEO_FILE = process.env.E2E_VIDEO_FILE;
const USES_REAL_VIDEO_APIS = process.env.E2E_MOCK_VIDEO_APIS === 'false';
const METADATA_API_URL = process.env.E2E_METADATA_API_URL ?? 'http://localhost:8082';
// Transcodificar un video real puede tardar; con los simuladores la respuesta es inmediata.
const PLAYBACK_TIMEOUT_MS = USES_REAL_VIDEO_APIS ? 120_000 : 10_000;
const HAVE_CURRENT_DATA = 2;
// Registrarse calcula dos hashes PBKDF2 (crear y entrar): ~1 s cada uno en Release, hasta
// ~12 s en Debug con la máquina ocupada.
const AUTH_TIMEOUT_MS = 60_000;

/** Nombre único por corrida: la API de usuarios no permite repetirlo. */
function uniqueUsername(): string {
  return `e2e_${Date.now().toString(36)}`;
}

function videoUpload() {
  if (VIDEO_FILE !== undefined) {
    return { name: basename(VIDEO_FILE), mimeType: 'video/mp4', buffer: readFileSync(VIDEO_FILE) };
  }
  // Con los simuladores no se procesa el contenido: basta con bytes que la web pueda enviar.
  return {
    name: `${VIDEO_TITLE}.mp4`,
    mimeType: 'video/mp4',
    buffer: Buffer.from('video de prueba'),
  };
}

async function register(page: Page, username: string) {
  await page.goto('/register');
  await page.getByLabel('Nombre de usuario').fill(username);
  await page.getByLabel('Correo').fill(`${username}@tec.cr`);
  await page.getByLabel('Contraseña', { exact: true }).fill(PASSWORD);
  await page.getByLabel('Repite la contraseña').fill(PASSWORD);
  await page.getByRole('button', { name: 'Crear cuenta' }).click();
  await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible({
    timeout: AUTH_TIMEOUT_MS,
  });
}

async function logIn(page: Page, username: string) {
  await page.getByLabel('Nombre de usuario').fill(username);
  await page.getByLabel('Contraseña').fill(PASSWORD);
  await page.getByRole('button', { name: 'Iniciar sesión' }).click();
  await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible({
    timeout: AUTH_TIMEOUT_MS,
  });
}

async function sessionToken(page: Page): Promise<string> {
  return page.evaluate(() => {
    const saved = window.sessionStorage.getItem('tecflix.session');
    if (saved === null) throw new Error('No hay sesión E2E en sessionStorage');
    const session = JSON.parse(saved) as { token?: unknown };
    if (typeof session.token !== 'string') throw new Error('La sesión E2E no contiene token');
    return session.token;
  });
}

async function metadataRequest(
  page: Page,
  token: string,
  method: 'POST' | 'DELETE',
  videoId: string | null,
  video?: Record<string, unknown>,
): Promise<number> {
  const url = `${METADATA_API_URL}/api/metadata/videos${videoId === null ? '' : `/${videoId}`}`;
  const headers = { Authorization: `Bearer ${token}` };
  if (method === 'POST') {
    return (await page.request.post(url, { headers, data: video })).status();
  }
  return (await page.request.delete(url, { headers })).status();
}

async function seedCatalogPageFixtures(page: Page, token: string): Promise<string[]> {
  const ids: string[] = [];
  for (let index = 0; index < 10; index += 1) {
    const videoId = randomBytes(16).toString('hex');
    const title = `ZZZ E2E catalog item ${String(index).padStart(2, '0')}`;
    const status = await metadataRequest(page, token, 'POST', null, {
      id: videoId,
      title,
      description: 'Disposable pagination fixture',
      topic: 'testing',
      tags: [],
      duration_seconds: 1,
      size_bytes: 64,
      visibility: 'public',
    });
    expect(status, `metadata fixture ${title}`).toBe(201);
    ids.push(videoId);
  }
  return ids;
}

test('registro → login → subir → transcodificar → catalogar → editar → borrar → cuota', async ({ page }) => {
  const username = uniqueUsername();
  let streamingUploads = 0;
  let quotaIsFull = false;
  let uploadedVideoPath = '';
  page.on('request', (request) => {
    if (request.method() === 'POST' && new URL(request.url()).pathname === '/api/videos') {
      streamingUploads += 1;
    }
  });
  await page.route('**/quota', async (route) => {
    if (!quotaIsFull) {
      await route.continue();
      return;
    }
    await route.fulfill({
      status: 200,
      contentType: 'application/json',
      body: JSON.stringify({ quotaBytes: 100, usedBytes: 100 }),
    });
  });

  await test.step('registro', async () => {
    await register(page, username);
    await page.getByRole('button', { name: 'Cerrar sesión' }).click();
    await expect(page).toHaveURL(/\/login$/);
  });

  await test.step('login', async () => {
    await logIn(page, username);
    await expect(page.getByText(username)).toBeVisible();
  });

  await test.step('subir', async () => {
    await page.getByRole('link', { name: 'Subir video' }).click();
    await expect(page.getByRole('meter')).toBeVisible();
    await page.getByLabel('Archivo de video').setInputFiles(videoUpload());
    await page.getByLabel('Título').fill(VIDEO_TITLE);
    await page.getByRole('button', { name: 'Subir video' }).click();
    await expect(page.getByRole('heading', { name: VIDEO_TITLE })).toBeVisible();
    uploadedVideoPath = new URL(page.url()).pathname;
  });

  await test.step('reproducir', async () => {
    const player = page.getByLabel(`Reproductor: ${VIDEO_TITLE}`);
    await expect(player).toBeVisible({ timeout: PLAYBACK_TIMEOUT_MS });
    // Los simuladores no sirven HLS: solo con las APIs reales se puede exigir imagen.
    if (USES_REAL_VIDEO_APIS) {
      await expect(page.getByRole('alert')).toHaveCount(0);
      await expect
        .poll(() => player.evaluate((video: HTMLVideoElement) => video.readyState), {
          timeout: PLAYBACK_TIMEOUT_MS,
        })
        .toBeGreaterThanOrEqual(HAVE_CURRENT_DATA);
    }
  });

  const token = await sessionToken(page);
  const catalogIds = USES_REAL_VIDEO_APIS
    ? await seedCatalogPageFixtures(page, token)
    : [];
  const firstCatalogTitle = USES_REAL_VIDEO_APIS
    ? 'ZZZ E2E catalog item 09'
    : 'Transcodificar con FFmpeg (parte 2)';
  const uploadCountBeforeQuotaCheck = streamingUploads;

  try {
    await test.step('ordenar y paginar catálogo', async () => {
      await page.getByRole('link', { name: 'Tecflix' }).click();
      await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible();
      await page.getByLabel('Ordenar por').selectOption('title-desc');
      await expect(page).toHaveURL(/sort=title-desc/);
      const videoList = page.getByRole('list', { name: 'Lista de videos' });
      await expect(videoList.getByRole('link', { name: firstCatalogTitle, exact: true }))
        .toBeVisible();
      await page.getByRole('link', { name: 'Siguiente' }).click();
      await expect(page.getByRole('navigation', { name: 'Páginas de videos' }))
        .toContainText('Página 2 de');
      await expect(page).toHaveURL(/page=2/);
    });

    await test.step('editar metadata y cambiar visibilidad', async () => {
      if (USES_REAL_VIDEO_APIS) {
        // Los 10 videos de prueba se crean después de la subida: en "Más recientes" llenan
        // la primera página y el video subido queda fuera. Se abre directo por su URL.
        // (Con MSW no se puede recargar: los datos simulados viven en memoria.)
        await page.goto(uploadedVideoPath);
      } else {
        await page.getByLabel('Ordenar por').selectOption('uploadedAt-desc');
        await page.getByRole('link', { name: VIDEO_TITLE, exact: true }).click();
      }
      await expect(page.getByRole('heading', { name: VIDEO_TITLE })).toBeVisible();
      await page.getByRole('button', { name: 'Editar datos' }).click();
      await page.getByLabel('Título').fill(UPDATED_VIDEO_TITLE);
      await page.getByLabel('Descripción').fill('Metadata editada en Playwright');
      await page.getByRole('button', { name: 'Guardar cambios' }).click();
      await expect(page.getByRole('heading', { name: UPDATED_VIDEO_TITLE })).toBeVisible();

      await page.getByRole('button', { name: 'Hacer público' }).click();
      await expect(page.getByRole('button', { name: 'Hacer privado' })).toBeVisible();
      await page.getByRole('button', { name: 'Hacer privado' }).click();
      await expect(page.getByRole('button', { name: 'Hacer público' })).toBeVisible();
    });

    await test.step('eliminar video', async () => {
      await page.getByRole('button', { name: 'Eliminar video' }).click();
      await expect(page.getByText(`¿Eliminar «${UPDATED_VIDEO_TITLE}»?`)).toBeVisible();
      await page.getByRole('button', { name: 'Sí, eliminar' }).click();
      await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible();
      await expect(page.getByRole('link', { name: UPDATED_VIDEO_TITLE, exact: true }))
        .toHaveCount(0);
    });

    await test.step('cuota agotada bloquea otra subida', async () => {
      quotaIsFull = true;
      await page.getByRole('link', { name: 'Subir video' }).click();
      await expect(page.getByRole('alert')).toHaveText('Llegaste al límite de tu espacio');
      await page.getByLabel('Archivo de video').setInputFiles(videoUpload());
      await expect(page.getByRole('button', { name: 'Subir video' })).toBeDisabled();
      expect(streamingUploads).toBe(uploadCountBeforeQuotaCheck);
    });
  } finally {
    for (const videoId of catalogIds) {
      await metadataRequest(page, token, 'DELETE', videoId);
    }
  }
});
