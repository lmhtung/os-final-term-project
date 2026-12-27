"""Regenerate the board-only tables and figures. Python 3.10+, reportlab and Times New Roman."""
from pathlib import Path
from collections import defaultdict
from statistics import median,mean
import sys,json,os
from reportlab.pdfgen.canvas import Canvas
from reportlab.lib.colors import HexColor
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import campaign as c
from check_run import fields
from criteria import judge
from run_qemu import keep_records
src=ROOT/'results'/'board-01'
man=json.loads((src/'manifest.json').read_text())
assert man['target']=='board' and man['runs_per_mode']==5
assert man['criteria_sha256']==c.criteria_digest()
assert set(man['order'])=={f'{s}-M{i}-{j:02d}' for s in ['ext','w2'] for i in range(7) for j in range(1,6)}
data={s:[[] for _ in range(7)] for s in ['ext','w2']}
groups=defaultdict(lambda:defaultdict(list))
for name in man['order']:
    assert man['runs'][name]=='PASS',name
    key,mode,run=name.split('-')
    doc=src/(name+'.txt')
    uart=src/(name+'.uart')
    evidence=man['evidence'][name]
    assert evidence['sha256']==c.digest(doc) and evidence['uart_sha256']==c.digest(uart)
    raw=uart.read_text('utf8',errors='replace')
    assert man['firmware'][f'{key}-{mode}']['elf_sha256'][:9] in raw
    assert keep_records(raw)==doc.read_text('utf8')
    lines=doc.read_text('utf8').splitlines()
    _,values=c.accept(name,'board',lines)
    groups[key][mode].append(values)
    rec=defaultdict(list)
    for l in lines:rec[l.partition(',')[0]].append(fields(l))
    data[key][int(mode[1:])].append(rec)
assert all(len(g)==5 for arr in data.values() for g in arr)
ext,w2=data['ext'],data['w2']
def get(i,rec,field,s='ext',**filters):
    return [float(row[field]) for run in data[s][i] for row in run[rec] if all(row[k]==v for k,v in filters.items())]
def fmt(x,d=0):
    return f'{x:,.{d}f}'.translate(str.maketrans(',.','.,'))
def span(xs,d=0):
    a,b=fmt(min(xs),d),fmt(max(xs),d)
    return a if a==b else a+'--'+b
def table(n,rows):
    (HERE/'tables'/(n+'.tex')).write_bytes(''.join(' & '.join(row)+r' \\'+'\n' for row in rows).encode())
def hoard(i,by,b):
    failed,total=[sum(get(i,'HOARD',k,by=by,b=b)) for k in ['b_failed','b_samples']]
    return ('\\bad' if failed else '\\good')+'{'+fmt(failed)+'/'+fmt(total)+'}'
M=range(7)
def w(i,k,f=1,d=0):
    return span([x/f for x in get(i,'W2',k,'w2')],d)
table('hoard',[[f'M{i}',hoard(i,'A','dynamic'),hoard(i,'SYSTEM','dynamic'),hoard(i,'SYSTEM','static')] for i in M])
table('w2',[[f'M{i}',w(i,'processed'),w(i,'dropped'),w(i,'blocked_ticks',1000,2),w(i,'age_max',1000,2),w(i,'recovery_ticks')] for i in M])
table('board',[[f'M{i}',span(get(i,'IMAGE','processed'))+'/96',fmt(median(get(i,'IMAGE','elapsed_us'))/1e6,2),fmt(median(get(i,'IMAGE','fps')),2),'/'.join(fmt(sum(get(i,'TEMP',k))) for k in ('on_time','samples')),span(get(i,'ACCOUNT','waits')) if i else '0'] for i in M])
cost=[[median(get(i,'BENCH',k,op=op,bytes='256')) for op in ('alloc_free','queue_pair') for k in ('p50','p99')] for i in M]
table('cost',[[f'M{i}',*map(fmt,cost[i])] for i in M])
totals={}
for rec,keys in {'T17':['served','corrupt','broken'],'T26':['rounds','blocked','lost'],'MIX':['rounds','wrong_priority']}.items():
    totals[rec]={k:sum(sum(get(i,rec,k)) for i in M) for k in keys}
summary=dict(totals=totals,verdict=list(judge(groups,True)))
for i in M:
    summary[f'M{i}']=dict(fps=get(i,'IMAGE','fps'),timeouts=get(i,'ACCOUNT','timeouts'),switch=get(i,'KBENCH','p50',op='context_switch'),wake=get(i,'KBENCH','p50',op='wake_after_free'),inversion=get(i,'INVERSION','high_wait_ticks'),temp=[sum(get(i,'TEMP',k,s)) for s in ['ext','w2'] for k in ['on_time','samples']],psram=get(i,'FRAME','used',processed='8') if i else [],sram=get(i,'DOMAIN','used',id='SYSTEM',bank='SRAM'),tcb=get(i,'BOOT','tcb'),w2wait=get(i,'W2','blocked_ticks','w2'))
