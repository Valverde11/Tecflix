import { expect, test } from '@playwright/test';
import {
  expectPlayback,
  logIn,
  logOut,
  register,
  uniqueUsername,
  uploadVideo,
} from './utilidades.ts';

const VIDEO_TITLE = 'Clase de arboles B';
const UPDATED_VIDEO_TITLE = 'Clase de arboles B editada';

/**
 * Camino feliz de la aplicación web, de punta a punta: lo que una persona hace con sus videos.
 * El catálogo, la cuota, la privacidad y los errores de acceso tienen su propio archivo.
 */
test('recorrido completo: registro, login, subir, reproducir, editar, visibilidad y eliminar', async ({
  page,
}) => {
  const username = uniqueUsername();

  await test.step('registro', async () => {
    await register(page, username);
    await logOut(page);
  });

  await test.step('login', async () => {
    await logIn(page, username);
    await expect(page.getByText(username)).toBeVisible();
  });

  await test.step('subir', async () => {
    await uploadVideo(page, VIDEO_TITLE);
  });

  await test.step('reproducir', async () => {
    await expectPlayback(page, VIDEO_TITLE);
  });

  await test.step('editar metadata', async () => {
    await page.getByRole('button', { name: 'Editar datos' }).click();
    await page.getByLabel('Título').fill(UPDATED_VIDEO_TITLE);
    await page.getByLabel('Descripción').fill('Metadata editada en Playwright');
    await page.getByRole('button', { name: 'Guardar cambios' }).click();
    await expect(page.getByRole('heading', { name: UPDATED_VIDEO_TITLE })).toBeVisible();
  });

  await test.step('cambiar visibilidad', async () => {
    await page.getByRole('button', { name: 'Hacer público' }).click();
    await expect(page.getByRole('button', { name: 'Hacer privado' })).toBeVisible();
    await page.getByRole('button', { name: 'Hacer privado' }).click();
    await expect(page.getByRole('button', { name: 'Hacer público' })).toBeVisible();
  });

  await test.step('eliminar', async () => {
    await page.getByRole('button', { name: 'Eliminar video' }).click();
    await expect(page.getByText(`¿Eliminar «${UPDATED_VIDEO_TITLE}»?`)).toBeVisible();
    await page.getByRole('button', { name: 'Sí, eliminar' }).click();
    await expect(page.getByRole('heading', { name: 'Videos' })).toBeVisible();
    await expect(page.getByRole('link', { name: UPDATED_VIDEO_TITLE, exact: true })).toHaveCount(0);
  });
});
