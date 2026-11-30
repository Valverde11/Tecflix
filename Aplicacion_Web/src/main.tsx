import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { loadApiConfig, loadPublicConfig, type ApiConfig } from './api/apiConfig';
import { createServices } from './api/createServices';
import { App } from './App';
import './styles/global.css';

/**
 * Simula metadata y streaming mientras no estén integradas; usuarios sigue siendo la API real.
 * La comprobación de DEV deja este código y el worker fuera del build de producción.
 */
async function startVideoApisMock(config: ApiConfig): Promise<void> {
  if (import.meta.env.DEV && import.meta.env.VITE_MOCK_VIDEO_APIS === 'true') {
    const { network } = await import('virtual:msw');
    const { createMetadataHandlers, createStreamingHandlers } = await import('./test/handlers');
    network.configure({
      handlers: [
        ...createMetadataHandlers(config.metadataApiUrl),
        ...createStreamingHandlers(config.streamingApiUrl),
      ],
      onUnhandledFrame: 'bypass',
    });
    await network.enable();
  }
}

const rootElement = document.getElementById('root');
if (rootElement === null) {
  throw new Error('index.html no tiene el elemento #root');
}

async function readConfig(): Promise<ApiConfig> {
  if (import.meta.env.DEV) return loadApiConfig(import.meta.env);
  const response = await fetch('/config.json', { cache: 'no-store' });
  if (!response.ok) throw new Error(`config.json devolvió HTTP ${String(response.status)}`);
  const settings: unknown = await response.json();
  return loadPublicConfig(settings, new URL(window.location.href));
}

const root = createRoot(rootElement);
try {
  const config = await readConfig();
  await startVideoApisMock(config);
  const services = createServices(config, window.sessionStorage);
  root.render(
    <StrictMode>
      <App services={services} />
    </StrictMode>,
  );
} catch (error) {
  root.render(
    <p role="alert">
      No se pudo iniciar Tecflix. Revisa {import.meta.env.DEV ? '.env' : 'config.json'}.{' '}
      {error instanceof Error ? error.message : 'Configuración inválida'}
    </p>,
  );
}
