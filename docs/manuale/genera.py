#!/usr/bin/env python3
"""Il manuale in PDF, dallo stesso testo che l'app mostra con F1. Vedi LEGGIMI.md.
Uso: python3 docs/manuale/genera.py "Manuale Ondaria.pdf"
Servono node con playwright (e il suo Chromium) e il modulo Python pypdf."""
import html,re,subprocess,sys,tempfile
from pathlib import Path
R=Path(__file__).resolve().parents[2]
F,ICON,M=R/'resources/fonts',R/'resources/icons/ondaria.svg',R/'resources/manuale'
src=(M/'manuale.xml').read_text(encoding='utf8')
data=re.search(r'<manuale data="([^"]+)"',src)[1]
src=src[src.index('<chapter'):src.index('</manuale>')]
ids=re.findall(r'<chapter id="(\w+)" t="([^"]+)"',src)
num={i:n+1 for n,(i,_) in enumerate(ids)}
fign=[0]
def fig(m):
    fign[0]+=1
    punti=re.findall(r'<pt x="([^"]+)" y="([^"]+)">(.*?)</pt>',m[5] or '')
    b=''.join(f'<i class="b" style="left:{x}%;top:{y}%">{n+1}</i>' for n,(x,y,_) in enumerate(punti))
    leg=''.join(f'<li>{t}</li>' for *_,t in punti)
    leg=f'<ol class="leg">{leg}</ol>' if leg else ''
    return f'<figure style="width:{m[3]}%"><div class="im"><img src="file://{M}/{m[1]}.png">{b}</div><figcaption>Figura {fign[0]}. {m[2]}</figcaption></figure>{leg}'
s=re.sub(r'<fig id="([\w-]+)" cap="([^"]*)" w="(\d+)"(/>|>(.*?)</fig>)',fig,src,flags=re.S)
s=s.replace('<cols>','<div class="cols">').replace('</cols>','</div>')
s=re.sub(r'<ref id="(\w+)"/>',lambda m:f'<a href="#{m[1]}">{num[m[1]]}, {dict(ids)[m[1]]}</a>',s)
s=s.replace('<k>','<kbd>').replace('</k>','</kbd>').replace('<c>','<code>').replace('</c>','</code>')
FITTI=('finestra','registrare','pianoroll','clipaudio','libreria','session','problemi')
s=re.sub(r'<chapter id="(\w+)" t="([^"]+)">',lambda m:f'<section id="{m[1]}" class="{"fitto" if m[1] in FITTI else ""}"><h1><span>{num[m[1]]}</span>{m[2]}</h1>',s).replace('</chapter>','</section>')
# id ai titoli di secondo livello per l'indice
subs={}
cur=[None];cnt=[0]
def tag(m):
    if m[1]: cur[0]=m[1]; return m[0]
    cnt[0]+=1; k=f's{cnt[0]}'; subs.setdefault(cur[0],[]).append((k,m[2])); return f'<h2 id="{k}">{m[2]}</h2>'
