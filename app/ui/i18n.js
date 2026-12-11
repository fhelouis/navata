// FCP NAVATA · lingua (italiano e inglese) e testi della guida alla ripresa.
// Nomi di processi e comandi in inglese (sweep, gain, preroll, true stereo...), spiegazioni nella lingua scelta.
'use strict';
const LANG = { cur: (navigator.language || 'it').toLowerCase().startsWith('it') ? 'it' : 'en' };
const L = (it, en) => (LANG.cur === 'it' ? it : en);

const GUIDE = {
  place: {
    it: `<h4>Una posizione = una misura</h4>
<p>Ogni misura finisce in una cartella con l'IR, la registrazione originale e il rapporto. Scegli un nome chiaro, per esempio <i>Navata · cassa all'altare · microfoni a metà</i>.</p>
<p>Scrivi dove stanno cassa e microfoni e a che distanza: tra un mese non lo ricorderai. Fai una foto col telefono e mettila nella stessa cartella.</p>`,
    en: `<h4>One position = one measurement</h4>
<p>Each measurement is saved in a folder with the IR, the original recording and the report. Choose a clear name, e.g. <i>Nave · speaker at the altar · mics half way</i>.</p>
<p>Write down where the speaker and the microphones are and how far apart: in a month you will not remember. Take a photo with your phone and put it in the same folder.</p>`
  },
  connect: {
    it: `<h4>La stessa scheda per suonare e registrare</h4>
<p>Così riproduzione e registrazione hanno lo stesso orologio e l'IR viene perfetta. Con apparecchi diversi usa la sezione <b>Importa</b>.</p>
<h4>Cassa</h4>
<p>Un monitor da studio va bene: la sua distorsione viene separata dall'IR. Mettilo dove nascerebbe il suono vero (altare, coro, punto in cui suonerete), a circa 1,5 m da terra. Per il <b>true stereo</b> usa due casse (sinistra e destra): NAVATA le suona una alla volta.</p>
<p><b>Monitor con correzione della stanza:</b> se i monitor hanno una correzione della stanza (DSP integrato o software), spegnila durante la misura e usa la risposta piatta: è tarata per il tuo studio e colorerebbe lo sweep. Se porti anche un subwoofer, lascialo collegato come sempre e non cambiarne le impostazioni fra una posizione e l'altra.</p>
<h4>Microfoni</h4>
<p>Microfoni di misura omni: uno solo dà un'IR mono, due distanziati (AB) un'IR stereo; in uno spazio grande 50 cm–1 m fra le capsule. Vanno bene anche una coppia di omni da studio o una coppia ORTF, ad almeno 3 m dalla cassa: più lontano, più riverbero. Spegni low-cut, pad inutili ed effetti della scheda. Per quad, ottofonia o ambisonics aggiungi i microfoni con <b>+ microfono</b>.</p>
<p>48 kHz va benissimo; 96 kHz solo se lavorerete a 96.</p>`,
    en: `<h4>One audio interface to play and record</h4>
<p>Playback and recording then share the same clock and the IR is perfect. With separate devices use the <b>Import</b> section.</p>
<h4>Speaker</h4>
<p>A studio monitor is fine: its distortion is separated from the IR. Place it where the real sound would come from (altar, choir, where you will play), about 1.5 m high. For <b>true stereo</b> use two speakers (left and right): NAVATA plays them one at a time.</p>
<p><b>Monitors with room correction:</b> if your monitors have room correction (built-in DSP or software), turn it off while measuring and use the flat response: it is tuned for your studio and would colour the sweep. If you also bring a subwoofer, keep it connected as usual and do not change its settings between positions.</p>
<h4>Microphones</h4>
<p>Omni measurement microphones: one gives a mono IR, two spaced (AB) a stereo IR; in a large space 50 cm–1 m between the capsules. A pair of studio omnis or an ORTF pair also works, at least 3 m from the speaker: farther means more reverb. Turn off low-cut, unneeded pads and interface effects. For quad, octophony or ambisonics add microphones with <b>+ microphone</b>.</p>
<p>48 kHz is fine; 96 kHz only if you will work at 96.</p>`
  },
  level: {
    it: `<h4>Livelli in 4 passi</h4>
<ol><li>Fai partire il <b>pink noise</b> a volume basso.</li>
<li>Alza il volume della cassa finché è forte ma pulito: niente vibrazioni, niente distorsione.</li>
<li>Regola il <b>gain</b> dei microfoni: i picchi devono stare nella zona verde (da −24 a −12 dBFS). Lo sweep suona circa 6 dB più forte del pink noise.</li>
<li>Ferma il rumore e guarda il silenzio: il rumore di fondo deve essere il più basso possibile. Spegni riscaldamento e ventole, telefoni in modalità aereo.</li></ol>
<p class="warn">Proteggi le orecchie: durante sweep e rumore non tenere le cuffie vicino alla cassa.</p>`,
    en: `<h4>Levels in 4 steps</h4>
<ol><li>Start the <b>pink noise</b> at a low level.</li>
<li>Raise the speaker volume until it is loud but clean: no rattles, no distortion.</li>
<li>Set the microphone <b>gain</b>: peaks must stay in the green zone (−24 to −12 dBFS). The sweep plays about 6 dB louder than the pink noise.</li>
<li>Stop the noise and look at the silence: background noise must be as low as possible. Turn off heating and fans, phones in airplane mode.</li></ol>
<p class="warn">Protect your ears: keep headphones away from the speaker during sweeps and noise.</p>`
  },
  test: {
    it: `<h4>A cosa serve la prova</h4>
<p>Una misura breve (sweep di 5 s, una ripetizione) per sapere quanto suona lo spazio. NAVATA calcola il riverbero e propone sweep, silenzio dopo lo sweep e ripetizioni giusti per la misura vera.</p>
<p>Se la prova dice <b>da rifare</b>, leggi i motivi: di solito è il livello (troppo basso o in clip).</p>`,
    en: `<h4>What the test is for</h4>
<p>A short measurement (5 s sweep, one repetition) to learn how long the space rings. NAVATA computes the reverb time and suggests the right sweep, silence after the sweep and repetitions for the real measurement.</p>
<p>If the test says <b>redo</b>, read the reasons: usually it is the level (too low or clipping).</p>`
  },
  measure: {
    it: `<h4>Silenzio totale</h4>
<p>Nessuno parla o cammina, porte chiuse, tu lontano dai microfoni. Dopo ogni sweep NAVATA registra la coda nel silenzio: non interromperla.</p>
<p>Con 3 o più ripetizioni NAVATA scarta da sola quella disturbata (un passo, una porta) e fa la media delle altre: ogni raddoppio delle ripetizioni migliora il rapporto segnale/rumore di 3 dB.</p>
<h4>Alla fine</h4>
<p>Guarda il verdetto. <b>Ottima</b> e <b>buona</b>: passa alla posizione dopo. <b>Utilizzabile</b>: l'IR va bene per il riverbero, i parametri sono meno precisi. <b>Da rifare</b>: leggi cosa correggere.</p>`,
    en: `<h4>Total silence</h4>
<p>Nobody talks or walks, doors closed, you away from the microphones. After each sweep NAVATA records the decay in silence: do not interrupt it.</p>
<p>With 3 or more repetitions NAVATA drops the disturbed one by itself (a step, a door) and averages the others: each doubling of the repetitions improves the signal-to-noise ratio by 3 dB.</p>
<h4>At the end</h4>
<p>Check the verdict. <b>Excellent</b> and <b>good</b>: move to the next position. <b>Usable</b>: the IR is fine for reverb, the parameters are less precise. <b>Redo</b>: read what to fix.</p>`
  },
  import: {
    it: `<h4>Con un altro lettore e un registratore</h4>
<p>Esporta lo sweep, suonalo da un altro lettore (telefono, chiavetta) e registra con un registratore portatile a 48 kHz, 24 bit, senza limiter né AGC. Fai almeno 2 ripetizioni: NAVATA trova gli sweep e corregge la differenza di velocità fra i due apparecchi.</p>
<p>Importa la registrazione con <b>gli stessi parametri</b> usati per lo sweep.</p>
<h4>Senza cassa</h4>
<p>Palloncini grandi scoppiati con uno spillo, o un ciak di legno: qualità minore (pochi bassi), ma per la coda va bene. Fai più colpi a qualche secondo di distanza: NAVATA tiene il migliore.</p>`,
    en: `<h4>With another player and a recorder</h4>
<p>Export the sweep, play it from another device (phone, USB stick) and record with a portable recorder at 48 kHz, 24 bit, no limiter or AGC. Use at least 2 repetitions: NAVATA finds the sweeps and corrects the speed difference between the two devices.</p>
<p>Import the recording with <b>the same settings</b> used for the sweep.</p>
<h4>Without a speaker</h4>
<p>Large balloons popped with a pin, or a wooden clapper: lower quality (little bass), but fine for the decay. Make several hits a few seconds apart: NAVATA keeps the best one.</p>`
  },
  guide: {
    it: `<h4>Il metodo</h4><p>NAVATA usa lo <b>sweep esponenziale</b> di Angelo Farina (Università di Parma, AES 2000): un seno che sale da 20 Hz a 22 kHz. Deconvolvendo la registrazione si ottiene la risposta all'impulso della stanza, mentre la distorsione della cassa finisce prima dell'impulso e viene tolta.</p>`,
    en: `<h4>The method</h4><p>NAVATA uses the <b>exponential sine sweep</b> by Angelo Farina (University of Parma, AES 2000): a sine rising from 20 Hz to 22 kHz. Deconvolving the recording gives the room impulse response, while the speaker distortion ends up before the impulse and is removed.</p>`
  }
};

