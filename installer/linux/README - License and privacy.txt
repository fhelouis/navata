FCP NAVATA 1.0 · License and privacy
====================================

FCP NAVATA is a reverb with two souls. ROOMS · IR is a convolution reverb with a library of
spaces measured and rebuilt by NAVATA (halls, churches, studios, chambers, plates, springs) and
any impulse response you load or measure yourself. ALGORITHMS is an algorithmic reverb with nine
types and eleven MACHINE characters: NAVATA's own and ten inspired by
classic digital reverbs. HYBRID plays a room and an
algorithm together. EQ, ECHO and SPECTRAL sections, up to 16 channels (7.1.4 and 3rd-order
Ambisonics), A-D memories, factory presets and the NAVATA SCOPE meters.
The NAVATA app measures a real space: it plays a sweep through your speakers, records it with
your microphones and computes the impulse response, ready in the plug-in.

INSTALL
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

LICENSE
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
