import { expect, test, type Browser, type Page } from '@playwright/test';
import {
  expectPlayback,
  register,
  uniqueUsername,
  uploadVideo,
  USES_REAL_VIDEO_APIS,
} from './utilidades.ts';

const NO_ACCESS_MESSAGE = 'Este video no existe o no tienes acceso a él';

/**
 * Otra persona en su propio navegador (contexto aparte: otra sesión, otro sessionStorage).
 * `baseURL` se pasa explícito porque un contexto nuevo no hereda las opciones de `use`.
 */
async function withOtherUser(
  browser: Browser,
  baseURL: string | undefined,
  scenario: (page: Page) => Promise<void>,
): Promise<void> {
  const context = await browser.newContext({ baseURL });
  try {
    const page = await context.newPage();
    await register(page, uniqueUsername('otro'));
    await scenario(page);
  } finally {
    await context.close();
  }
}

/** Recarga la lista y devuelve los títulos que mandó la API de metadata. */
async function listedTitles(page: Page): Promise<string[]> {
  const response = page.waitForResponse(
    (candidate) => new URL(candidate.url()).pathname === '/api/metadata/videos' && candidate.ok(),
  );
  await page.reload();
  const body = (await (await response).json()) as { items: { title: string }[] };
  return body.items.map((item) => item.title);
}

/**
 * "Los videos mostrados incluyen los subidos por el mismo usuario y cualquier otro video
 * público": lo decide la API de metadata (y streaming al servir el video), no la web.
 */
test.describe('privacidad', () => {
  // Con MSW el catálogo simulado vive dentro de cada navegador: dos usuarios no lo comparten.
  test.skip(!USES_REAL_VIDEO_APIS, 'Necesita las APIs reales (E2E_MOCK_VIDEO_APIS=false)');

  test('un video privado solo lo ve su dueño', async ({ page, browser, baseURL }) => {
    const title = `Privado ${uniqueUsername()}`;
    await register(page, uniqueUsername('duena'));
    const videoPath = await uploadVideo(page, title, 'private');

    await withOtherUser(browser, baseURL, async (other) => {
      expect(await listedTitles(other)).not.toContain(title);
      await expect(other.getByRole('link', { name: title, exact: true })).toHaveCount(0);

      // Ni siquiera con el enlace directo.
      await other.goto(videoPath);
      await expect(other.getByRole('heading', { name: NO_ACCESS_MESSAGE })).toBeVisible();
      await expect(other.getByLabel(`Reproductor: ${title}`)).toHaveCount(0);
    });
  });

  test('un video público lo ve y lo reproduce otro usuario, pero no puede editarlo ni borrarlo', async ({
    page,
    browser,
    baseURL,
  }) => {
    const title = `Publico ${uniqueUsername()}`;
    await register(page, uniqueUsername('duena'));
    // Se sube ya público: si el dueño lo abriera como privado, streaming guardaría esa
    // visibilidad unos segundos en su caché (O4) y el otro usuario recibiría 403 mientras tanto.
    // El cambio con el botón lo prueba recorrido-completo.spec.ts.
    await uploadVideo(page, title, 'public');

    await withOtherUser(browser, baseURL, async (other) => {
      expect(await listedTitles(other)).toContain(title);
      await other.getByRole('link', { name: title, exact: true }).click();
      await expect(other.getByRole('heading', { name: title })).toBeVisible();
      await expectPlayback(other, title);

      for (const ownerAction of ['Editar datos', 'Eliminar video', 'Hacer privado']) {
        await expect(other.getByRole('button', { name: ownerAction })).toHaveCount(0);
      }
    });
  });
});
