<!-- El fondo del mock: las ondas tipo XMB, las corcheas y el grano. -->
  <!-- Bottom Ambient Gradient -->
  <div aria-hidden="true" class="pointer-events-none fixed inset-x-0 bottom-0 h-80 z-0 bg-gradient-to-t from-dark-primary/10 via-dark-surface-container-low/50 to-transparent"></div>

  <!-- PS3 XMB-Style Silky Sinusoidal Waves -->
  <div id="bg-waves" aria-hidden="true" class="pointer-events-none fixed inset-0 z-0 overflow-hidden">
    <!-- Nunca más angosta que 1,3 veces el alto: en un celular parado se ve el centro de la onda, sin aplastarla. -->
    <svg viewBox="0 0 1440 900" preserveAspectRatio="none" class="absolute top-0 left-1/2 -translate-x-1/2 h-full" style="width: max(100vw, 130vh);">
      <defs>
        <linearGradient id="xmb-ribbon-1" x1="0%" y1="0%" x2="100%" y2="0%">
          <stop offset="0%" stop-color="#FFE600" stop-opacity="0.02"></stop>
          <stop offset="35%" stop-color="#FFE600" stop-opacity="0.14"></stop>
          <stop offset="70%" stop-color="#B29B88" stop-opacity="0.08"></stop>
          <stop offset="100%" stop-color="#FFE600" stop-opacity="0.01"></stop>
        </linearGradient>
        <linearGradient id="xmb-ribbon-2" x1="0%" y1="0%" x2="100%" y2="0%">
          <stop offset="0%" stop-color="#B29B88" stop-opacity="0.01"></stop>
          <stop offset="45%" stop-color="#FFE600" stop-opacity="0.10"></stop>
          <stop offset="85%" stop-color="#FFE600" stop-opacity="0.04"></stop>
          <stop offset="100%" stop-color="#120E0B" stop-opacity="0"></stop>
        </linearGradient>
        <linearGradient id="xmb-stroke" x1="0%" y1="0%" x2="100%" y2="0%">
          <stop offset="0%" stop-color="#FFE600" stop-opacity="0"></stop>
          <stop offset="30%" stop-color="#FFE600" stop-opacity="0.32"></stop>
          <stop offset="65%" stop-color="#F7EFE6" stop-opacity="0.18"></stop>
          <stop offset="100%" stop-color="#FFE600" stop-opacity="0"></stop>
        </linearGradient>
      </defs>

      <!-- Silky Ribbon 1 -->
      <path d="M -80 460 C 260 220, 580 560, 960 320 C 1200 170, 1380 280, 1540 240 L 1540 420 C 1340 490, 1140 320, 880 470 C 540 660, 220 380, -80 560 Z" fill="url(#xmb-ribbon-1)"></path>
      <!-- Silky Ribbon 2 -->
      <path d="M -80 530 C 300 660, 640 260, 1020 420 C 1240 510, 1400 360, 1540 330 L 1540 520 C 1360 560, 1160 660, 920 530 C 580 350, 260 740, -80 620 Z" fill="url(#xmb-ribbon-2)"></path>
      <!-- Crisp XMB Edge Threads -->
      <path d="M -80 460 C 260 220, 580 560, 960 320 C 1200 170, 1380 280, 1540 240" fill="none" stroke="url(#xmb-stroke)" stroke-width="1.5"></path>
      <path d="M -80 530 C 300 660, 640 260, 1020 420 C 1240 510, 1400 360, 1540 330" fill="none" stroke="url(#xmb-stroke)" stroke-width="1" stroke-opacity="0.7"></path>

    </svg>
  </div>

  <!-- Corcheas y semicorcheas sobre las ondas: aparte, para que no se deformen nunca. -->
  <div aria-hidden="true" class="pointer-events-none fixed inset-0 z-0 overflow-hidden">
  <!-- Izquierda: Corchea simple (1 plica + 1 corchete) -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 6.60%; top: 45.00%;">
    <g transform="rotate(-10) scale(1.1)" fill="#FFE600" fill-opacity="0.28">
      <ellipse cx="0" cy="18" rx="6.5" ry="4.5" transform="rotate(-22 0 18)"></ellipse>
      <rect x="4.5" y="-10" width="2.2" height="28" rx="1"></rect>
      <path d="M 6.7 -10 C 15 -5, 16 3, 10 9 C 13 3, 12 -2, 6.7 -4 Z"></path>
    </g>
  </svg>
  <!-- Izquierda: Semicorcheas / medias corcheas (doble barra) -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 12.85%; top: 53.89%;">
    <g transform="rotate(6) scale(1.05)" fill="#F7EFE6" fill-opacity="0.22">
      <ellipse cx="0" cy="22" rx="6" ry="4.2" transform="rotate(-22 0 22)"></ellipse>
      <ellipse cx="20" cy="18" rx="6" ry="4.2" transform="rotate(-22 20 18)"></ellipse>
      <rect x="4.2" y="-6" width="2.2" height="28" rx="1"></rect>
      <rect x="24.2" y="-10" width="2.2" height="28" rx="1"></rect>
      <polygon points="4.2,-6 26.4,-10 26.4,-5.5 4.2,-1.5"></polygon>
      <polygon points="4.2,1 26.4,-3 26.4,1.5 4.2,5.5"></polygon>
    </g>
  </svg>
  <!-- Izquierda abajo: Doble corchea (1 barra) -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 19.10%; top: 39.44%;">
    <g transform="rotate(-6) scale(0.85)" fill="#FFE600" fill-opacity="0.22">
      <ellipse cx="0" cy="20" rx="6" ry="4.2" transform="rotate(-22 0 20)"></ellipse>
      <ellipse cx="18" cy="23" rx="6" ry="4.2" transform="rotate(-22 18 23)"></ellipse>
      <rect x="4.2" y="-8" width="2.2" height="28" rx="1"></rect>
      <rect x="22.2" y="-5" width="2.2" height="28" rx="1"></rect>
      <polygon points="4.2,-8 24.4,-5 24.4,-0.5 4.2,-3.5"></polygon>
    </g>
  </svg>
  <!-- Derecha: Semicorcheas / medias corcheas (doble barra) -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 78.82%; top: 31.11%;">
    <g transform="rotate(-8) scale(1.1)" fill="#FFE600" fill-opacity="0.28">
      <ellipse cx="0" cy="22" rx="6" ry="4.2" transform="rotate(-22 0 22)"></ellipse>
      <ellipse cx="20" cy="17" rx="6" ry="4.2" transform="rotate(-22 20 17)"></ellipse>
      <rect x="4.2" y="-6" width="2.2" height="28" rx="1"></rect>
      <rect x="24.2" y="-11" width="2.2" height="28" rx="1"></rect>
      <polygon points="4.2,-6 26.4,-11 26.4,-6.5 4.2,-1.5"></polygon>
      <polygon points="4.2,1 26.4,-4 26.4,0.5 4.2,5.5"></polygon>
    </g>
  </svg>
  <!-- Derecha: Corchea simple -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 86.46%; top: 47.78%;">
    <g transform="rotate(9) scale(0.95)" fill="#F7EFE6" fill-opacity="0.20">
      <ellipse cx="0" cy="18" rx="6.5" ry="4.5" transform="rotate(-22 0 18)"></ellipse>
      <rect x="4.5" y="-10" width="2.2" height="28" rx="1"></rect>
      <path d="M 6.7 -10 C 15 -5, 16 3, 10 9 C 13 3, 12 -2, 6.7 -4 Z"></path>
    </g>
  </svg>
  <!-- Derecha extremo: Doble corchea -->
  <svg viewBox="-20 -24 60 60" width="60" height="60" class="absolute -ml-[20px] -mt-[24px]" style="left: 92.71%; top: 35.00%;">
    <g transform="rotate(-5) scale(0.9)" fill="#FFE600" fill-opacity="0.22">
      <ellipse cx="0" cy="20" rx="6" ry="4.2" transform="rotate(-22 0 20)"></ellipse>
      <ellipse cx="18" cy="17" rx="6" ry="4.2" transform="rotate(-22 18 17)"></ellipse>
      <rect x="4.2" y="-8" width="2.2" height="28" rx="1"></rect>
      <rect x="22.2" y="-11" width="2.2" height="28" rx="1"></rect>
      <polygon points="4.2,-8 24.4,-11 24.4,-6.5 4.2,-3.5"></polygon>
    </g>
  </svg>
  </div>

  <!-- Grain Overlay over Background & Waves -->
  <div class="grain-overlay pointer-events-none fixed inset-0 z-0" aria-hidden="true"></div>