(HERE/'tables/summary.json').write_bytes(json.dumps(summary,indent=2).encode())
fonts=Path(os.environ.get('REPORT_FONTS','C:/Windows/Fonts'))
for key,file in [('t','times.ttf'),('b','timesbd.ttf')]:
    pdfmetrics.registerFont(TTFont(key,str(fonts/file)))
blue,green,red,ink,grid,ochre='#13699B','#137759','#AC263B','#192F42','#DDE4E9','#BB750C'
def new(name,h):
    global page
    page=Canvas(str(HERE/'figures'/(name+'.pdf')),pagesize=(480,h),invariant=1)
    page.setTitle(name+' / ESP32-S3 N16R8')
def txt(x,y,t,sz=11,f='t',color=ink,align='c'):
    page.setFont(f,sz);page.setFillColor(HexColor(color))
    {'c':page.drawCentredString,'l':page.drawString,'r':page.drawRightString}[align](x,y,str(t))
def line(x,y,x1,y1,color=grid,width=.6):
    page.setStrokeColor(HexColor(color));page.setLineWidth(width);page.line(x,y,x1,y1)
def box(x,y,w,h,color):
    page.setFillColor(HexColor(color));page.rect(x,y,w,h,stroke=0,fill=1)
def key(x,y,col,s):
    box(x,y,9,9,col);txt(x+13,y,s,11,'t',ink,'l')
new('frames',158)
for j,(suite,total,title) in enumerate([('ext',96,'Đợt dồn dập · 96 ảnh'),('w2',144,'Bên nhận chậm · 144 ảnh')]):
    left=26+240*j
    txt(left+102,145,title,12,'b')
    for a in [0,25,50,75,100]:
        y=23+a*.99
        line(left,y,left+208,y)
        txt(left-4,y-3,str(a),9,'t',ink,'r')
    for i in M:
        vals=[v*100/total for v in get(i,'IMAGE','processed',suite)]
        x=left+15+i*29.5
        y=23+mean(vals)*.99
        bar=green if min(vals)==100 else blue
        box(x-9,23,18,y-23,bar)
        if max(vals)>min(vals):
            a,b=[23+z*.99 for z in [min(vals),max(vals)]]
            line(x,a,x,b,ink,1.1)
            for h in [a,b]:line(x-5,h,x+5,h,ink,1.1)
        txt(x,23+max(vals)*.99+5,fmt(mean(vals),0 if bar==green else 1),9.5,'b',bar)
        txt(x,8,'M'+str(i))
page.save()
new('psram',183)
for i in range(5):
    y=31+i*30
    txt(37,y-3,f'{i*2}',11,'t',ink,'r')
    line(42,y,470,y)
for t in range(0,15,2):
    x=42+t*30
    line(x,31,x,151)
    txt(x,18,t)
txt(255,3,'Thời gian từ lúc bắt đầu tải (s)')
txt(5,162,'MiB',11,'b',ink,'l')
for i,col,x in [(4,blue,78),(5,red,280)]:
    for j,attr in enumerate(['limit','used']):
        u=x+99*j
        page.setDash([4,2] if not j else [])
        line(u,170,u+17,170,col,1.6)
        txt(u+21,167,'M%d '%i+('đang giữ' if j else 'hạn mức'),10.7,'t',ink,'l')
        points=[(42+int(f['elapsed_ms'])*.03,31+int(f[attr])*15/1048576) for f in ext[i][0]['FRAME']]
        for p,q in zip(points,points[1:]):line(*p,*q,col,1.5)
        page.setDash([])
        if j:
            page.setFillColor(HexColor(col))
            for p in points:page.circle(*p,2,fill=1,stroke=0)
page.save()
new('inversion',154)
for t in range(0,361,60):
    x=46+t
    line(x,31,x,148,red if t==300 else grid,.9)
    txt(x,17,t)
for i in range(3,7):
    y=127-28*(i-3)
    vals=get(i,'INVERSION','high_wait_ticks')
    v=median(vals);col=blue if i==6 else '#647585'
    box(46,y,v,15,col);txt(35,y+4,'M'+str(i),12,'b',ink,'r')
    txt(v+52,y+4,fmt(v)+' ms',12,'b',col,'l')
txt(236,2,'Thời gian chờ bộ nhớ của tác vụ ưu tiên cao (ms)')
page.save()
new('cost',165)
key(176,151,blue,'P50');key(246,151,ochre,'P99')
for j,s in enumerate(['Cấp và trả 256 byte','Tạo và xóa hàng đợi']):
    left=30+240*j
    txt(left+102,135,s,12,'b')
    for tick in range(0,5001,1000):
        y=20+tick*.021
        line(left,y,left+204,y)
        txt(left-4,y-3,fmt(tick),9,'t',ink,'r')
    for i in M:
        x=left+15+i*29
        for k in [0,1]:box(x+9*k-9,20,8.6,cost[i][2*j+k]*.021,[blue,ochre][k])
        txt(x,6,'M'+str(i))
page.save()
