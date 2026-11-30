import { expect, test, type Page } from '@playwright/test';
import {
  chooseVideoFile,
  newVideoId,
  register,
  sessionOf,
  uniqueUsername,
  USERS_API_URL,
} from './utilidades.ts';

const HTTP_OK = 200;

interface QuotaUsage {
  readonly quotaBytes: number;
  readonly usedBytes: number;
}

/**
 * Llena la cuota de verdad, como lo hace streaming al aceptar un video: con el token de servicio
 * contra la API de usuarios. Simular solo la respuesta en el navegador no sirve con MSW, porque
 * su service worker hace la petición y `page.route` no la ve.
 */
async function fillQuota(page: Page): Promise<void> {
  const serviceSecret = process.env.SERVICE_SECRET;
  if (serviceSecret === undefined) {
    throw new Error('Falta SERVICE_SECRET: playwright.config.ts debe compartirlo');
  }
  const { token, userId } = await sessionOf(page);
  const quotaUrl = `${USERS_API_URL}/api/users/${String(userId)}/quota`;

  const current = await page.request.get(quotaUrl, {
    headers: { Authorization: `Bearer ${token}` },
  });
  expect(current.status(), 'consultar la cuota').toBe(HTTP_OK);
  const { quotaBytes, usedBytes } = (await current.json()) as QuotaUsage;

  const reserved = await page.request.post(`${quotaUrl}/usage`, {
    headers: { 'X-Service-Token': serviceSecret },
    // operationId hace la reserva idempotente si Playwright reintenta la prueba.
    data: { deltaBytes: quotaBytes - usedBytes, operationId: newVideoId() },
  });
  expect(reserved.status(), 'reservar el espacio libre').toBe(HTTP_OK);
}

test('con la cuota llena se avisa y no se permite subir', async ({ page }) => {
  let streamingUploads = 0;
  page.on('request', (request) => {
    if (request.method() === 'POST' && new URL(request.url()).pathname === '/api/videos') {
      streamingUploads += 1;
    }
  });

  await register(page, uniqueUsername());
  await fillQuota(page);

  await page.getByRole('link', { name: 'Subir video' }).click();
  await expect(page.getByRole('meter', { name: 'Espacio usado' })).toBeVisible();
  await expect(page.getByRole('alert')).toHaveText('Llegaste al límite de tu espacio');

  await chooseVideoFile(page, 'Video que no cabe');
  await page.getByLabel('Título').fill('Video que no cabe');
  await expect(page.getByRole('button', { name: 'Subir video' })).toBeDisabled();
  expect(streamingUploads, 'peticiones de subida a streaming').toBe(0);
});
