# Harry Potter e il Calice di Fuoco Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Il campo della Coppa del Mondo di Quidditch, 3D su tutta la larghezza, HUD in un riquadro 4:3](docs/screenshot.png)

**Harry Potter e il Calice di Fuoco** (EA UK, 2005), il gioco per PC su RenderWare, ora gira su Windows 10 e 11 da
una cartella, alla risoluzione del monitor e su schermi larghi, nelle cinque lingue del DVD europeo (italiano,
francese, tedesco, spagnolo, portoghese).

Il gioco disegna con Direct3D 9. Questo progetto gli dà una sua `d3d9.dll`, accanto a `gof_f.exe`: carica il
Direct3D 9 di Windows e cambia quello che il gioco gli chiede, tiene in un file le impostazioni che il gioco metteva
nel registro e corregge il gioco dove si rompe sui computer di oggi. I file del gioco restano com'erano.

## Giocare

1. Scarica `HarryPotter-GobletOfFire-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `Harry Potter e il Calice di Fuoco\HarryPotterGobletOfFire.exe`, scegli la lingua (testi e voci) e schermo
   intero o finestra, e premi Gioca. "Non chiedere più" avvia subito il gioco le volte successive; tieni premuto
   Maiusc all'avvio per rivedere la scelta.

Non si installa niente: nessuna chiave di registro, niente in AppData o Documenti. Impostazioni, salvataggi e log
restano nella cartella del gioco.

Comandi: le frecce muovono, gli altri tasti sono quelli del gioco (menu Opzioni). I controller XInput (Xbox e
compatibili) funzionano nei menu e in gioco; la schermata del titolo ("Premi un tasto qualsiasi") vuole un tasto
della tastiera, come nell'originale.

## Cosa corregge

- **Risoluzione e schermi larghi.** Il gioco conosceva solo modi a schermo intero 4:3. Il port lo apre in una
  finestra senza bordi alla risoluzione del monitor (o in una finestra di qualsiasi misura): il 3D si allarga ai lati
  (Hor+), e menu e HUD, disegnati per il 4:3, restano in un riquadro 4:3 al centro invece di essere stirati
  (`ui=stretch` per l'aspetto originale). Nessun cambio di risoluzione dello schermo.
- **Crash e blocchi durante i filmati.** Il lettore dei flussi del gioco (filmati e suoni) controlla quanti byte ha
  un flusso e ne prende il puntatore ai dati senza il lock con cui il suo thread di caricamento li scrive. Sui
  computer a un solo core non contava quasi mai; sui processori di oggi il gioco ogni tanto andava in crash o si
  bloccava, soprattutto nei filmati iniziali. Il port fa girare quel lettore dentro il lock.
- **Registro.** Impostazioni, lingua e configurazioni dei controller che il gioco teneva nel registro vanno in
  `registry.ini`, accanto al gioco.
- **Salvataggi.** Il gioco salvava in AppData; ora in `Save\` nella cartella del gioco.
- **Lingua.** La lingua scelta nel launcher è quella del gioco: il menu della lingua che il gioco mostrava a ogni
  avvio non c'è più.
- **Input.** Tastiera, mouse e controller XInput attraverso un DirectInput del port: niente scritto nel registro, e
  il gioco vede un controller Xbox come il pad analogico che conosce.
- **Immagine.** 60 fotogrammi al secondo con vsync, filtro anisotropico (16x), MSAA a scelta.

## Impostazioni

`GoFRevived.ini`, accanto al gioco:

| Chiave | Valori |
| --- | --- |
| `[game] language` | `Italian`, `French`, `German`, `Spanish`, `Portuguese`, `auto` (la lingua di Windows, altrimenti italiano) |
| `[display] mode` | `borderless` (la risoluzione del monitor) o `window` |
| `[display] width`, `height` | la misura interna della finestra (0: 5/6 dello schermo) |
| `[display] vsync` | 1 attivo, 0 no |
| `[display] max_fps` | il limite di fotogrammi (0: nessuno) |
| `[display] anisotropy` | 0, 2, 4, 8, 16 |
| `[display] antialiasing` | 0, 2, 4, 8 |
| `[display] ui` | `4:3` o `stretch` |
| `[launcher] ask` | 0: avvia il gioco senza la scelta |
| `[port] log` | `GoFRevived.log`: 0 spento, 1 avvio e problemi, 2 di più |

## Compilare

Servono Visual Studio 2022 (C++ desktop), Python 3 con Pillow (per i fogli dei test) e 7-Zip. Il gioco viene
dall'immagine del DVD europeo (`cd_images\hpgof_ita.iso`) e da un `gof_f.exe` senza protezione: l'exe del DVD è
avvolto in SecuROM 7, e il port lavora con lo stesso programma senza (time stamp PE `0x00564544`, MD5
`6e1b58dd4a5f7473f7e459d54d73e3a7`, `cd_images\crack\gof_f.exe`).

```
python tools\build.py          :: game\ dal DVD
build.bat                      :: d3d9.dll e il launcher, copiati in game\
powershell -ExecutionPolicy Bypass -File tools\make_dist.ps1   :: dist\HarryPotter-GobletOfFire-Revived.zip
```

Come funziona il gioco e cosa cambia il port, indirizzo per indirizzo: [NOTES.md](NOTES.md) (in inglese).

## Test

`tools\run_test.ps1` avvia il gioco, manda input ai secondi indicati, salva i fotogrammi che mostra, lo chiude e
stampa cosa è successo, con un controllo di registro e AppData. Un test resta in background, così il computer
resta usabile: la finestra del gioco non viene mai attivata e resta dietro le altre, il gioco è muto e l'input
arriva attraverso la tastiera e il pad del port. Il `registry.ini` e i salvataggi del giocatore vengono messi da
parte durante il test. Le variabili d'ambiente sono elencate nel [README in inglese](README.md#testing).

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). Harry Potter e il Calice di Fuoco e i suoi dati
appartengono ai rispettivi titolari dei diritti.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
