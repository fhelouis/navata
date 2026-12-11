# FCP NAVATA · brand kit (10/12/2026), nello stile dei plugin FCP (HOMER, SISSY, NASTRO): simbolo disegnato a sinistra,
# logotipo a tratto continuo arrotondato, riga di famiglia "FELICIANO CHIRIACO PLUGINS".
# NAVATA e' un riverbero che misura le stanze. Simbolo: due archi a sesto acuto uno dentro l'altro (la navata vista dal
# fondo), un punto d'oro (la sorgente) e due onde verde acqua (il suono che torna). Nel logotipo l'ultima A e' un arco.
# Palette: Notte (fondo), Oro (luce, manopole), Verde acqua (misura, onde), Crema (scritte), Pietra.
# uso (da VIXER): python3 -I brand/navata/genera-brand.py
import os, sys; D = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.dirname(D)); from _kit import svg, icon, build, CREAM
NOTTE, ORO, ACQUA, CREMA, PIETRA, MIST = '#121315', '#E8A935', '#2FA89B', '#EFE6D6', '#8A8378', '#9A9FA5'
def GR(i='nvg', x1=0, y1=0, x2=200, y2=200):
    return (f'<linearGradient id="{i}" gradientUnits="userSpaceOnUse" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}"><stop offset="0" stop-color="{ORO}"/>'
            f'<stop offset="1" stop-color="{ACQUA}"/></linearGradient>')
def sym(c, dot=ORO, wave=ACQUA):  # simbolo 200 x 200: due archi, sorgente, due onde
    return (f'<g fill="none" stroke="{c}" stroke-linecap="round" stroke-linejoin="round">'
            '<path stroke-width="13" d="M40 176V96C40 62 66 36 100 22C134 36 160 62 160 96V176"/>'
            '<path stroke-width="9" d="M68 176V108C68 86 82 70 100 62C118 70 132 86 132 108V176"/></g>'
            f'<circle cx="100" cy="128" r="9" fill="{dot}"/>'
            f'<g fill="none" stroke="{wave}" stroke-linecap="round" stroke-width="5"><path d="M86 150Q100 160 114 150" opacity=".9"/>'
            '<path d="M80 162Q100 176 120 162" opacity=".6"/></g>')
def word(c, a=None):  # NAVATA, tratto 24, altezza 12..148; l'ultima A e' un arco a sesto acuto
    a = a or c
    A = lambda x: f'<path d="M{x} 148L{x + 40} 12L{x + 80} 148M{x + 14} 102H{x + 66}"/>'
    return (f'<g fill="none" stroke="{c}" stroke-width="24" stroke-linecap="round" stroke-linejoin="round">'
            '<path d="M14 148V12L94 148V12"/>' + A(124) + '<path d="M234 12L274 148L314 12"/>' + A(344) +
            '<path d="M454 12H534M494 12V148"/></g>'
            f'<g fill="none" stroke="{a}" stroke-width="24" stroke-linecap="round" stroke-linejoin="round">'
            '<path d="M566 148V84C566 50 586 26 606 12C626 26 646 50 646 84V148"/></g>'
            f'<circle cx="606" cy="104" r="11" fill="{ORO}"/>')
FAM = '<text x="14" y="200" fill="{c}" font-family="Raleway, Inter, Helvetica, Arial, sans-serif" font-weight="700" font-size="18" letter-spacing="5">FELICIANO CHIRIACO PLUGINS</text>'
def logo(c, w, a, fam, bg=None, dot=ORO, wave=ACQUA):
    return svg(960, 250, f'<g transform="translate(24 24)">{sym(c, dot, wave)}</g><g transform="translate(262 30)">{word(w, a)}{FAM.format(c=fam)}</g>', bg, GR())
def panel(w, a):
    return svg(920, 200, f'<g>{sym("url(#nvgP)")}</g><g transform="translate(232 26)">{word(w, a)}</g>', None, GR('nvgP'))
ICO = f'<linearGradient id="ib" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#24262A"/><stop offset="1" stop-color="{NOTTE}"/></linearGradient>'
files = {
 'navata-logo-dark.svg': logo('url(#nvg)', CREMA, ACQUA, MIST, NOTTE), 'navata-logo-light.svg': logo('url(#nvg)', NOTTE, ACQUA, '#6B6F75', CREAM),
 'navata-logo-mono-light.svg': logo(CREAM, CREAM, CREAM, CREAM, None, CREAM, CREAM), 'navata-logo-mono-dark.svg': logo(NOTTE, NOTTE, NOTTE, NOTTE, None, NOTTE, NOTTE),
 'navata-symbol.svg': svg(200, 200, sym('url(#nvg)'), None, GR()),
 'navata-logo-panel.svg': panel(CREMA, ACQUA),
 'navata-icon.svg': icon('url(#ib)', f'<g transform="translate(222 212) scale(2.9)">{sym("url(#nvgI)")}</g>', ICO + GR('nvgI')),
}
build(D, 'navata', 'FCP NAVATA', files, [('Notte', NOTTE, 'fondo del rack e dei display'), ('Oro', ORO, 'manopole, luce, inizio della sfumatura'),
  ('Verde acqua', ACQUA, 'misura, onde, fine della sfumatura'), ('Crema', CREMA, 'scritte su scuro'), ('Pietra', PIETRA, 'testo secondario del pannello'),
  ('Mist', MIST, 'riga di famiglia su scuro')],
 'NAVATA e\' un riverbero a convoluzione e algoritmico che misura le stanze. Simbolo: due archi a sesto acuto (la navata vista dal fondo), '
 'la sorgente d\'oro e due onde verde acqua. Logotipo a tratto continuo arrotondato come gli altri plugin FCP; l\'ultima A e\' un arco con la '
 'sorgente. Riga di famiglia Raleway 700 maiuscola. Palette: Notte, Oro -> Verde acqua (sfumatura), Crema, Pietra. Grafica: rack scuro, '
 'manopole d\'oro, display con la stanza o la macchina che si accende col riverbero, NAVATA SCOPE multicanale sotto.', ink=NOTTE)
