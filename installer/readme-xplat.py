#!/usr/bin/env python3
# FCP NAVATA - README (EN) e LEGGIMI (IT) per il setup Windows e l'archivio Linux, come PRECISION/installer/readme-xplat.py (setup dell'app con il plugin).
# Ogni installer contiene README, LEGGIMI e l'installer di FCP Factory (regola dell'ecosistema FCP).
#   python3 -I installer/readme-xplat.py   ->  installer/win/*.txt (a capo di Windows) e installer/linux/*.txt
# Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
import os

HERE = os.path.dirname(os.path.abspath(__file__))

ABOUT_EN = """FCP NAVATA is a reverb with two souls. ROOMS · IR is a convolution reverb with a library of
spaces measured and rebuilt by NAVATA (halls, churches, studios, chambers, plates, springs) and
any impulse response you load or measure yourself. ALGORITHMS is an algorithmic reverb with nine
types and eleven MACHINE characters: NAVATA's own and ten inspired by
classic digital reverbs. HYBRID plays a room and an
algorithm together. EQ, ECHO and SPECTRAL sections, up to 16 channels (7.1.4 and 3rd-order
Ambisonics), A-D memories, factory presets and the NAVATA SCOPE meters.
The NAVATA app measures a real space: it plays a sweep through your speakers, records it with
your microphones and computes the impulse response, ready in the plug-in.
"""
ABOUT_IT = """FCP NAVATA e' un riverbero con due anime. STANZE · IR e' un riverbero a convoluzione con una
libreria di spazi misurati e ricostruiti da NAVATA (sale, chiese, studi, camere, lastre, molle) e
qualsiasi risposta all'impulso che carichi o misuri tu. ALGORITMI e' un riverbero algoritmico con
nove tipi e undici caratteri MACHINE: quello di NAVATA e dieci ispirati ai
riverberi digitali classici. HYBRID suona insieme
una stanza e un algoritmo. Sezioni EQ, ECHO e SPECTRAL, fino a 16 canali (7.1.4 e Ambisonics
di 3° ordine), memorie A-D, preset di fabbrica e i misuratori NAVATA SCOPE.
L'app NAVATA misura uno spazio vero: suona uno sweep nelle casse, lo registra con i tuoi
microfoni e calcola la risposta all'impulso, pronta nel plugin.
"""

INSTALL_EN = {
    'win': """INSTALL
Run the setup and follow the steps. It installs the NAVATA app in C:\\Program Files\\FCP NAVATA
(with a Start menu shortcut) and the VST3 plug-in in C:\\Program Files\\Common Files\\VST3, the
shared folder that every DAW scans (Ableton Live, REAPER, Cubase, Studio One, FL Studio,
Bitwig...). Then rescan the plug-ins. MEASURE A SPACE in the plug-in opens the app.
At the end the setup offers to install FCP Factory too: the free app to download and update all
FCP software, manuals, patches and tutorials. Its installer (FCP-Factory-win-setup.exe) also stays
in C:\\Program Files\\FCP NAVATA, next to this file, so you can install it later.
The setup is not signed (Beta). If Windows says "Windows protected your PC":
click "More info" > "Run anyway".
The plug-in window uses the web component of Windows 10 and 11 (WebView2), already present on
most computers. If the window stays empty, update Windows: the audio works anyway.
To remove NAVATA: Settings > Apps > FCP NAVATA > Uninstall.
""",
    'linux': """INSTALL
Extract this archive (double click, or in a terminal:  tar xzf <archive>.tar.gz ), then in the
extracted folder run:  ./install.sh
It copies the VST3 plug-in in ~/.vst3 (the folder REAPER, Bitwig, Ardour and the other DAWs scan).
Nothing is written outside your home folder. To remove it:  ./install.sh --uninstall
The NAVATA app (measure a space) is the FCP-NAVATA-*.AppImage in this folder: it starts by
itself, no need to install it (right click > Properties > Permissions > "Allow executing as
program", or  chmod +x *.AppImage ). On some distributions libfuse2 is needed
(Ubuntu/Debian: sudo apt install libfuse2).
On Linux the plug-in shows the controls of your DAW (all parameters, automatable); the NAVATA
window comes in a next version. To use a measured space, load its ir.wav as the room.
YOUR EMAIL ON LINUX: the plug-in has no window to type it, so it takes the email you gave to the
NAVATA app (or to FCP Factory or FCP PRECISION). Start the NAVATA app once and enter your email.
Without an email the plug-in lets the audio pass unchanged.
""",
}

