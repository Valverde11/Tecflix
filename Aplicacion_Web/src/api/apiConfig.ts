export interface ApiConfig {
  readonly usersApiUrl: string;
  readonly metadataApiUrl: string;
  readonly streamingApiUrl: string;
}

type EnvSource = Readonly<Record<string, unknown>>;

const ALLOWED_PROTOCOLS = ['http:', 'https:'];

function readApiUrl(env: EnvSource, name: string): string {
  const value = env[name];
  if (typeof value !== 'string' || value === '') {
    throw new Error(`Falta la variable de entorno ${name} (ver .env.example)`);
  }
  if (!URL.canParse(value) || !ALLOWED_PROTOCOLS.includes(new URL(value).protocol)) {
    throw new Error(`La variable de entorno ${name} no es una URL http(s)`);
  }
  const url = new URL(value);
  if (url.username || url.password || url.search || url.hash) {
    throw new Error(`${name} no admite credenciales, consulta ni fragmento`);
  }
  // Las rutas empiezan con "/": una barra final daría URLs con "//".
  return url.href.replace(/\/+$/, '');
}

export function loadApiConfig(env: EnvSource): ApiConfig {
  return {
    usersApiUrl: readApiUrl(env, 'VITE_USERS_API_URL'),
    metadataApiUrl: readApiUrl(env, 'VITE_METADATA_API_URL'),
    streamingApiUrl: readApiUrl(env, 'VITE_STREAMING_API_URL'),
  };
}

/** Orígenes del navegador para los perfiles del laboratorio o tres URLs explícitas. */
export function loadPublicConfig(value: unknown, location: URL): ApiConfig {
  if (typeof value !== 'object' || value === null || Array.isArray(value)) {
    throw new Error('config.json debe contener un objeto JSON');
  }
  const settings = value as EnvSource;
  if (!('profile' in settings)) return loadApiConfig(settings);
  if (Object.keys(settings).length !== 1) {
    throw new Error('Elige un perfil o indica las tres URLs por separado');
  }
  const profile = settings.profile;
  if (profile !== 'direct' && profile !== 'haproxy') {
    throw new Error('El perfil debe ser direct o haproxy');
  }
  const base = profile === 'direct' ? 8080 : 9280;
  const origin = (offset: number) =>
    `${location.protocol}//${location.hostname}:${String(base + offset)}`;
  return { usersApiUrl: origin(1), metadataApiUrl: origin(2), streamingApiUrl: origin(3) };
}
