"""Test original-page selection, prefetch, and fallback with the local reader fixture."""
from simulator import *
from fixture import detail_panel

def check_page(mode, expected_width):
    server=subprocess.Popen([sys.executable,str(Path(__file__).with_name('fixture.py')),
                             '--port','18929','--pages','2','--detail',mode],
                            stdout=(out/(mode+'-server.log')).open('w'),stderr=subprocess.STDOUT)
    try:
        wait_for(lambda:server.poll() is not None or available())
        with Sim(mode,480,854,254) as device:
            enter(device)
            wait_for(lambda:'MANGA prefetched=1 ' in text(device))
            matches=re.findall(r'MANGA image=(\d+)x(\d+) source=(\d+)x(\d+)',text(device))
            assert len(matches)>=2 and all(int(item[0])==expected_width for item in matches[:2]),matches
            metrics=json.load(urlopen('http://127.0.0.1:18929/_metrics'))
            if mode in ('pair','original-only'):
                assert all(metrics.get('/data/abc123/'+str(i)+'.png')==1 for i in (1,2)),metrics
                assert not any(k.startswith('/data-saver/') for k in metrics),metrics
            if mode=='fallback':
                assert metrics.get('/data/abc123/1.png') and metrics.get('/data-saver/abc123/1.png')==1,metrics
            device.shot('fit-width')
            device.pointer('DOWN',240,420,0);device.pointer('UP',240,420,0)
            device.wait('放大');device.tap('放大');device.shot('zoom')
            print(mode,matches[:2],flush=True)
            if mode=='pair':
                # Reopen the same book with both panels cached and progress saved.
                private=next((device.state/'private-files').glob('*pxa-manga-reader'))
                device.c.request('PACKAGE stop pxa-manga-reader');time.sleep(.4)
                # This simulator can lack a writable media volume. Provide the
                # same persisted chapter and two cache slots a device reopens.
                saved=json.loads((private/'manga-state.json').read_text())['shelf'][0]
                urls=['http://127.0.0.1:18929/data/abc123/'+str(i)+'.png' for i in (1,2)]
                (private/'reader-chapter.json').write_text(json.dumps(dict(book=saved['id'],chapter=saved['chapter'],pages=urls,originals=urls)))
                panel=detail_panel(True)
                for i in range(2):(private/f'reader-cache-{i}.png').write_bytes(panel)
                prefix=f"manga::{saved['id']}:{saved['chapter']}:"
                cache=dict(version=2,enabled=1,mode=0,verified=1,prefixes=[prefix],
                           pages=[[i,0,f'{i}:hq04',len(panel),i+1] for i in range(2)])
                (private/'reader-cache.json').write_text(json.dumps(cache))
                device.c.request('PACKAGE run pxa-manga-reader');device.wait('设置')
                start=len(text(device));previous=json.load(urlopen('http://127.0.0.1:18929/_metrics'))
                device.tap('触摸测试漫画');wait_for(lambda:'MANGA prefetched=1 ' in text(device)[start:])
                time.sleep(.5)
                reopened=text(device)[start:]
                assert 'MANGA cache=hit' in reopened and 'MANGA progress_saved=' not in reopened,reopened
                current=json.load(urlopen('http://127.0.0.1:18929/_metrics'))
                assert all(current.get(path)==count for path,count in previous.items() if path.startswith(('/data/','/data-saver/'))),current
    finally:
        server.terminate();server.wait(timeout=5)

def available():
    try:
        with urlopen('http://127.0.0.1:18929/_metrics',timeout=.3):return True
    except OSError:return False

# Match the ESPP4-A resource budget for the two full-resolution test panels.
os.environ['PXA_RESOURCE_EXTERNAL_BYTES']=str(8*1024*1024)
for mode,width in [('pair',960),('original-only',960),('fallback',240)]:
    check_page(mode,width)