INSTALL_IT = {
    'win': """INSTALLAZIONE
Avvia il setup e segui i passi. Installa l'app NAVATA in C:\\Program Files\\FCP NAVATA (con il
collegamento nel menu Start) e il plugin VST3 in C:\\Program Files\\Common Files\\VST3, la cartella
comune che tutte le DAW controllano (Ableton Live, REAPER, Cubase, Studio One, FL Studio,
Bitwig...). Poi fai ripetere la ricerca dei plugin. MISURA UNO SPAZIO nel plugin apre l'app.
Alla fine il setup propone di installare anche FCP Factory: l'app gratuita per scaricare e aggiornare
tutti i software FCP, i manuali, le patch e i tutorial. Il suo installer (FCP-Factory-win-setup.exe)
resta anche in C:\\Program Files\\FCP NAVATA, accanto a questo file, per installarlo piu' tardi.
Il setup non e' firmato (Beta). Se Windows dice "PC protetto da Windows":
clic su "Ulteriori informazioni" > "Esegui comunque".
La finestra del plugin usa il componente web di Windows 10 e 11 (WebView2), gia' presente
sulla maggior parte dei computer. Se la finestra resta vuota, aggiorna Windows: l'audio funziona lo stesso.
Per togliere NAVATA: Impostazioni > App > FCP NAVATA > Disinstalla.
""",
    'linux': """INSTALLAZIONE
Estrai l'archivio (doppio clic, oppure nel terminale:  tar xzf <archivio>.tar.gz ), poi nella
cartella estratta lancia:  ./install.sh
Copia il plugin VST3 in ~/.vst3 (la cartella che REAPER, Bitwig, Ardour e le altre DAW controllano).
Non scrive niente fuori dalla tua cartella home. Per toglierlo:  ./install.sh --uninstall
L'app NAVATA (misura uno spazio) e' il file FCP-NAVATA-*.AppImage in questa cartella: si avvia da
sola, non serve installarla (clic destro > Proprieta' > Permessi > "Consenti l'esecuzione come
programma", oppure  chmod +x *.AppImage ). Su alcune distribuzioni serve libfuse2
(Ubuntu/Debian: sudo apt install libfuse2).
Su Linux il plugin mostra i controlli della DAW (tutti i parametri, automatizzabili); la finestra
di NAVATA arriva in una prossima versione. Per usare uno spazio misurato, carica il suo ir.wav.
LA TUA EMAIL SU LINUX: il plugin non ha una finestra per scriverla, quindi usa l'email che hai dato
all'app NAVATA (o a FCP Factory o FCP PRECISION). Avvia una volta l'app NAVATA e inserisci l'email.
Senza email il plugin lascia passare l'audio senza toccarlo.
""",
}

