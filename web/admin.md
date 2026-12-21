# Panel de administración del bicho web

Lo sirve el mismo `bicho-web`, en `/admin`. La contraseña va en la configuración del server (flag o variable de
entorno), nunca en el código. Es una sola página con cuatro partes. La pinta es la misma de la web (oscura con
amarillo) mientras no haya un mockup del panel.

## 1. Los números del día

```
Hoy: 143 pedidos · 131 ok · 12 fallaron · 9.4k visitantes · USD 3.20 gastados · tope USD 10
Mediana 48 s · el más lento 112 s · modelo deepseek-chat
```

Al lado va un gráfico de los últimos 30 días, con pedidos y gasto por día.

## 2. Los pedidos

Del más nuevo al más viejo:

```
16:42  "cumbia chilena"                ok    24 temas  50 s  USD 0.03   👍 👎
16:40  "grindcore argentino 2000s"     FAIL  too many steps  110 s
```

Filtros: todos, solo fallas, solo marcados con 👍, solo marcados con 👎.

## 3. Un pedido por dentro

Al hacer clic en un pedido se ve:

- lo que pidió el visitante, lo que contestó el bicho y la lista, con links a YouTube;
- cada paso del modelo: la consulta que hizo y qué le devolvió la base;
- las vueltas, el tiempo, los tokens y el costo;
- los botones 👍 / 👎. Los 👎 se agregan solos al set de pruebas fijo (`web/eval.txt`).

## 4. Controles

Se cambian sin reiniciar el server:

- el modelo (DeepSeek, u otro por OpenRouter);
- el límite de pedidos por IP por día;
- el tope de gasto por día;
- "apagar la web": la página muestra "volvemos en un rato" y `/api/ask` no llama al LLM.

## Lo que el log tiene que guardar además de lo de hoy

- **El costo de cada pedido.** Se calcula con los tokens y el precio del modelo.
- **El modelo que contestó.**
- **Un hash del visitante que cambia cada día** (IP + fecha + un secreto del server). Alcanza para contar gente
  distinta por día, sin guardar IPs ni poder seguir a nadie de un día al otro.
- **La marca 👍 / 👎** y cuándo se puso.

## Lo nuestro: `web-state.db` y el indexador de videos

`web.db` se rearma cada mes con los volcados nuevos de Discogs y se pisa entera. Lo que juntamos nosotros va en
otra base, `web-state.db`, que no se pisa nunca:

- **Videos verificados:** el id, si funciona, si lo borraron o es privado, y cuándo se chequeó.
- **Las marcas 👍 / 👎**, de cada lista y de cada tema.
- **Videos que no están en Discogs:** si un tema no tiene link, o el que hay está muerto, el que encontremos.

El indexador chequea los videos de dos formas:

1. **Los que salen en listas:** cada video que el bicho pone en una lista se chequea en ese momento o al rato.
   Es poco volumen y cubre lo que la gente ve.
2. **Un barrido de fondo:** la API oficial de YouTube (`videos.list`) chequea 50 videos por llamada; con la cuota
   gratis son unos 500 mil por día, así que los ~6 millones de la base se revisan en unas dos semanas. Hace falta una
   clave de la API de YouTube (Google Cloud, gratis).

Las condiciones de la API de YouTube piden no guardar sus datos más de 30 días sin volver a consultarlos: cada
video se rechequea antes de los 30 días (conviene igual, porque los videos se mueren).

El bicho prefiere los videos verificados y nunca pone uno que se sabe muerto. En el panel: cuántos videos hay
verificados, cuántos muertos, y cuánto falta del barrido.

## Después, cuando se cobre

- Usuarios y los créditos de cada uno.
- Pagos y devoluciones (lo que mande Paddle o Lemon Squeezy).
- Bloquear a un visitante que abusa.
