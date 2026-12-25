# FCP NAVATA

FCP NAVATA, the convolution and algorithmic reverb by Feliciano Chiriaco Plugins (AU / VST3, Mac; Windows and Linux VST3 Beta) with an app to measure real spaces (exponential sine sweep): 34 rooms, nine types, eleven MACHINES, HYBRID, tape ECHO and SPECTRAL, zero latency, up to 7.1.4 and 3rd-order Ambisonics. C++ engine, web interface, Electron app.

Part of **Feliciano Chiriaco Plugins (FCP)** · https://felicianochiriaco.it/software-navata.html · all FCP software: **FCP Factory** (https://felicianochiriaco.it/software-factory.html).

## License
GNU AGPL-3.0-only (see `LICENSE.txt`), with the additional terms of AGPL §7 (see `NOTICE.txt`): visible attribution to Feliciano Chiriaco; the names and logos FCP and FCP NAVATA are not licensed as trademarks.

## Notes
- This repository contains the source code only, published without the private development history.
- Private services (license server, download storage, tester lists) are not included; release scripts that use them are omitted.
- Third-party SDKs (Steinberg VST3 SDK, WebView2 and the others listed below) are not included: download them as described in the project notes.
- The project notes below are in Italian.

---


**Feliciano Chiriaco Plugins** · misura delle stanze e riverbero a convoluzione. Licenza AGPL-3.0-only (`LICENSE.txt`).

Stato (10/12/2026): **parte MISURA**, cioè motore, servizio audio, riga di comando e app guidata. Il convolutore (plugin
AU/VST3 e standalone), i riverberi algoritmici e il rendering multicanale (quad, ottofonia, surround, ambisonics, WFS)
vengono dopo. Obiettivo immediato: misurare l'abbazia di San Marco in Lamis a inizio gennaio 2027.

## Metodo

- **Sweep esponenziale sincronizzato** (A. Farina, AES 2000; sincronizzazione di Novák): da `f1` a `f2` (al massimo il
  46% della frequenza di campionamento), dissolvenze di 1/6 d'ottava all'inizio e 1/12 alla fine.
- **Segnale di prova**: `preroll` di silenzio (rumore di fondo), poi per ogni cassa `reps` sweep seguiti da `gap` di
  silenzio. Le casse suonano a turno: il risultato è la matrice casse × microfoni (true stereo, MIMO).
- **Deconvoluzione** con filtro inverso regolarizzato (forte fuori banda). Le armoniche della cassa finiscono a tempi
  negativi (`L ln k`): se ne misura il livello (H2, H3) e vengono escluse dall'IR.
- **Ripetizioni**: mediana campione per campione; con 3 o più ripetizioni quelle che si scostano di oltre 6 dB dalla
  mediana sono scartate (passi, porte). Poi si fa la media delle altre.
- **Analisi ISO 3382-1** in bande d'ottava (31,5 Hz–16 kHz, filtri complementari a fase zero): Lundeby per il punto
  d'incrocio col rumore, Schroeder con compensazione, EDT/T20/T30 (validi con INR ≥ 20/35/45 dB), C50, C80, D50, Ts e
  curvatura (doppia pendenza).
- **Coda ricostruita** (`ir.wav`): in ogni banda il guadagno sqrt(S/(S+N)) fa seguire all'inviluppo la retta di
  Lundeby anche sotto il rumore, poi taglio a −100 dB. `ir-grezza.wav` resta come esce dalla deconvoluzione.
- **Registratore separato** (`analyzeExternal`): trova gli sweep, stima la deriva fra i due orologi (ppm) dalla
  distanza fra le ripetizioni, ricampiona (sinc finestrata) e allinea. **Palloncini/ciak** (`analyzeImpulses`):
  tiene il colpo con l'INR migliore.
