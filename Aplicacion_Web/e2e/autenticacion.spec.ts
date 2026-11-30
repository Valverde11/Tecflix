import { expect, test } from '@playwright/test';
import {
  AUTH_TIMEOUT_MS,
  logOut,
  newVideoId,
  PASSWORD,
  register,
  sessionOf,
  submitLogin,
  uniqueUsername,
} from './utilidades.ts';

/**
 * Registro e inicio de sesión contra la API de usuarios real (en los dos modos de E2E):
 * los errores deben llegar a la pantalla y nadie entra sin sesión.
 */
test.describe('autenticación', () => {
  test('registrar un usuario repetido muestra el error y no crea la cuenta', async ({ page }) => {
    const username = uniqueUsername();
    await register(page, username);
    await logOut(page);

    await page.goto('/register');
    await page.getByLabel('Nombre de usuario').fill(username);
    // Otro correo: así el único dato repetido es el nombre de usuario.
    await page.getByLabel('Correo').fill(`otro_${username}@tec.cr`);
    await page.getByLabel('Contraseña', { exact: true }).fill(PASSWORD);
    await page.getByLabel('Repite la contraseña').fill(PASSWORD);
    await page.getByRole('button', { name: 'Crear cuenta' }).click();

    // El error se muestra junto al campo culpable, que queda marcado como inválido.
    const usernameField = page.getByLabel('Nombre de usuario');
    await expect(usernameField).toHaveAttribute('aria-invalid', 'true');
    await expect(usernameField).toHaveAccessibleDescription(
      'Ese nombre de usuario ya existe. Prueba con otro.',
    );
    await expect(page).toHaveURL(/\/register$/);
  });

  test('iniciar sesión con contraseña incorrecta muestra el error y no entra', async ({ page }) => {
    const username = uniqueUsername();
    await register(page, username);
    await logOut(page);

    await submitLogin(page, username, `${PASSWORD}-incorrecta`);

    await expect(page.getByRole('alert')).toHaveText('El usuario o la contraseña no coinciden.');
    await expect(page).toHaveURL(/\/login$/);
    // Sin sesión guardada: recargar no puede dejarla entrar.
    await expect(sessionOf(page)).rejects.toThrow();
  });

  test('sin sesión, las páginas privadas llevan al login y después vuelven a la pedida', async ({
    page,
  }) => {
    for (const path of ['/videos', '/upload', `/videos/${newVideoId()}`]) {
      await page.goto(path);
      await expect(page, `${path} sin sesión`).toHaveURL(/\/login$/);
    }

    const username = uniqueUsername();
    await register(page, username);
    await logOut(page);
    await page.goto('/upload');
    await expect(page).toHaveURL(/\/login$/);
    await submitLogin(page, username);
    await expect(page.getByRole('heading', { name: 'Subir video' })).toBeVisible({
      timeout: AUTH_TIMEOUT_MS,
    });
    await expect(page).toHaveURL(/\/upload$/);
  });
});