LEGAL_EN = """LICENSE
FCP NAVATA is free and open source software, released under the GNU Affero General Public
License version 3 (AGPL-3.0-only). Full text: LICENSE.txt inside the plug-in (Contents/Resources)
and at https://www.gnu.org/licenses/agpl-3.0.html.
You may use it for any purpose, also for commercial releases, without time limits and without
blocked features. If you modify it and distribute it (or offer it over a network), you must
release your changes under the same license and keep the credits to Feliciano Chiriaco Plugins.
Donations are voluntary (20 € for NAVATA, every FCP software 30 €, to the association MID SIDE APS) and
unlock nothing: they support the development and hide the support window.
Third-party components keep their own licenses (texts inside the plug-in, Contents/Resources):
VST3 SDK by Steinberg (MIT), WebView2 SDK by Microsoft (BSD-3, Windows only); the app uses
Electron (MIT) and miniaudio (MIT-0).
The software is provided "as is", without warranty of any kind.

YOUR EMAIL AND YOUR DATA
Who: Feliciano Chiriaco (Feliciano Chiriaco Plugins, felicianochiriaco.it) is responsible
for these data. Contact: felicianochiriaco[at]gmail.com
What: at the first start the plug-in (and the app) asks for your email. With it it sends: the email, a random
code of this computer (not linked to the hardware), the version and the operating system.
Nothing else: your audio and your measurements never leave your computer.
Why: to know who uses the software, to recognise supporters (donations) and to send you
news about new versions (mailing list).
Where: in a private Google spreadsheet of Feliciano Chiriaco (Google acts as provider).
Your email is never sold or given to third parties.
Mailing list: you can unsubscribe at any time with the link at the bottom of every email.
Your rights: you can ask to see, correct or delete your data by writing to the contact
above. Without internet the software works anyway and sends the email later.

(c) 2026 Feliciano Chiriaco Plugins · https://felicianochiriaco.it/software-navata.html
"""
LEGAL_IT = """LICENZA
FCP NAVATA e' software libero e open source, distribuito con la GNU Affero General Public
License versione 3 (AGPL-3.0-only). Testo completo: LICENSE.txt dentro il plugin
(Contents/Resources) e https://www.gnu.org/licenses/agpl-3.0.html.
Puoi usarlo per qualsiasi scopo, anche per uscite commerciali, senza limiti di tempo e senza
funzioni bloccate. Se lo modifichi e lo distribuisci (o lo offri in rete), devi rilasciare le
modifiche con la stessa licenza e mantenere i crediti a Feliciano Chiriaco Plugins.
Le donazioni sono libere (20 € per NAVATA, tutti i software FCP 30 €, all'associazione MID SIDE APS) e non
sbloccano niente: sostengono lo sviluppo e nascondono la finestra di sostegno.
I componenti di terzi mantengono le loro licenze (testi dentro il plugin, Contents/Resources):
VST3 SDK di Steinberg (MIT), WebView2 SDK di Microsoft (BSD-3, solo Windows); l'app usa
Electron (MIT) e miniaudio (MIT-0).
Il software e' fornito "cosi' com'e'", senza garanzie di alcun tipo.

LA TUA EMAIL E I TUOI DATI
Chi: Feliciano Chiriaco (Feliciano Chiriaco Plugins, felicianochiriaco.it) e' il titolare
di questi dati. Contatto: felicianochiriaco[at]gmail.com
Cosa: al primo avvio il plugin (e l'app) chiede la tua email. Con essa invia: l'email, un codice casuale
di questo computer (non legato all'hardware), la versione e il sistema operativo.
Nient'altro: il tuo audio e le tue misure non lasciano mai il computer.
Perche': per sapere chi usa il software, riconoscere chi sostiene (donazioni) e mandarti
le novita' sulle nuove versioni (mailing list).
Dove: in un foglio Google privato di Feliciano Chiriaco (Google come fornitore).
La tua email non viene mai venduta ne' data a terzi.
Mailing list: puoi disiscriverti in ogni momento con il link in fondo a ogni email.
I tuoi diritti: puoi chiedere di vedere, correggere o cancellare i tuoi dati scrivendo al
contatto qui sopra. Senza internet il software funziona lo stesso e invia l'email piu' tardi.

(c) 2026 Feliciano Chiriaco Plugins · https://felicianochiriaco.it/software-navata.html
"""

for plat in ('win', 'linux'):
    d = os.path.join(HERE, plat)
    os.makedirs(d, exist_ok=True)
    nl = '\r\n' if plat == 'win' else '\n'
    for name, title, about, inst, legal in (
            ('README - License and privacy.txt', 'FCP NAVATA 1.0 · License and privacy', ABOUT_EN, INSTALL_EN[plat], LEGAL_EN),
            ('LEGGIMI - Licenza e privacy.txt', 'FCP NAVATA 1.0 · Licenza e privacy', ABOUT_IT, INSTALL_IT[plat], LEGAL_IT)):
        text = title + '\n' + '=' * len(title) + '\n\n' + about + '\n' + inst + '\n' + legal
        with open(os.path.join(d, name), 'w', encoding='utf-8', newline='') as f:
            if plat == 'win': f.write('\ufeff')
            f.write(text.replace('\n', nl))
    print('ok', d)