- **Controlli** (codici in `report.json`, testi nell'app): clip, livello basso o alto, nessun segnale, rumore di
  fondo, INR, ripetizioni scartate o diverse, distorsione, deriva, sweep mancanti. Verdetto: ottima, buona,
  utilizzabile, da rifare. Consigli per la misura dopo: sweep, silenzio e ripetizioni ricavati dal riverbero più lungo
  e dall'INR.

- **JND** (`engine/src/Jnd.cpp`, dettagli e fonti in `docs/JND.md`): ogni differenza fra due risposte si conta nella
  più piccola differenza udibile (ISO 3382-1: T ed EDT 5 %, C50/C80 1 dB, D50 0,05; Ts 10 ms o l'8,5 % negli spazi grandi;
  DRR 2-6 dB). Nel report: numeri unici e JND per coppia, ripetizioni confrontate (`reps-jnd`); nell'app: confronto fra
  le posizioni dello stesso luogo; `navata compare A.wav B.wav`; prove su libreria e MACHINES.

## Cartelle

| Cartella | Cosa c'è |
|---|---|
| `engine/` | `Fft`, `Acoustics` (bande, Lundeby, parametri, coda), `Measure` (sweep, deconvoluzione, controlli, JSON), `Store` (salvataggio, stanza simulata), `Wav` |
| `tools/navata.cpp` | riga di comando |
| `tools/navatad.cpp` | servizio audio dell'app (miniaudio duplex: suona e registra nello stesso callback, qualsiasi numero di canali) |
| `tests/` | prove su una chiesa simulata (`make test`) |
| `app/` | app Electron della misura (passi guidati, guida alla ripresa, email obbligatoria) |
| `third_party/miniaudio` | miniaudio 0.11.21 (pubblico dominio / MIT-0) |

## Comandi

```
make            # build/navata e build/navatad
make test       # 32 prove: sweep, deconvoluzione, T30 per banda entro 5%, armoniche, ripetizione disturbata,
                # coda ricostruita, registratore che deriva di 40 ppm, palloncino, IR pronta, due casse, clip
build/navata sweep OUT.wav --T 20 --gap 10 --reps 3 [--sources 2]
build/navata analyze REC.wav [--external|--same|--impulses|--ir] [stessi parametri dello sweep] --out CARTELLA
build/navata simulate CARTELLA --T 10 --gap 9
```

App (sviluppo, dalla cartella `app`; dal Terminale):

```
../../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron .
NAVATA_SIMULATE=1 ...   # chiesa simulata, senza scheda
NAVATA_SELFTEST=/tmp/nvself NAVATA_USERDATA=/tmp/nvuser FCP_NAVATA_DIR=/tmp/nvshared ...   # prova automatica con screenshot
```

Ogni misura va in `Documenti/FCP NAVATA/Misure/<luogo>/<posizione>/`: `ir.wav`, `ir-grezza.wav` (32 bit float, un
canale per coppia cassa → microfono, ordine cassa per cassa), `registrazione.wav`, `report.json`.

## Plugin (AU / VST3)

Pannello a pagine: **SPACE** (algoritmi o stanze misurate), **EQ** (low shelf, campana, high shelf sul suono che entra nel
riverbero e nell'eco; l'asciutto non si tocca), **ECHO** (eco a nastro: parallelo, dentro o dopo lo spazio; normale,
ping-pong, largo; tempo libero o a note sul tempo della DAW; low/high cut, drive e wow dentro il giro, duck),
**SPECTRAL** (STFT 2048: freeze, ritardo per banda con tilt e spray, feedback, blur, shift in semitoni; prima o dopo lo
spazio; ~43 ms di ritardo solo su questo ramo). `make au vst3`, `make install-plugins` (dal Terminale), auval e il
validator VST3 passano. `build/reverb_test`: 61 prove (EQ, eco, spectral comprese).

**MACHINE** (pagina SPACE, sopra i tipi): 10 caratteri di riverberi digitali storici, sigle città + anno (LAHR 76,
WALTHAM 78, TOKYO 81, BURNLEY 82, FERRY 82, MUNICH 82, WALTHAM 86, FERRY 86, AARHUS 00, ASHLAND 07) più NAVATA. Ogni
macchina cambia decadimento di alti e bassi, ritardo proprio, scala dei tempi iniziali, diffusione, riflessioni,
modulazione, banda e grana. I profili (`engine/src/Machines.inc`) sono tarati su misure dall'esterno con
`tools/aucompare/fit-loop.sh`. Cosa ispira ogni macchina va scritto solo nel manuale, in forma nominativa, con la nota
sui marchi.

Strumenti di confronto (sviluppo, non distribuiti) in `tools/aucompare`: `aurender` suona un AU fuori dalla DAW (anche
in serie, con lo stato del plugin), `revstats` misura le risposte (EDT, T30 per banda, C80, densità, picco
dell'inviluppo). I riverberi di riferimento si rendono solo dal Terminale e i risultati restano in `build/`.
Taratura preset per preset: `fit-presets.py` cerca per ogni risposta di riferimento le manopole di NAVATA più vicine
(`revstats probe`, ricerca a coordinate su T per banda, EDT, C80, attacco, livelli, banda); `make-machine-presets.py`
ne fa il gruppo "Machines" di `ui/presets-data.js` (50 preset, nomi nostri ricavati dalle misure); `ab-pairs.py`
prepara coppie d'ascolto alla cieca (`revstats process`). ATTACK oltre il 30 % sparge l'ingresso della coda su prese
crescenti (fino a ~400 ms) per le hall che crescono piano; il profilo `erLead` anticipa la prima riflessione.

## Prove fatte

- `make test`: 32/32.
- App in simulazione (prova automatica a 1280 e 900 px): prova, misura completa, salvataggio, niente tagli a destra.
- Servizio reale su Core Audio con BlackHole 64ch in loopback: segnale a −12 dBFS esatti, latenza costante 53 ms,
  armoniche a −78 dB.
- **Da fare**: misura vera in una stanza con scheda, cassa e microfoni.

## Compatibilità fra versioni (dalla 1.1.0)

- Gli id dei parametri sono gli indici di `enum RevParam`: i nuovi si aggiungono solo in fondo e il valore predefinito deve dare
  il suono di prima. Nel VST3 i nuovi stanno dopo Bypass, così in REAPER le automazioni salvate per posizione non si spostano.
- `Reverb::setParams` riparte senza dissolvenze solo in ROOMS · IR, Non-Lin e Reverse. Con gli algoritmi e HYBRID cambierebbe la fase del
  Chorus rispetto alla 1.0 e i mix già fatti non si rifarebbero uguali al bit.
- Prima di pubblicare: confronto al bit con la versione precedente, nella DAW, su stati salvati da progetti veri.
- `make test` comprende `tests/ir_test.cpp` (IR Level, canali dei file a 4, IR Parts, Ambi Reflections).

## Pubblicazione (1.0.0, 2026-12-11)

- Server (`VIXER/server/Code.gs`): `navata` in `STANDALONES` e `ECO` (registrazione dell'email, foglio NAVATA),
  donazione da 20 € per diventare supporter di NAVATA (`PROD_MIN`).
- Pacchetti: `.pkg` Apple Silicon e Intel (plugin, app in Applicazioni, FCP Factory), setup per Windows (app in
  Programmi, VST3 in File comuni, README, FCP Factory), `.tar.gz` per Linux (AppImage, VST3, `install.sh`, README,
  FCP Factory). Link di Drive in `installer/drive-links.json`.
- Sito e FCP Factory: `tools/sito-navata.py` e `tools/factory-navata.py` (si possono rilanciare).
- Ripubblicata il 2026-12-11, sempre 1.0.0: JND (misura, app, prove) e MACHINES ritarate sui riferimenti (`docs/JND.md`).
  Pacchetti rifatti con `tools/cross-build.sh` e lo script di rilascio, caricati su Drive con gli stessi link
  (`python3 -I installer/aggiorna-drive.py`, MD5 verificato e scritto in `installer/drive-links.json`).
- Manuale: per ogni macchina "ispirato al suono di …" con anno e marchi dei proprietari solo nella parte legale.

## Convoluzione, HYBRID e libreria NAVATA (2026-12-10)

- **Tre modi** (`engine`): ALGORITHMS, ROOMS · IR, HYBRID. In HYBRID la stanza (convoluzione) e l'algoritmo
  (tipo + macchina) suonano insieme: `route` PARALLEL (stesso ingresso) o SERIAL (la stanza entra nell'algoritmo),
  `blend` a potenza costante (0 stanza, 100 algoritmo; l'algoritmo ha +5 dB per pareggiare l'impulso normalizzato).
  Non-Lin e Reverse dell'algoritmo in HYBRID diventano Hall (la stanza e' gia' la convoluzione).
- **Forma dell'impulso**: `irSize` 50-200 % (stiramento come un nastro), `irReverse`, oltre a IR Decay, Length, Attack,
  Early/Late, Bass/Treble. Pagina **IR** del pannello con questi comandi e "fai i tuoi impulsi": MEASURE A SPACE apre
  l'app NAVATA, LOAD AUDIO usa qualsiasi WAV, IR FOLDER apre Documenti/FCP NAVATA/IR.
- **Libreria NAVATA** (`engine/src/Library.cpp`): 34 risposte calcolate dal plugin (percorso `navata:<id>`), nessun file
  e nessuna misura di altri: 24 stanze a parallelepipedo (sorgenti immagine + coda diffusa per banda con T di Eyring
  dai materiali e dall'aria, due microfoni distanziati con la coerenza del campo diffuso), 6 piastre e molle registrate
  dagli algoritmi di NAVATA, 4 texture. Categorie: Small Rooms, Chambers, Halls, Churches, Large Spaces,
  Plates & Springs, Textures (nomi in inglese e italiano). Il T30 misurato sta entro il 3 % del previsto (prova).

## Notte di prove (2026-12-10/11)

- **Convoluzione multicanale**: gli ingressi che usano la stessa riga di IR si sommano prima di convolvere
  (gruppo = f % G, G = numero di sorgenti se è minore dei canali; Non-Lin/Reverse G = min(canali, 2)). Prima un
  impulso stereo su 16 canali discreti costruiva 256 convoluzioni uguali (fino al 6662 % di un core a 192 kHz).
  L'energia è pesata con `feedsIn(g)`: livello identico a prima, uscita uguale entro -130 dB (`sound_check`).
- **Misura del carico**: tempo CPU del thread meno l'attesa del convolver (`Convolver::waitSeconds()`); conta solo
  per i rig a thread (il plugin costruisce sempre così; senza thread è solo il render offline). Picco rimasto: circa
  97 % di un core a 16 canali, 192 kHz, blocco 128 (il blocco del secondo livello): caso estremo.
- **Banco di prova (`tests/sound_check.cpp`)**: la prova lunga misurava sul thread audio due cose che nel plugin
  fa il thread di lavoro (`NavataCore::work`): la distruzione del convolutore tolto (`collect()`) e quella di un
  convolutore offerto mentre un altro era ancora in arrivo (`offer` rifiutato). Ora `Rig::feed()` offre solo se
  `convolverPending()` è falso, come il plugin, e `collect()` gira fuori dal tempo misurato. Seme 20005 (16 canali
  ambi3, 192 kHz, blocco 64): da 318 blocchi oltre il tempo reale (il più lento 2680 %) a 56 (il più lento 220 %).
  I blocchi lenti rimasti sono il costo vero di quel caso estremo (FFT della sezione SPECTRAL e fasce del
  convolutore che cadono nello stesso blocco da 64).
- **GUI**: HYBRID ovunque (niente IBRIDO), nomi lunghi tagliati con "…" e titolo completo, Esc chiude i menu,
  About chiude i menu aperti, About ed email rimpiccioliti sulle finestre basse, l'elenco scorre fino alla stanza
  caricata, versione di riserva 1.0. Controllo a 700×420, 1066×760, 1600×700 in EN e IT.
- **Manuale**: `docs/manuale/` con manuale e guida rapida in inglese e italiano, immagini da `screenshots.js`
  (Electron), PDF da `genera-pdf.js` (FCP-NAVATA_Manual/_Manuale/_Quick-Guide/_Guida-Rapida.pdf).
- **Validazione**: auval ok, validatore VST3 47/47, `make plugin-test` 20/20.
- **App di misura (2026-12-11)**: `app/package.json` ha la sezione `build` (versione 1.0.0) e `app/scripts/` gli
  script presi da PRECISION (`eb.js`, `adhoc-sign.js`, `brand-png.js`). Dalla cartella `app`:
  `ELECTRON_NO_ASAR=1 ELECTRON_RUN_AS_NODE=1 ../../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron scripts/eb.js --mac dir --universal`
  (prima `make`, che fa `build/navatad` universale). Installata in /Applications: MEASURE A SPACE del plugin la apre.
  Senza app il plugin apre la pagina di NAVATA sul sito, al download (prima un indirizzo che dava 404). Plugin a 1.0.0.
- **Build per Windows e Linux** rifatte con Zig 0.13 (`ZIG=… tools/cross-build.sh`), compreso `navatad`; l'app per
  Windows (NSIS) e Linux (AppImage) si fa con `scripts/eb.js --win nsis --x64` e `--linux AppImage --x64`.
- **Da fare**: prove su Windows e Linux veri (Beta, non provati); misura vera in una stanza con scheda, cassa e microfoni.
