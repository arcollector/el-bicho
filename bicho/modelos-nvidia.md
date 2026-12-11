# Modelos de NVIDIA: cuáles sirven para el bicho

Prueba del 2026-12-11: un pedido, **"poneme my curse"**, a cada uno de los 32 modelos que había en la lista. Se usó una copia de la base real, con `bicho-cli probar`, de a 8 modelos en paralelo. En la base hay dos versiones de *My Curse* de Killswitch Engage: la de estudio y la en vivo de 2012.

Para servir, el modelo tiene que poder chatear **y** usar herramientas (`sql`, `play`).

Es una sola prueba con un solo pedido: alcanza para descartar modelos, no para elegir el modelo por defecto. Los tiempos dependen de cuán cargado esté NVIDIA en ese momento.

## Funcionan (9)

| Modelo | Tardó | Qué hizo |
|---|---|---|
| `nvidia/nemotron-3.5-bolt-e4b` | 2,9 s | El más rápido, pero bruto: puso los 9 temas con "curse" en el título (`play` con una consulta de `LIKE '%Curse%'`) |
| `nvidia/nemotron-3.5-super-vl-120b-a12b` | 3,4 s | Puso las dos versiones |
| `thinkingmachines/inkling-2-mini` | 4,7 s | Puso la de estudio (dos consultas) |
| `nvidia/nemotron-3-ultra-550b-a55b` | 7,9 s | Puso las dos versiones |
| `nvidia/nemotron-3.5-lightning-30b-a3b` | 8,1 s | Primero pasó el id sin `song:`, le contestaron que no existía, se corrigió y la puso |
| `minimaxai/minimax-m3.1-flash` | 14 s | Puso las dos versiones |
| `stepfun-ai/step-5-preview` | 15 s | Puso la de estudio |
| `mistralai/mistral-large-4-1t-a52b` | 18 s | Puso la de estudio |
| `thinkingmachines/inkling-2-small` | 31 s | Puso la de estudio. Anda, pero es muy lento |

## DeepSeek (aparte: su propia clave, api.deepseek.com)

Misma prueba, el mismo día. Además, "¿tengo algo de Queen?" → "sí" y "¿qué tengo de Tiesto?". Cada vuelta tarda alrededor de 1 s: es lo más rápido que probamos.

| Modelo | "poneme my curse" | El "sí" | Qué hizo |
|---|---|---|---|
| `deepseek-flash` | 3,2 s | 0,7 s | Puso la de estudio y mencionó la en vivo. Respuestas buenas y con links |
| `deepseek-v4-pro` | 6,8 s | 1,6 s | Igual de bien. Dos veces se cortó el TLS a mitad de camino (lo salvó el reintento) |

## A medias (3)

- **`nvidia/nemotron-3-nano-omni-30b-a3b-reasoning`** (5,1 s): buscó `LIKE '%curse%'`, encontró 9 temas y preguntó si ponía todos. No se dio cuenta de que se le pedía uno solo.
- **`poolside/laguna-xs-2.1`** (2,3 s): encontró las dos versiones y preguntó cuál ponía, en vez de ponerla. Además mostró los ids en la respuesta.
- **`moonshotai/kimi-k3.1-pro`**: NVIDIA contestó 503 dos veces ("queue max_wait_ms limit reached"): estaba saturado. Hay que probarlo otro día.

## No sirven (20), se sacaron de la lista

- **NVIDIA dice que no existen (404), 12 modelos:** casi todos son de embeddings (convierten texto en números para buscar, no chatean).
  - `bigcode/starcoder2-15b`
  - `google/gemma-3-12b-it`
  - `nvidia/cosmos-reason2-8b`
  - `nvidia/embed-qa-4`
  - `nvidia/llama-3.2-nemoretriever-1b-vlm-embed-v1`
  - `nvidia/llama-3.2-nv-embedqa-1b-v1`
  - `nvidia/nemotron-3.5-embed-1b`
  - `nvidia/nemotron-3.5-embed-8b`
  - `nvidia/nv-embedqa-mistral-7b-v2`
  - `nvidia/nvclip`
  - `perplexity-ai/pplx-decider-v1.3`
  - `snowflake/arctic-embed-l`
- **No son para chatear con herramientas, 6 modelos:** NVIDIA rechaza el pedido con 400, 422 o 500.

  | Modelo | Para qué es |
  |---|---|
  | `fastino/gliner2-pii` | Detecta datos personales |
  | `nvidia/ai-synthetic-video-detector` | Detecta videos falsos |
  | `nvidia/llama-3.1-nemoguard-8b-topic-control` | Filtro de contenido |
  | `nvidia/llama-3.1-nemotron-safety-guard-8b-v3` | Filtro de contenido |
  | `nvidia/nemotron-3.5-content-safety` | Filtro de contenido |
  | `nvidia/riva-translate-4b-instruct-v2` | Traduce |

- **`nvidia/ising-calibration-1.5-31b`:** contesta, pero no es un modelo para chatear. Respondió solo `[My Curse](bicho:disco/173)`, un disco que no tenía que ver, y no puso nada.
- **`z-ai/glm-5.3-flash`:** no contestó en más de 3 minutos, en dos intentos.

## Cómo repetirla

Con la lista de modelos en `models.txt`, uno por línea, y la clave en `trash/.env`:

```sh
printf 'poneme my curse\n' > one.txt
while read m; do
  timeout 100 bicho-cli probar --db bicho.db --key "$NVIDIA_KEY" --modelo $m one.txt > "m/$(echo $m | tr / _).txt" 2>&1 &
done < models.txt; wait
```
