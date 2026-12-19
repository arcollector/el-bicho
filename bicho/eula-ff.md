# BiCHO — friends & family

Texto para repartir la beta en r/winamp: un EULA para aceptar en el formulario de Google y los campos del formulario.
No hay link público: el de descarga se lo mandás al que completa el formulario.

---

## EULA — BiCHO (friends & family build)

By downloading or using this build, you agree to the following:

1. **What you get.** A free, time-limited copy of BiCHO to test. It is a pre-release build and will stop working after it expires (about 15 days). It is not the final product and may have bugs.

2. **License.** You get a personal, non-exclusive, non-transferable license to install and use this build on your own machines, only to evaluate it and give feedback. The software stays the property of the developer of BiCHO.

3. **Don't.** Don't share, re-upload or redistribute the build. Don't sell it. Don't reverse-engineer, decompile, patch or try to remove the expiry. Don't use it commercially.

4. **Your LLM key.** BiCHO uses an AI model that you provide (DeepSeek, Google, Ollama, etc.). You are responsible for your own API keys and any cost or terms of those third-party services. The developer of BiCHO is not a party to that.

5. **Privacy.** BiCHO runs on your computer and reads your music library locally. It never uploads your music files, and it sends nothing to the developer. This is what does leave your computer:
   - **The AI model you choose.** It receives your messages and the information from your library needed to answer them or to tag your bands: names of songs, bands, albums and folders, tags, `.nfo` text and the moments you saved. With an online provider, this goes to that provider under your own key. With Ollama on your own computer, it stays there.
   - **Voice.** If you choose Google for speech-to-text, your recordings and the names of some of your bands go to Google. With whisper, they stay on your computer (the model is downloaded once from Hugging Face).
   - **Wikipedia.** BiCHO looks up bands, albums and whatever you ask about there.
   - **Your Navidrome or Subsonic server,** if you set one up.

6. **Feedback.** Any feedback you send may be used to improve BiCHO, with no obligation or payment to you.

7. **No warranty.** The build is provided "as is", with no warranty of any kind. Use it at your own risk. To the maximum extent allowed by law, the developer of BiCHO is not liable for any damage, data loss or cost arising from its use.

8. **Law.** This agreement is governed by the laws of Argentina.

By checking "I agree" you confirm you have read and accept this.

---

## Formulario de Google — campos

1. Nombre o nick (texto corto)
2. Email (para avisar de la versión que se vende)
3. Sistema operativo — Windows XP / Windows 7 / Windows 10-11 / Linux
4. ¿Qué reproductor usás? — Winamp / Audacious / otro
5. ☑ **"I have read and agree to the EULA"** — casilla obligatoria (con el EULA arriba o un link)
6. (opcional) ¿Para qué LLM lo vas a usar? — DeepSeek / Google / Ollama local / no sé

El link de descarga va por mail al que completa, o en la pantalla de "gracias" del formulario.

---

## Post de Reddit (r/winamp)

**Title:** I built a chat-based DJ that controls Winamp — you talk to it, it plays your local files

I grew up with Winamp and I still keep my whole collection as local files, tagged by hand. I wanted something that sits on top of Winamp and lets me ask for music like I'd ask a friend, instead of digging through folders. So I made **BiCHO**.

You type (or talk) to it:

- *"play some grindcore"*
- *"what do I have from Tiësto?"* → *"leave only Suburban Train, Traffic and Flight 643"* → it builds the playlist as you go
- *"where are these guys from?"* while a track is playing
- *"the best of Linkin Park"*

It reads your tags, folder names and `.nfo` files, finds the tracks in your collection, and plays them **in Winamp** (or Audacious on Linux). It answers in a sentence or two. It can build a playlist just by talking to it.

A few honest notes:

- **Runs on Windows XP and up, and Linux.** One `.exe`, no installer. Yes, it really runs on XP.
- **You bring your own LLM.** It works with DeepSeek, Google, NVIDIA, OpenRouter, or fully local with **Ollama** (nothing leaves your machine). It never touches your files without you asking.
- **This is a free "friends & family" build to get feedback.** It stops working in 15 days. I'm planning to sell the real thing cheap later, but right now I just want to know if it's any good or total garbage.
- Solo project, built by one person who still runs Winamp in 2026.

To get it (and agree to the short EULA), fill this: `[LINK AL FORMULARIO]`

Tear it apart. What's annoying, what's missing, what would make you actually use it.
