# Cinco índices del catálogo con medición HTTP

Se evaluaron cinco cambios de configuración independientes para las consultas que ya implementa el catálogo de metadata. Cada índice combina los filtros de igualdad con el campo de ordenación y el desempate por `_id`. En ordenaciones de texto se conserva la collation española de la API. Las mediciones usan el mismo ejecutable antes y después. Las definiciones desplegables están en `infraestructure/mongo-v2/catalog-indexes.json`.

| Consulta GET del catálogo público | HTTP 200/s antes → después | p50 ms antes → después | p95 ms antes → después | Errores |
|---|---:|---:|---:|---:|
| Fecha de subida | 238,45 → 1 430,78 | 16,27 → 2,74 | 17,95 → 3,32 | 0 % |
| Título | 259,79 → 1 314,52 | 14,89 → 2,80 | 17,68 → 3,47 | 0 % |
| Autor | 281,45 → 1 362,46 | 13,83 → 2,85 | 14,80 → 3,35 | 0 % |
| Etiqueta y fecha | 420,43 → 1 681,77 | 9,51 → 2,31 | 10,44 → 2,92 | 0 % |
| Etiqueta y título | 305,48 → 823,85 | 12,69 → 4,68 | 15,54 → 5,73 | 0 % |

El 28-11-2026 se usó un Mac ARM64, un proceso instrumentado de metadata, MongoDB 8.0.34 con directorio privado y caché WiredTiger de 0,25 GiB. Se sembraron 24 000 videos, de los cuales 16 000 eran públicos y 4 000 públicos con la etiqueta elegida. Se pidió la primera página de diez elementos. Cada par usa idéntico binario, conjunto de datos y carga. Hubo doce peticiones de calentamiento y cuatro clientes en bucle cerrado durante 1,5 s; se incluyó el tiempo de las respuestas en vuelo. Se hicieron tres pares, alternando el orden antes/después. La tabla muestra las medianas de las tres tasas y de los percentiles por corrida. El cuerpo de cada HTTP 200 debía tener el mismo SHA256 que el de referencia para esa consulta. La tasa solo cuenta respuestas correctas. No se muestrearon CPU ni RSS durante estas ventanas.

## Auditoría contra el dashboard V1 · 2026-11-29

El script `scripts/tecflix_v2_catalog_benchmark.py` define cinco patrones distintos en `QUERIES`: fecha pública, título público, autor público, etiqueta+fecha y etiqueta+título. Para cada patrón alterna el índice nombrado en `infraestructure/mongo-v2/catalog-indexes.json` y exige que el SHA256 del cuerpo HTTP coincida con la respuesta de referencia. Por tanto, las cinco filas anteriores son cinco casos de benchmark HTTP diferenciados; no son cinco series de Grafana.

| Caso medido | Índice | Dimensión disponible en el dashboard V1 | ¿La métrica del dashboard lo respalda por separado? |
|---|---|---|---|
| Catálogo público por fecha | `public_date_id` | `GET /api/metadata/videos`, agregada por servicio/ruta | No: no hay label de sort ni índice. |
| Catálogo público por título | `public_title_id` | La misma ruta agregada | No: no distingue `sort=title`. |
| Catálogo público por autor | `public_author_id` | La misma ruta agregada | No: no distingue `sort=author`. |
| Catálogo por etiqueta y fecha | `tag_date_id` | La misma ruta agregada | No: no expone el filtro `tag` ni el índice usado. |
| Catálogo por etiqueta y título | `tag_title_id` | La misma ruta agregada | No: no distingue etiqueta, orden ni plan de Mongo. |

El panel `Latencia p95 por servicio y ruta` y los histogramas de Prometheus agrupan por `service_name`/`http_route`; el catálogo queda como una sola ruta sin los query parameters ni el índice ganador. Los archivos `performance/results/after-o1/` a `after-o5/` sí contienen CSV comparativos `baseline-v1`, pero sus filas son escenarios generales (`journey_*`, `catalog_v8/v32`), no las cinco combinaciones `sort`/`tag` anteriores. No sirven para atribuir un efecto a cada índice.

Conclusión de aceptación: hay cinco patrones de consulta distintos medidos directamente por el benchmark aislado, pero **0/5 tienen respaldo individual en una métrica/panel del dashboard V1**. La tabla numérica inicial es evidencia del harness HTTP en un fixture Mongo sintético, no evidencia atribuible a Grafana. El benchmark de índices no muestreó CPU/RSS y no se ejecutó de nuevo en este ciclo. El requisito de mejoras sustentadas por el dashboard queda **PARCIAL** hasta disponer de dimensiones observables por consulta o de evidencia equivalente aceptada por el equipo.
```bash
python3 scripts/tecflix_v2_catalog_benchmark.py build/metadata-mongo/metadata-service \
  build/catalog-indexes-repeticion.json
python3 scripts/tecflix_v2_mongo_replica_lab.py --metadata build/metadata-mongo/metadata-service --catalog-indexes
```

La primera ejecución salió con código 0. El JSON adjunto contiene las 30 corridas individuales. La segunda creó los cinco índices juntos en una réplica aislada, exigió commit del índice con los miembros con voto y comprobó su presencia tras una elección. Se conservaron los datos confirmados, se recuperaron lecturas y escrituras y ambas APIs respondieron 503 al perder la mayoría. El log local está en `build/v2-cierre-indexes-failover.log`.

La rama local de seguimiento `origin/Load-test` contiene el cliente del compañero en `loadtest/`. Su histograma incluye intentos fallidos. Para esta comparación se reutilizó el resumen de éxitos de `tecflix_v2_load_probe.py` de la rama SPOF, con verificación adicional del cuerpo. Los resultados describen lecturas en este catálogo sintético. Los índices ocupan espacio y aumentan el trabajo por escritura. El beneficio combinado y el coste sobre cargas de escritura reales requieren otra medición antes de aplicar la configuración en desarrollo. El JSON de definiciones permite aplicar una selección de índices con `createIndexes` al catálogo autorizado. Durante esta misión solo se aplicó a fixtures.