s=re.sub(r'<section id="(\w+)"[^>]*>|<h2>(.*?)</h2>',tag,s)
css=f'''
@font-face{{font-family:Inter;font-weight:400;src:url(file://{F}/Inter-Regular.ttf)}}
@font-face{{font-family:Inter;font-weight:500;src:url(file://{F}/Inter-Medium.ttf)}}
@font-face{{font-family:Inter;font-weight:650;src:url(file://{F}/Inter-SemiBold.ttf)}}
@font-face{{font-family:JB;src:url(file://{F}/JetBrainsMono-Regular.ttf)}}
@page{{size:A4;margin:19mm 19mm 20mm}} @page:first{{margin:0}}
*{{box-sizing:border-box}} html{{-webkit-print-color-adjust:exact}}
body{{font:400 10pt/1.52 Inter;color:#22252b;margin:0}}
.cover{{height:296.5mm;background:#1b1d22;color:#eef0f3;padding:26mm 22mm 0;break-after:page;overflow:hidden}}
.cover svg,.cover .ic{{width:25mm}} .cover h1{{font:650 50pt/1 Inter;letter-spacing:-.03em;margin:16mm 0 4mm;color:#fff;border:0;display:block;break-before:auto}}
.cover p{{font-size:15pt;margin:0;color:#b9bec8}} .cover .d{{font-size:10pt;margin-top:3mm;color:#8f95a1}} .cover .sh{{width:215mm;margin:20mm 0 0;border-radius:3mm;display:block}}
h1{{font:650 23pt/1.15 Inter;letter-spacing:-.02em;margin:0 0 6mm;display:flex;gap:5mm;color:#15171b}} h1 span{{color:#d2601a}}
section{{break-before:page}}
h2{{font:650 13.5pt/1.25 Inter;margin:7.5mm 0 2.2mm;color:#15171b;break-after:avoid}} h3{{font:650 10.5pt/1.3 Inter;margin:5mm 0 1.4mm;break-after:avoid}}
p{{margin:0 0 2.6mm;orphans:3;widows:3}} .lead{{font-size:11.5pt;color:#4a4f59;margin-bottom:4mm}}
ul,ol{{margin:0 0 3mm;padding-left:5.5mm}} li{{margin:0 0 1.1mm;break-inside:avoid}} li::marker{{color:#b04c10}}
a{{color:#a8480d;text-decoration:none}} b{{font-weight:650}} i{{font-style:normal;font-weight:500}}
kbd{{font:8.4pt JB;background:#f0f1f4;border:.25mm solid #cfd3da;border-radius:1mm;padding:.15mm 1.2mm;white-space:nowrap}}
code{{font:8.7pt JB;background:#f3f4f6;border-radius:.8mm;padding:.2mm .9mm;overflow-wrap:anywhere}}
table{{width:100%;border-collapse:collapse;margin:1mm 0 4mm;font-size:9.4pt;line-height:1.42}} th{{text-align:left;font-weight:650;color:#5a606b;border-bottom:.35mm solid #aab0bb;padding:1mm 3mm 1.2mm 0}}
td{{border-bottom:.2mm solid #dfe2e7;padding:1.35mm 3mm 1.35mm 0;vertical-align:top}} tr{{break-inside:avoid}} thead{{display:table-header-group}} .w1 td:first-child{{width:33%;font-weight:500}}
.tip,.warn{{border-radius:2mm;padding:3mm 4mm;margin:3.5mm 0 4mm;break-inside:avoid;background:#eef1f5}} .warn{{background:#fdeee2}}
figure{{margin:3mm auto 3mm;break-inside:avoid}} .im{{position:relative;line-height:0}} .im img{{width:100%;border-radius:1.6mm}}
figcaption{{font-size:8.4pt;color:#686e79;margin-top:1.4mm}}
.b{{position:absolute;width:3.9mm;height:3.9mm;margin:-1.95mm 0 0 -1.95mm;border-radius:50%;background:#fff;color:#111;font:650 6.6pt/3.9mm Inter;text-align:center;box-shadow:0 0 0 .4mm #d2601a}}
.leg{{columns:2;column-gap:8mm;font-size:9pt;line-height:1.4;break-inside:avoid;margin-bottom:4mm}}
.toc{{break-before:auto}} .toc h1{{margin-bottom:5mm}} .toc .cols2{{columns:2;column-gap:11mm}} .toc .c{{break-inside:avoid;margin-bottom:2.3mm;font-size:8.2pt;line-height:1.38}} .toc a{{display:flex;color:#444a55}} .toc a.t{{font-weight:650;font-size:10pt;color:#15171b}} .toc a em{{margin-left:auto;font-style:normal;font-feature-settings:"tnum";padding-left:3mm}}
.toc a.t span{{color:#d2601a;width:6mm;flex:none}} .toc a.s{{padding-left:6mm}}
.fitto{{font-size:9.6pt;line-height:1.45}} .fitto h1{{margin-bottom:4mm}} .fitto h2{{margin-top:5.5mm}} .fitto p{{margin-bottom:2mm}} .fitto table{{font-size:9.1pt;line-height:1.36;margin-bottom:3mm}} .fitto td{{padding-top:1mm;padding-bottom:1mm}} .fitto li{{margin-bottom:.7mm}} .fitto .leg{{font-size:8.7pt;line-height:1.35;margin-bottom:3mm}}
.cols{{columns:2;column-gap:9mm}} .cols h3{{margin-top:0}} .ks{{break-inside:avoid;font-size:8.8pt}} .ks td:first-child{{width:54%}} .ks td{{padding:1mm 2mm 1mm 0;line-height:1.65}}
'''
def page(pg):
    t=''
    for i,n in ids:
        t+=f'<div class="c"><a class="t" href="#{i}"><span>{num[i]}</span>{n}<em>{pg.get(i,"")}</em></a>'+''.join(f'<a class="s" href="#{k}">{x}<em>{pg.get(k,"")}</em></a>' for k,x in subs.get(i,[]))+'</div>'
    ic=open(ICON,encoding='utf8').read(); ic=ic[ic.index('<svg'):]
    cov=f'<div class="cover"><img class="ic" src="file://{ICON}"><h1>Ondaria</h1><p>Manuale d\'uso</p><p class="d">Per la versione del {data}, Linux e Windows</p><img class="sh" src="file://{M}/arr.png"></div>'
    body=s.replace('</h1>','</h1>')
    # thead per ripetere le intestazioni tra le pagine
    body=re.sub(r'<table([^>]*)>\s*(<tr><th>.*?</tr>)',r'<table\1><thead>\2</thead>',body,flags=re.S)
    return f'<!doctype html><html lang="it"><meta charset="utf8"><title>Ondaria, manuale d\'uso</title><style>{css}</style>{cov}<div class="toc"><h1>Indice</h1><div class="cols2">{t}</div></div>{body}</html>'
foot='<div style="width:100%;font:7.5pt Inter,sans-serif;color:#7a808b;padding:0 19mm;display:flex;justify-content:space-between"><span>Ondaria, manuale d\'uso</span><span class="pageNumber"></span></div>'
out=str(Path(sys.argv[1]).resolve())
tmp=Path(tempfile.mkdtemp())/'manuale.html'
def render(pg):
    tmp.write_text(page(pg),encoding='utf8')
    subprocess.run(['node',str(Path(__file__).with_name('pdf.js')),str(tmp),out,foot],check=True)
def dests():
    from pypdf import PdfReader
    r=PdfReader(out); return {k.lstrip('/'):r.get_destination_page_number(v)+1 for k,v in r.named_destinations.items()}
render({}); a=dests(); render(a); c=dests()
if a!=c: render(c)
print(out,'-',fign[0],'figure')