// Guida completa (sezione Guida)
const FULL_GUIDE = {
  it: `<h2>Guida alla ripresa delle stanze</h2>
<h3>Cosa portare</h3>
<ul><li>Computer con NAVATA e una scheda audio con almeno 2 ingressi microfonici (phantom +48V) e 1–2 uscite.</li>
<li>Uno o due monitor attivi (con l'eventuale correzione della stanza spenta), con aste o supporti per alzarli da terra.</li>
<li>Microfoni: una coppia di omni o cardioidi uguali, aste, barra stereo. Per il multicanale: 4–8 microfoni o un microfono ambisonico.</li>
<li>Cavi XLR lunghi (10–20 m), prolunghe e ciabatte, cuffie chiuse, metro, nastro per segnare le posizioni.</li>
<li>Piano B: palloncini grandi e uno spillo, oppure un ciak di legno.</li></ul>
<h3>Dove misurare</h3>
<ul><li>La cassa dove nascerebbe il suono: altare, coro, centro della navata.</li>
<li>Per ogni spazio 3–5 posizioni dei microfoni: vicino (2–4 m, più presenza), medio, lontano (più riverbero). Ogni posizione diventa un riverbero diverso.</li>
<li>Microfoni a 1,5–2 m d'altezza (o più in alto per un suono più "da sala"), lontani almeno 1 m da pareti e colonne.</li>
<li>Non spostare niente durante una misura. Fra una posizione e l'altra segna tutto e fai una foto.</li></ul>
<h3>Impostazioni</h3>
<ul><li>Fai sempre prima la <b>misura di prova</b>: NAVATA propone i valori.</li>
<li>Spazi grandi (chiese, abbazie): sweep 15–30 s, silenzio dopo lo sweep pari a 1,5 volte il riverbero più 1 s, 3–4 ripetizioni.</li>
<li>Stanze piccole: sweep 10 s, silenzio 3–4 s, 3 ripetizioni.</li></ul>
<h3>Silenzio e freddo</h3>
<ul><li>Misura quando l'edificio è vuoto: presto la mattina o la sera. Un cartello sulla porta aiuta.</li>
<li>Con il freddo lascia acclimatare microfoni e casse per 20 minuti prima di misurare (niente condensa). Annota la temperatura nelle note: il riverbero cambia un poco con la temperatura e l'umidità.</li></ul>
<h3>Formati</h3>
<ul><li><b>Stereo</b>: una cassa, due microfoni.</li>
<li><b>True stereo</b>: due casse (sinistra e destra) suonate a turno, due microfoni. È il riverbero stereo più realistico.</li>
<li><b>Quad, ottofonia, surround</b>: 4, 8 o più microfoni nella stessa posizione, rivolti nelle direzioni degli altoparlanti.</li>
<li><b>Ambisonics</b>: microfono ambisonico (A-format, 4 capsule o più). NAVATA salva le capsule così come sono.</li></ul>
<h3>Dopo la misura</h3>
<p>In ogni cartella trovi <b>ir.wav</b> (la risposta pulita, con la coda che continua a scendere sotto il rumore), <b>ir-grezza.wav</b>, <b>registrazione.wav</b> e <b>report.json</b>. Tieni sempre anche la registrazione: con le versioni future di NAVATA si potrà rielaborare.</p>
<p class="dim">Metodo dello sweep esponenziale: A. Farina, "Simultaneous measurement of impulse response and distortion with a swept-sine technique", 108th AES Convention, Parigi 2000. Parametri secondo la ISO 3382-1 (T20, T30, EDT, C50, C80, D50, Ts), fine della coda col metodo di Lundeby.</p>`,
  en: `<h2>Guide to recording rooms</h2>
<h3>What to bring</h3>
<ul><li>A computer with NAVATA and an audio interface with at least 2 mic inputs (+48V phantom) and 1–2 outputs.</li>
<li>One or two active monitors (with any room correction turned off), with stands to raise them off the floor.</li>
<li>Microphones: a matched pair of omnis or cardioids, stands, stereo bar. For multichannel: 4–8 microphones or an ambisonic microphone.</li>
<li>Long XLR cables (10–20 m), extension cords, closed headphones, a tape measure, tape to mark positions.</li>
<li>Plan B: large balloons and a pin, or a wooden clapper.</li></ul>
<h3>Where to measure</h3>
<ul><li>The speaker where the sound would come from: altar, choir, centre of the nave.</li>
<li>For each space 3–5 microphone positions: close (2–4 m, more presence), middle, far (more reverb). Each position becomes a different reverb.</li>
<li>Microphones 1.5–2 m high (or higher for a more "hall" sound), at least 1 m away from walls and columns.</li>
<li>Do not move anything during a measurement. Between positions write everything down and take a photo.</li></ul>
<h3>Settings</h3>
<ul><li>Always run the <b>test measurement</b> first: NAVATA suggests the values.</li>
<li>Large spaces (churches, abbeys): 15–30 s sweep, silence after the sweep 1.5 times the reverb time plus 1 s, 3–4 repetitions.</li>
<li>Small rooms: 10 s sweep, 3–4 s silence, 3 repetitions.</li></ul>
<h3>Silence and cold</h3>
<ul><li>Measure when the building is empty: early morning or evening. A sign on the door helps.</li>
<li>In the cold let microphones and speakers acclimatise for 20 minutes (no condensation). Write the temperature in the notes: reverb changes a little with temperature and humidity.</li></ul>
<h3>Formats</h3>
<ul><li><b>Stereo</b>: one speaker, two microphones.</li>
<li><b>True stereo</b>: two speakers (left and right) played in turn, two microphones. The most realistic stereo reverb.</li>
<li><b>Quad, octophony, surround</b>: 4, 8 or more microphones at the same position, facing the speaker directions.</li>
<li><b>Ambisonics</b>: ambisonic microphone (A-format, 4 capsules or more). NAVATA saves the capsules as they are.</li></ul>
<h3>After the measurement</h3>
<p>Each folder contains <b>ir.wav</b> (the clean response, with the decay continuing below the noise), <b>ir-grezza.wav</b> (raw), <b>registrazione.wav</b> (recording) and <b>report.json</b>. Always keep the recording: future versions of NAVATA can process it again.</p>
<p class="dim">Exponential sine sweep: A. Farina, "Simultaneous measurement of impulse response and distortion with a swept-sine technique", 108th AES Convention, Paris 2000. Parameters per ISO 3382-1 (T20, T30, EDT, C50, C80, D50, Ts), end of the decay by Lundeby's method.</p>`
};
