# Modelos de OpenAI para el bicho (por OpenRouter)

Prueba del 2026-12-11. Los modelos de OpenAI se usaron a través de OpenRouter, porque la cuenta de OpenAI no tenía crédito.

Cada modelo recibió dos pedidos en chats separados: "poneme my curse" y "dame grindcore!!!". Se probaron 33 modelos, 8 a la vez, con la base real. La prueba completa costó alrededor de 1,20 dólares.

Quedaron afuera:
- las variantes `:batch`, que no contestan en el momento;
- las `codex`, que son para programar;
- las más caras: las `pro` de 21 a 30 dólares por millón y `gpt-5.6-cyber`.

## Resultados

En las columnas de cada pedido:
- el tiempo es lo que tardó la respuesta entera;
- "v" son las vueltas con el modelo;
- ✓ significa que puso música;
- ✗ significa que no puso nada;
- ⚠ significa que hubo un error de conexión.

El costo es la suma de los dos pedidos, con los precios de OpenRouter de ese día. Los precios son dólares por millón de tokens.

### Los que mejor anduvieron: rápidos, baratos y pusieron las dos cosas

| Modelo | my curse | grindcore | Costo | Precio (entrada / salida) |
|---|---|---|---|---|
| `openai/gpt-5.4-nano` | 4,0 s ✓ 4v | 4,4 s ✓ 3v | $0,0028 | 0,20 / 1,25 |
| `openai/gpt-6-luna` | 6,3 s ✓ 4v | 5,0 s ✓ 3v | $0,0015 | 0,10 / 0,50 |
| `openai/gpt-5.6-luna` | 5,2 s ✓ 3v | 9,0 s ✓ 3v | $0,0027 | 0,20 / 1,20 |
| `openai/gpt-chat-latest` | 3,2 s ✓ 3v | 4,8 s ✓ 3v | $0,0611 | 5 / 30 |
| `openai/gpt-5.4` | 5,6 s ✓ 3v | 6,7 s ✓ 3v | $0,0280 | 2,50 / 15 |
| `openai/gpt-5.6-terra` | 6,6 s ✓ 4v | 5,4 s ✓ 4v | $0,0325 | 2 / 12 |

### Andan, pero son más lentos o más caros

| Modelo | my curse | grindcore | Costo |
|---|---|---|---|
| `openai/gpt-5.1` | 7,5 s ✓ | 5,8 s ✓ | $0,0213 |
| `openai/gpt-6.1-sol` | 6,6 s ✓ | 7,8 s ✓ | $0,0229 |
| `openai/gpt-6.1-terra` | 4,9 s ✓ | 12,4 s ✓ | $0,0146 |
| `openai/gpt-6-sol` | 4,0 s ✓ | 12,3 s ✓ | $0,0290 |
| `openai/gpt-5.2` | 5,9 s ✓ | 10,6 s ✓ | $0,0308 |
| `openai/gpt-5.5` | 6,2 s ✓ | 13,1 s ✓ | $0,0687 |
| `openai/gpt-5.6-sol` | 5,9 s ✓ | 8,7 s ✓ | $0,0719 |
| `openai/gpt-6-astra` | 6,7 s ✓ | 7,2 s ✓ | $0,1190 |
| `openai/gpt-6.2-astra` | 8,9 s ✓ | 13,0 s ✓ | $0,0912 |
| `openai/gpt-oss-20b` | 14,9 s ✓ 5v | 9,1 s ✓ 5v | $0,0008 |

### Lentos: los que razonan antes de contestar

Ponen bien, pero tardan de 14 a 30 segundos, porque escriben miles de tokens pensando:

| Modelo | my curse | grindcore | Costo |
|---|---|---|---|
| `openai/gpt-5` | 13,8 s ✓ | 19,6 s ✓ | $0,0431 |
| `openai/gpt-5-mini` | 14,9 s ✓ | 24,2 s ✓ | $0,0098 |
| `openai/gpt-5-nano` | 31,0 s ✓ | ⚠ | $0,0027 |
| `openai/gpt-6-luna-pro` | 19,9 s ✓ | 18,3 s ✓ | $0,0058 |
| `openai/gpt-5.6-luna-pro` | 21,3 s ✓ | 14,1 s ✓ | $0,0105 |
| `openai/gpt-5.6-sol-pro` | 18,3 s ✓ | 14,2 s ✓ | $0,2756 |
| `openai/gpt-5.6-terra-pro` | 12,5 s ✓ | ⚠ | $0,0743 |
| `openai/gpt-6-sol-pro` | 16,9 s ✓ | ⚠ | $0,0431 |

### Fallan o no ponen

Estos modelos no pusieron música, contestaron mal o dieron error:

| Modelo | Qué hizo |
|---|---|
| `openai/gpt-4.1-nano` | Con my curse dijo "no encontré esa canción"; el grindcore sí lo puso. |
| `openai/gpt-4.1-mini` | Dijo que no encontraba my curse y que no podía poner el grindcore. |
| `openai/gpt-4.1` | Preguntó cuál de los dos My Curse quería; con el grindcore mezcló a The Rapture. |
| `openai/gpt-4o` | Puso my curse; con el grindcore dijo "no encontré". |
| `openai/gpt-4o-mini` | Puso 9 temas en vez de my curse; con el grindcore dijo "no tengo". |
| `openai/gpt-5.4-mini` | Preguntó "¿te pongo la original?" y no puso el grindcore. |
| `openai/gpt-oss-120b` | Preguntó cuál de los dos My Curse quería; el grindcore lo puso. |
| `openai/gpt-6.2-sol` | Puso my curse; con el grindcore se quedó sin vueltas (8) y no puso nada. |
| `openai/gpt-5.2-chat` | OpenRouter lo lista, pero contestó 404. |

## Por qué parece lento

Ninguno contesta en una sola vuelta: el modelo busca con `sql`, después pone con `play` y después escribe la respuesta. Son entre 3 y 4 vueltas de 1 a 2 segundos cada una.

Varios modelos además pierden una vuelta porque mandan `"6304"` en vez de `"song:6304"`.

Los que razonan suman de 5 a 15 segundos más por vuelta.

Para comparar, `deepseek-flash` hace "my curse" en unos 3 segundos ([modelos-nvidia.md](modelos-nvidia.md)).

## Errores de conexión

Tres pedidos fallaron con "falló el saludo TLS". Fue con 8 modelos a la vez contra OpenRouter. No se volvió a ver yendo de a uno.

## Cómo repetirla

Con `oa_models.txt` (una línea por modelo: `modelo precio_entrada precio_salida`) y la clave en `trash/.env` (`OPEN_ROUTER_KEY`):

```sh
printf 'poneme my curse\n\ndame grindcore!!!\n' > or.txt
while read m pin pout; do
  timeout 300 bicho-cli probar --db bicho.db --key "$OPEN_ROUTER_KEY" --modelo $m or.txt > "ob/$(echo $m | tr / _).txt" 2>&1 &
done < oa_models.txt; wait
```
