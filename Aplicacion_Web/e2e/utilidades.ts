import { randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { basename } from 'node:path';
import { expect, type Locator, type Page } from '@playwright/test';

/**
 * Funciones comunes de las pruebas funcionales. Viven aquí para que cada archivo `*.spec.ts`
 * describa solo su escenario y no repita cómo se registra, se entra o se sube un video.
 */

export const PASSWORD = 'clave-segura-e2e';
export const USES_REAL_VIDEO_APIS = process.env.E2E_MOCK_VIDEO_APIS === 'false';
export const USERS_API_URL = process.env.E2E_USERS_API_URL ?? 'http://localhost:8081';
export const METADATA_API_URL = process.env.E2E_METADATA_API_URL ?? 'http://localhost:8082';
// Con las APIs reales hace falta un video de verdad para transcodificar (E2E_VIDEO_FILE).
const VIDEO_FILE = process.env.E2E_VIDEO_FILE;
// Transcodificar un video real puede tardar; con los simuladores la respuesta es inmediata.
export const PLAYBACK_TIMEOUT_MS = USES_REAL_VIDEO_APIS ? 120_000 : 10_000;
// Registrarse calcula dos hashes PBKDF2 (crear y entrar): ~1 s cada uno en Release, hasta
// ~12 s en Debug con la máquina ocupada.
export const AUTH_TIMEOUT_MS = 60_000;
// HTMLMediaElement.HAVE_CURRENT_DATA: ya hay un cuadro decodificado para mostrar.
const HAVE_CURRENT_DATA = 2;
const VIDEO_ID_BYTES = 16;
const UNIQUE_SUFFIX_BYTES = 3;

/**
 * Nombre único por llamada: la API de usuarios no permite repetirlo y una prueba puede crear
 * varios usuarios en el mismo milisegundo. El prefijo permite controlar el orden por autor.
 */
export function uniqueUsername(prefix = 'e2e'): string {
  return `${prefix}_${Date.now().toString(36)}${randomBytes(UNIQUE_SUFFIX_BYTES).toString('hex')}`;
}

export function newVideoId(): string {
  return randomBytes(VIDEO_ID_BYTES).toString('hex');
}

function videoUpload(title: string) {
  if (VIDEO_FILE !== undefined) {
    return { name: basename(VIDEO_FILE), mimeType: 'video/mp4', buffer: readFileSync(VIDEO_FILE) };
  }
  // Con los simuladores no se procesa el contenido: basta con bytes que la web pueda enviar.
  return { name: `${title}.mp4`, mimeType: 'video/mp4', buffer: Buffer.from('video de prueba') };
}

/** Elige el archivo en el formulario de subida (sirve también para probar que no se envía). */
export async function chooseVideoFile(page: Page, title: string): Promise<void> {
  await page.getByLabel('Archivo de video').setInputFiles(videoUpload(title));
}

async function expectVideoList(page: Page): Promise<void> {
  await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible({
    timeout: AUTH_TIMEOUT_MS,
  });
}

export async function register(page: Page, username: string, email = `${username}@tec.cr`) {
  await page.goto('/register');
  await page.getByLabel('Nombre de usuario').fill(username);
  await page.getByLabel('Correo').fill(email);
  await page.getByLabel('Contraseña', { exact: true }).fill(PASSWORD);
  await page.getByLabel('Repite la contraseña').fill(PASSWORD);
  await page.getByRole('button', { name: 'Crear cuenta' }).click();
  await expectVideoList(page);
}

/** Llena el login y lo envía; quien llama decide qué esperar (éxito o error). */
export async function submitLogin(page: Page, username: string, password = PASSWORD) {
  await page.getByLabel('Nombre de usuario').fill(username);
  await page.getByLabel('Contraseña').fill(password);
  await page.getByRole('button', { name: 'Iniciar sesión' }).click();
}

export async function logIn(page: Page, username: string) {
  await submitLogin(page, username);
  await expectVideoList(page);
}

export async function logOut(page: Page) {
  await page.getByRole('button', { name: 'Cerrar sesión' }).click();
  await expect(page).toHaveURL(/\/login$/);
}

export interface SessionInfo {
  readonly token: string;
  readonly userId: number;
}

/** Lee la sesión que la web guarda al entrar, para llamar a las APIs como esa persona. */
export async function sessionOf(page: Page): Promise<SessionInfo> {
  return page.evaluate(() => {
    const saved = window.sessionStorage.getItem('tecflix.session');
    if (saved === null) throw new Error('No hay sesión E2E en sessionStorage');
    const session = JSON.parse(saved) as { token?: unknown; user?: { id?: unknown } };
    if (typeof session.token !== 'string' || typeof session.user?.id !== 'number') {
      throw new Error('La sesión E2E no tiene token o id de usuario');
    }
    return { token: session.token, userId: session.user.id };
  });
}

/** Sube un video desde la web y devuelve la ruta de su página de detalle. */
export async function uploadVideo(
  page: Page,
  title: string,
  visibility: 'private' | 'public' = 'private',
): Promise<string> {
  await page.getByRole('link', { name: 'Subir video' }).click();
  await expect(page.getByRole('meter')).toBeVisible();
  await chooseVideoFile(page, title);
  await page.getByLabel('Título').fill(title);
  if (visibility === 'public') {
    await page.getByRole('radio', { name: 'Todos' }).check();
  }
  await page.getByRole('button', { name: 'Subir video' }).click();
  await expect(page.getByRole('heading', { name: title })).toBeVisible();
  return new URL(page.url()).pathname;
}

/** Espera el reproductor y, con las APIs reales, exige que muestre imagen sin errores. */
export async function expectPlayback(page: Page, title: string): Promise<void> {
  const player: Locator = page.getByLabel(`Reproductor: ${title}`);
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
}

/** Crea metadata directo en la API (solo con las APIs reales) para preparar el catálogo. */
export async function createMetadata(page: Page, token: string, title: string): Promise<string> {
  const videoId = newVideoId();
  const response = await page.request.post(`${METADATA_API_URL}/api/metadata/videos`, {
    headers: { Authorization: `Bearer ${token}` },
    data: {
      id: videoId,
      title,
      description: 'Dato de prueba desechable',
      topic: 'testing',
      tags: [],
      duration_seconds: 1,
      size_bytes: 64,
      visibility: 'public',
    },
  });
  expect(response.status(), `crear metadata de prueba «${title}»`).toBe(201);
  return videoId;
}

export async function deleteMetadata(page: Page, token: string, videoId: string): Promise<void> {
  await page.request.delete(`${METADATA_API_URL}/api/metadata/videos/${videoId}`, {
    headers: { Authorization: `Bearer ${token}` },
  });
}
