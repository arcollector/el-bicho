// Loads the YouTube player API once.
let ready = null;

export function loadYouTubeApi() {
  if (!ready)
    ready = new Promise((res) => {
      window.onYouTubeIframeAPIReady = res;
      const s = document.createElement('script');
      s.src = 'https://www.youtube.com/iframe_api';
      document.head.append(s);
    });
  return ready;
}
