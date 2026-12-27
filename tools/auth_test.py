"""Greift die Anmeldung eines Geräts im Netz an: python3 tools/auth_test.py [IP]"""
import hashlib,http.client,json,re,sys,time
pw=re.search(r'AP_PASSWORD "(.*)"',open('include/secrets.h').read()).group(1); H=sys.argv[1] if len(sys.argv)>1 else 'gwon.local'
md=lambda s:hashlib.md5(s.encode()).hexdigest()
def req(m,p,auth=None,body=None,host=None,x=True):
    c=http.client.HTTPConnection(H,timeout=8); h={}
    if x:h['X-Gwon']='1'
    if auth:h['Authorization']=auth
    if host:h['Host']=host
    if body is not None:h['Content-Type']='application/x-www-form-urlencoded'
    c.request(m,p,body,h); r=c.getresponse(); b=r.read().decode(); w=r.getheader('WWW-Authenticate') or ''; c.close(); return r.status,b,w
def nonce(): return re.search(r'nonce="(\w+)"',req('GET','/api/config')[2]).group(1)
def auth(m,p,n,nc,pwd=pw,extra=''):
    nc='%08x'%nc; a=md(f'admin:Gw/oN:{pwd}'); r=md(f'{a}:{n}:{nc}:abc:auth:{md(m+":"+p)}')
    return f'Digest username="admin", realm="Gw/oN", nonce="{n}", uri="{p}", qop=auth, nc={nc}, cnonce="abc", response="{r}"{extra}'
ok=True
def t(name,got,want):
    global ok; ok&=got==want; print('ok  ' if got==want else 'FEHLER',name,got)
n=nonce(); a=auth('GET','/api/config',n,1)
s,b,_=req('GET','/api/config',a); t('richtige Anmeldung',s,200)
t('keine Kennwörter in der Antwort',pw in b or 'wifiPass"' in b or 'mqttPass"' in b,False)
s,_,w=req('GET','/api/config',a); t('dieselbe Anmeldung erneut',s,401); t('  als stale gemeldet','stale=true' in w,True)
t('nächster Zähler',req('GET','/api/config',auth('GET','/api/config',n,2))[0],200)
t('doppeltes nc-Feld',req('GET','/api/config',a+', nc=00000009')[0],401)
t('Anmeldung für andere Adresse',req('POST','/api/reset',auth('GET','/api/config',n,3),'what=x')[0],401)
t('selbst erfundene Nonce',req('GET','/api/config',auth('GET','/api/config','ab'*16,1))[0],401)
s,_,w=req('GET','/api/config',auth('GET','/api/config',nonce(),1,'falsch')); t('falsches Kennwort',s,401); t('  nicht stale','stale' in w,False)
t('fremder Hostname',req('GET','/api/config',auth('GET','/api/config',nonce(),1),host='boese.example')[0],403)
t('ohne eigenen Header',req('GET','/api/config',auth('GET','/api/config',nonce(),1),x=False)[0],403)
t('ungültiger Port',req('POST','/api/config',auth('POST','/api/config',nonce(),1),'ssid=c3RE&mqttPort=0&mqttTopic=a')[0],400)
for name,v in [('offenes Anführungszeichen','"00000001F'),('Anführungszeichen mittendrin','0000"0001'),('zu lang','000000001'),('Vorzeichen','+0000001')]:
    n=nonce(); a=auth('GET','/api/config',n,1); assert req('GET','/api/config',a)[0]==200
    t('Replay, nc '+name,req('GET','/api/config',a.replace('nc=00000001','nc='+v))[0],401)
sys.exit(not ok)
