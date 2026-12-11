# JND in NAVATA

La **JND** (just noticeable difference) è la più piccola differenza che un ascoltatore sente in un confronto diretto. NAVATA conta in JND ogni differenza fra due risposte all'impulso: 1 JND è il limite dell'udibile. Sotto 1 le due risposte suonano uguali per quel parametro.

Il codice è in `engine/include/navata/Jnd.h` e `engine/src/Jnd.cpp`.

## Valori usati

| Parametro | Bande | JND | Fonte |
|---|---|---|---|
| EDT | 500 Hz–1 kHz | 5 % | ISO 3382-1:2009, appendice A (Seraphim 1958) |
| T (T30, o T20 se la coda è corta) | 500 Hz–1 kHz | 5 % | ISO 3382-1 |
| T bassi | 125–250 Hz | 5 % | estensione di NAVATA (vedi sotto) |
| T alti | 2–4 kHz | 5 % | estensione di NAVATA |
| T 8k | 8 kHz | 5 % | estensione di NAVATA |
| C50 | 500 Hz–1 kHz | 1 dB | ISO 3382-1; Bradley, Reich e Norcross 1999 (1,1 dB per la voce) |
| C80 | 500 Hz–1 kHz | 1 dB | ISO 3382-1 |
| D50 | 500 Hz–1 kHz | 0,05 (5 punti %) | ISO 3382-1 |
| Ts | 500 Hz–1 kHz | il maggiore fra 10 ms e l'8,5 % di Ts | ISO 3382-1; Martellotta 2010 (spazi grandi e riverberanti) |
| DRR | banda larga | 2 dB fra 0 e +10 dB, 6 dB a −10 e +20 dB, lineare in mezzo | Larsen, Iyer, Lansing e Feng 2008 |

- **Numeri unici.** Come chiede la ISO 3382-1, ogni valore è la media delle bande d'ottava di 500 Hz e 1 kHz.
- **Confronto.** La JND si prende attorno alla media dei due valori confrontati.
- **DRR.** È l'energia entro ±2,5 ms dal picco del suono diretto contro tutto il resto. Si calcola sulla IR pulita, con la coda ricostruita, così il rumore di fondo non entra nel riverbero.

## Cosa dicono le ricerche, e perché NAVATA è prudente

- **Tempo di riverbero.**
  - Il 5 % della norma viene da un solo studio del 1958.
  - Gli studi successivi trovano soglie più larghe:
    - Blevins e colleghi: 24,5 % con rumore in banda attorno a 1 kHz;
    - Meng, Zhao e He 2006: dal 21 al 39 % con la musica;
    - Niaounakis e Davies 2002: circa 0,06 s con tempi di riverbero brevi.
  - NAVATA tiene il 5 %. Così "sotto 1 JND" vuol dire davvero "uguale", e una differenza segnalata può anche non sentirsi con la musica.
- **EDT.** Per l'EDT, del Solar Dorrego e Vigeant (2022) hanno misurato la JND nelle sale da concerto, anche banda per banda. Non sono riuscito a leggere il valore, quindi NAVATA resta al 5 % della norma.
- **C80.**
  - Martellotta (2010) trova che la JND quasi non dipende dal tempo di riverbero.
  - Altri studi la trovano più larga di 1 dB, fino a circa 3 dB.
  - NAVATA usa 1 dB.
- **Ts.** Negli spazi grandi Martellotta (2010) trova una JND che cresce con Ts, circa l'8,5 % del valore. Per una chiesa con Ts di 300 ms sono 25,5 ms, invece dei 10 ms della norma.
- **DRR.**
  - La sensibilità è massima attorno alla distanza critica (DRR 0 dB): 2–3 dB.
  - Lontano da lì scende a 6–8 dB.
  - NAVATA usa l'estremo basso, cioè 2 e 6 dB.
- **T fuori da 500 Hz–1 kHz.**
  - La norma dà la JND solo per la media delle bande centrali, e non ci sono dati per le altre bande.
  - NAVATA usa lo stesso 5 % per 125–250 Hz, 2–4 kHz e 8 kHz, perché il colore di una coda sta lì.
  - Senza la banda di 8 kHz due MACHINES (MUNICH 82 e WALTHAM 86 su Chamber) risultavano "uguali" a 0,86 JND, mentre a 8 kHz differiscono del 32 %.
- **Lettura per le persone.** I tre gruppi dell'app sono un raggruppamento di NAVATA, non della norma:
  - sotto 1: uguali;
  - da 1 a 2: al limite, si sente in A/B;
  - oltre 2: si sente.
- **Parametri non coperti.** G, LF, LFC e IACC non si misurano con un solo microfono omni senza calibrazione, quindi non ci sono.

## Dove si usa

- **MEASURE A SPACE (app di misura).**
  - Dopo ogni misura salvata, l'app confronta la posizione con le altre dello stesso luogo, cioè le cartelle sorelle con `report.json`. Ogni cella è la differenza in JND, colorata secondo i tre gruppi.
  - Le ripetizioni tenute si confrontano fra loro (controllo `reps-jnd`). Se differiscono di più di 1 JND, la misura è cambiata mentre la si faceva (aria, temperatura, un rumore) e il verdetto scende a "buona".
  - `report.json` contiene per ogni coppia:
    - `single`: i numeri unici;
    - `jnd`: la JND attorno a ogni valore;
    - `repJnd` e `repJndParam`: la differenza più grande fra le ripetizioni e il parametro che la dà;
    - `drr`.
