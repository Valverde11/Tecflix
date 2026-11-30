import { expect, test, type Page, type Response } from '@playwright/test';
import {
  createMetadata,
  deleteMetadata,
  register,
  sessionOf,
  uniqueUsername,
  USES_REAL_VIDEO_APIS,
} from './utilidades.ts';

// Una página de la web trae 10 videos: con 11 propios siempre hay una segunda página.
const PAGE_SIZE = 10;
const SEEDED_VIDEOS = PAGE_SIZE + 1;

interface CatalogItem {
  readonly title: string;
  readonly owner_name: string;
  readonly uploaded_at: string;
}

interface SortCase {
  readonly option: string;
  readonly sort: string;
  readonly order: 'asc' | 'desc';
  readonly field: keyof CatalogItem;
}

// El último orden probado: la paginación se revisa sobre él.
const OLDEST_FIRST: SortCase = {
  option: 'uploadedAt-asc',
  sort: 'uploaded_at',
  order: 'asc',
  field: 'uploaded_at',
};

// Las tres formas de ordenar que pide el enunciado: título, autor y fecha de carga.
const SORT_CASES: readonly SortCase[] = [
  { option: 'title-asc', sort: 'title', order: 'asc', field: 'title' },
  { option: 'author-desc', sort: 'author', order: 'desc', field: 'owner_name' },
  OLDEST_FIRST,
];

function isCatalogRequest(response: Response, sort: string, order: string, page: number) {
  const url = new URL(response.url());
  return (
    url.pathname === '/api/metadata/videos' &&
    url.searchParams.get('sort') === sort &&
    url.searchParams.get('order') === order &&
    url.searchParams.get('page') === String(page) &&
    url.searchParams.get('page_size') === String(PAGE_SIZE)
  );
}

/**
 * Comparación sin distinguir mayúsculas ni tildes: MongoDB ordena con collation en español y
 * puede desempatar distinto, pero nunca contradice este orden base.
 */
function compareBase(left: string, right: string): number {
  return left.localeCompare(right, 'es', { sensitivity: 'base' });
}

function expectSorted(items: readonly CatalogItem[], { field, order }: SortCase): void {
  for (let index = 1; index < items.length; index += 1) {
    const previous = items[index - 1]?.[field] ?? '';
    const current = items[index]?.[field] ?? '';
    const comparison = compareBase(previous, current);
    expect(
      order === 'asc' ? comparison : -comparison,
      `«${previous}» antes de «${current}»`,
    ).toBeLessThanOrEqual(0);
  }
}

/** La web debe mostrar los videos tal como los devolvió la API, sin reordenarlos. */
async function expectListShows(page: Page, items: readonly CatalogItem[]): Promise<void> {
  const titles = page
    .getByRole('list', { name: 'Lista de videos' })
    .getByRole('heading', { level: 2 });
  await expect(titles).toHaveText(items.map((item) => item.title));
}

async function catalogItems(response: Response): Promise<readonly CatalogItem[]> {
  const body = (await response.json()) as { items: CatalogItem[] };
  return body.items;
}

test('el catálogo se ordena por título, autor y fecha, y se pagina, en la API de metadata', async ({
  page,
}) => {
  await register(page, uniqueUsername('catalogo'));
  const { token } = await sessionOf(page);
  // Con MSW el catálogo simulado ya trae 25 videos; con las APIs reales se crean 11.
  const seededIds: string[] = [];
  if (USES_REAL_VIDEO_APIS) {
    for (let index = 0; index < SEEDED_VIDEOS; index += 1) {
      seededIds.push(
        await createMetadata(page, token, `Catálogo E2E ${String(index).padStart(2, '0')}`),
      );
    }
    await page.reload();
  }

  try {
    for (const sortCase of SORT_CASES) {
      await test.step(`ordenar: ${sortCase.option}`, async () => {
        const response = page.waitForResponse((candidate) =>
          isCatalogRequest(candidate, sortCase.sort, sortCase.order, 1),
        );
        await page.getByLabel('Ordenar por').selectOption(sortCase.option);
        const items = await catalogItems(await response);

        expect(items.length).toBeGreaterThan(0);
        expectSorted(items, sortCase);
        await expectListShows(page, items);
        await expect(page).toHaveURL(new RegExp(`sort=${sortCase.option}`));
      });
    }

    await test.step('paginar', async () => {
      const response = page.waitForResponse((candidate) =>
        isCatalogRequest(candidate, OLDEST_FIRST.sort, OLDEST_FIRST.order, 2),
      );
      await page.getByRole('link', { name: 'Siguiente' }).click();
      const items = await catalogItems(await response);

      await expectListShows(page, items);
      await expect(page.getByRole('navigation', { name: 'Páginas de videos' })).toContainText(
        'Página 2 de',
      );
      await expect(page).toHaveURL(/page=2/);
    });
  } finally {
    for (const videoId of seededIds) {
      await deleteMetadata(page, token, videoId);
    }
  }
});
