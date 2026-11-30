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
 * El escenario recibe los títulos que la API de metadata le mandó en su primera lista.
 */
async function withOtherUser(
  browser: Browser,
  baseURL: string | undefined,
  scenario: (page: Page, listedTitles: readonly string[]) => Promise<void>,
): Promise<void> {
  const context = await browser.newContext({ baseURL });
  try {
    const page = await context.newPage();
    // Se espera desde antes de registrarse: sin sesión no se pide ninguna lista, así que la
    // primera respuesta es la de esta persona. Recargar para pedirla otra vez fallaba a veces:
    // atrapaba la respuesta anterior y el navegador descartaba su cuerpo al navegar.
    const firstList = page.waitForResponse(
      (candidate) => new URL(candidate.url()).pathname === '/api/metadata/videos' && candidate.ok(),
    );
    await register(page, uniqueUsername('otro'));
    const body = (await (await firstList).json()) as { items: { title: string }[] };
    await scenario(
      page,
      body.items.map((item) => item.title),
    );
  } finally {
    await context.close();
  }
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

    await withOtherUser(browser, baseURL, async (other, listedTitles) => {
      expect(listedTitles).not.toContain(title);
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

    await withOtherUser(browser, baseURL, async (other, listedTitles) => {
      expect(listedTitles).toContain(title);
      await other.getByRole('link', { name: title, exact: true }).click();
      await expect(other.getByRole('heading', { name: title })).toBeVisible();
      await expectPlayback(other, title);

      for (const ownerAction of ['Editar datos', 'Eliminar video', 'Hacer privado']) {
        await expect(other.getByRole('button', { name: ownerAction })).toHaveCount(0);
      }
    });
  });
});
