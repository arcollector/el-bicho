<script>
  // 👍 / 👎 de la tabla: apretar el que ya está lo saca.
  let { rating = 0, onrate } = $props();
  const on = 'bg-dark-primary-container border-dark-primary text-dark-primary';
  const onBad = 'bg-dark-error-container border-dark-error text-dark-on-error-container';
  const off = 'bg-dark-surface-container-high border-dark-outline-variant text-dark-on-surface-variant';
</script>

<div class="inline-flex items-center gap-1.5">
  <button type="button" aria-label="Thumbs up" aria-pressed={rating === 1} onclick={() => onrate(1)}
    class="px-2 py-1 rounded border font-mono text-mono-sm cursor-pointer {rating === 1 ? on : off}">👍</button>
  <button type="button" aria-label="Thumbs down" aria-pressed={rating === -1} onclick={() => onrate(-1)}
    class="px-2 py-1 rounded border font-mono text-mono-sm cursor-pointer {rating === -1 ? onBad : off}">👎</button>
</div>