- **Riga di comando.** `navata compare A.wav B.wav` confronta due risposte canale per canale.
- **Prove (`make test`).**
  - Il T calcolato delle stanze della libreria sta entro 1 JND da quello previsto da Eyring. Il peggiore è opera-house, a 0,63 JND.
  - Le 561 coppie della libreria differiscono tutte di almeno 1 JND. Le più vicine sono tiled-bathroom e wooden-theatre, a 2,14 JND.
  - Le 55 coppie di MACHINES si distinguono tutte di almeno 1 JND su almeno un tipo (stesso Decay). La più debole è FERRY 86 / ASHLAND 07, a 2,93 JND su Plate.
  - Un solo caso è vicino su un tipo: WALTHAM 86 e ASHLAND 07 su Chamber, a 0,68 JND. Anche le macchine vere a cui sono tarate sono vicine lì. Restano diverse per modulazione e grana delle prime riflessioni, che questi parametri non misurano.
  - Una ripetizione con la coda più lunga del 10 % viene segnalata.
- **Taratura delle MACHINES** (`tools/aucompare/fit-machines.py` e `fit-loop.sh`, strumenti di sviluppo).
  - Le differenze dai riferimenti si stampano in JND.
  - Sotto 1 JND un parametro non viene più corretto.
  - Se l'EDT resta corto con le riflessioni già basse, si alza un poco l'attacco minimo della coda (`build`, 0–0,4).

## Ritaro delle MACHINES con le JND (11/12/2026)

Le MACHINES della 1.0 si erano allontanate dai riferimenti. La misura del 10/12 era vecchia: veniva da prima delle ultime modifiche fatte a mano. Ho fatto undici giri di taratura e una misura finale senza correzioni.

- **Limiti allargati.**
  - Acuti (`hf`): fino a 3,0. Prima erano a 2,2, ma WALTHAM 86 e FERRY 86 avevano 2,4 scritto a mano.
  - Riflessioni (`er`): da 0,2. Prima il minimo era 0,4.
  - Nel motore, il T degli alti può arrivare a 3 volte il T medio (prima 2). Lo si nota solo con Treble molto alto.
- **Distanza dai riferimenti, la più grande per parametro (prima → dopo):**

| Parametro | Prima | Dopo |
|---|---|---|
| Acuti (T 8k / T 1k) | 4,2 JND (ASHLAND 07) | 1,2 JND (LAHR 76) |
| Bassi (T 125 / T 1k) | 2,9 JND (BURNLEY 82) | 1,0 JND (FERRY 86) |
| EDT / T30 | 5,0 JND (WALTHAM 86) | 2,5 JND (ASHLAND 07) |

- **Cosa resta.** L'EDT di ASHLAND 07, WALTHAM 86 e LAHR 76 è ancora a 2–2,5 JND. Riflessioni e attacco non bastano: dipende dalla scala dei tempi iniziali (`tScale`), che resta scritta a mano.
- **Quanto è cambiato il suono** (stessa MACHINE prima e dopo, Decay 2,3 s; `navata compare`):
  - WALTHAM 86 Hall: 5,9 JND;
  - ASHLAND 07 Hall: 5,1 JND;
  - LAHR 76 Hall: 2,7 JND;
  - TOKYO 81 Hall: 2,2 JND;
  - FERRY 86 Plate: 1,3 JND.
- **Copie.**
  - Il profilo di prima è in `build/vsc/prima-jnd/`.
  - I giri sono in `build/vsc/fit-jnd*.log`.
  - La misura finale è in `build/vsc/finale-jnd.txt`.
  - Gli ascolti prima/dopo sono in `build/ascolti-jnd/`.

## Fonti

- ISO 3382-1:2009, *Acoustics. Measurement of room acoustic parameters. Part 1: Performance spaces*, appendice A. La tabella è riportata anche in [ODEON, ISRA 2013](https://www.odeon.dk/pdf/ISRA2013_Paper_The%20ISO%203382%20parameters_Can%20we%20simulate%20them_Can%20we%20measure%20them_24July2013.pdf).
- F. Martellotta, *The just noticeable difference of center time and clarity index in large reverberant spaces*, JASA 128 (2), 2010. Vedi [PubMed 20707435](https://pubmed.ncbi.nlm.nih.gov/20707435).
- J. S. Bradley, R. Reich, S. G. Norcross, *A just noticeable difference in C50 for speech*, Applied Acoustics 58, 1999. Vedi [ScienceDirect](https://www.sciencedirect.com/science/article/abs/pii/S0003682X98000759).
- E. Larsen, N. Iyer, C. R. Lansing, A. S. Feng, *On the minimum audible difference in direct-to-reverberant energy ratio*, JASA 124 (1), 2008. Vedi [PubMed 18646989](https://pubmed.ncbi.nlm.nih.gov/18646989/).
- M. G. Blevins et al., *Quantifying the just noticeable difference of reverberation time with band-limited noise centered around 1000 Hz*. Vedi [ResearchGate](https://www.researchgate.net/publication/281649573).
- Meng, Zhao, He, *The just noticeable difference of noise length and reverberation perception*, ISCIT 2006. Vedi [ResearchGate](https://www.researchgate.net/publication/224692267).
- F. del Solar Dorrego, M. C. Vigeant, *A study of the just noticeable difference of early decay time for symphonic halls*, JASA 151 (1), 2022. Vedi [AIP](https://pubs.aip.org/asa/jasa/article-abstract/151/1/80/2838316/).
