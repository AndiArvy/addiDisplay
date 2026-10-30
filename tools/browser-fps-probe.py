"""Temporary Chrome animation on only addiDisplay; records rAF timing, no screenshots.

Uses an isolated workspace profile and loopback CDP. Requires websocket-client.
"""
import argparse
import base64
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import subprocess
import time
import urllib.request
import websocket

ROOT = Path(__file__).resolve().parent.parent
CHROME = Path(r'C:\Program Files\Google\Chrome\Application\chrome.exe')
PAGE = '''<!doctype html><meta charset="utf-8"><title>addiDisplay browser timing</title>
<style>body{margin:0;background:#101c2b;color:#dceeff;font:24px sans-serif;overflow:hidden}
main{padding:40px}#bar{position:absolute;top:45%;left:0;width:12%;height:20%;background:#38bddc;will-change:transform}
p{max-width:900px}#fps{font-size:48px}</style><main><h1>addiDisplay browser timing</h1>
<div id="fps">Measuring browser animation...</div><p>This temporary test records browser animation timing.
It does not save screenshots or measure physical panel scanout.</p></main><div id="bar"></div>
<script>
const started=performance.now();let previous=0,windowStart=started,count=0,total=0,gaps=[];
window.probe={samples:[],started,frames:0,userAgent:navigator.userAgent};
function frame(t){
  if(previous)gaps.push(t-previous);previous=t;++count;++total;
  document.querySelector('#bar').style.transform=`translateX(${((t-started)*0.3)%(innerWidth*0.85)}px)`;
  if(t-windowStart>=1000){
    const seconds=(t-windowStart)/1000,fps=count/seconds;gaps.sort((a,b)=>a-b);
    probe.samples.push({seconds:(t-started)/1000,fps,frames:count,
      medianGapMs:gaps[Math.floor(gaps.length*.5)],p95GapMs:gaps[Math.floor(gaps.length*.95)],
      visibility:document.visibilityState,screenWidth:screen.width,screenHeight:screen.height,
      screenLeft:screen.availLeft,screenTop:screen.availTop,devicePixelRatio});
    document.querySelector('#fps').textContent=fps.toFixed(1)+' browser animation FPS';
    count=0;gaps=[];windowStart=t;
  }
  probe.frames=total;requestAnimationFrame(frame);
}requestAnimationFrame(frame);
</script>'''


def virtual_monitor():
    c.windll.user32.SetProcessDpiAwarenessContext(c.c_void_p(-4))

    class Device(c.Structure):
        _fields_ = [('cb', w.DWORD), ('name', w.WCHAR * 32), ('description', w.WCHAR * 128),
                    ('flags', w.DWORD), ('id', w.WCHAR * 128), ('key', w.WCHAR * 128)]

    class Monitor(c.Structure):
        _fields_ = [('cb', w.DWORD), ('rect', w.RECT), ('work', w.RECT), ('flags', w.DWORD), ('name', w.WCHAR * 32)]

    own = set()
    index = 0
    while True:
        device = Device(); device.cb = c.sizeof(device)
        if not c.windll.user32.EnumDisplayDevicesW(None, index, c.byref(device), 0):
            break
        if 'addidisplay' in device.description.lower():
            own.add(device.name)
        index += 1
    found = []
    callback_type = c.WINFUNCTYPE(w.BOOL, w.HMONITOR, w.HDC, c.POINTER(w.RECT), w.LPARAM)

    @callback_type
    def callback(handle, _dc, _rect, _param):
        info = Monitor(); info.cb = c.sizeof(info)
        if c.windll.user32.GetMonitorInfoW(handle, c.byref(info)) and info.name in own and not info.flags & 1:
            rect = info.rect
            found.append(dict(name=info.name, left=rect.left, top=rect.top,
                              width=rect.right-rect.left, height=rect.bottom-rect.top))
        return True

    c.windll.user32.EnumDisplayMonitors(None, None, callback, 0)
    if len(found) != 1:
        raise RuntimeError('Exactly one active, non-primary addiDisplay monitor is required')
    return found[0]


class CDP:
    def __init__(self, url):
        self.socket = websocket.create_connection(url, suppress_origin=True, timeout=10)
        self.sequence = 0

    def call(self, method, params=None):
        self.sequence += 1
        self.socket.send(json.dumps(dict(id=self.sequence, method=method, params=params or {})))
        while True:
            reply = json.loads(self.socket.recv())
            if reply.get('id') == self.sequence:
                if 'error' in reply:
                    raise RuntimeError(reply['error'])
                return reply.get('result', {})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=24)
    parser.add_argument('--output', type=Path, default=ROOT / 'out/reports/browser-fps-probe.json')
    args = parser.parse_args()
    if not 6 <= args.seconds <= 60:
        parser.error('Duration must be 6..60 seconds')
    monitor = virtual_monitor()
    address = 'http://127.0.0.1:27284'
    try:
        urllib.request.urlopen(address + '/json/version', timeout=1)
    except OSError:
        pass
    else:
        raise RuntimeError('Diagnostic port already in use; refusing to connect to another browser')
    url = 'data:text/html;base64,' + base64.b64encode(PAGE.encode()).decode()
    process = subprocess.Popen([str(CHROME), '--user-data-dir=' + str(ROOT / 'out/browser-fps-profile'),
                                '--remote-debugging-address=127.0.0.1', '--remote-debugging-port=27284',
                                '--no-first-run', '--no-default-browser-check', '--disable-sync', '--disable-extensions',
                                '--disable-features=CalculateNativeWinOcclusion',
                                '--window-position=' + str(monitor['left'] + 40) + ',' + str(monitor['top'] + 40),
                                '--window-size=1600,1000', '--app=' + url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    browser = page = None
    try:
        for _ in range(100):
            try:
                version = json.load(urllib.request.urlopen(address + '/json/version', timeout=1))
                targets = json.load(urllib.request.urlopen(address + '/json/list', timeout=1))
                target = next(t for t in targets if t['type'] == 'page')
                break
            except (OSError, StopIteration):
                time.sleep(.1)
        else:
            raise RuntimeError('Diagnostic browser did not start')
        browser = CDP(version['webSocketDebuggerUrl']); page = CDP(target['webSocketDebuggerUrl'])
        window = browser.call('Browser.getWindowForTarget', dict(targetId=target['id']))
        browser.call('Browser.setWindowBounds', dict(windowId=window['windowId'], bounds=dict(windowState='normal',
                     left=monitor['left'] + 30, top=monitor['top'] + 30, width=max(400, monitor['width']-60), height=max(300, monitor['height']-60))))
        page.call('Page.bringToFront')
        page.call('Emulation.setFocusEmulationEnabled', dict(enabled=True))
        # Console helpers can inherit SW_HIDE. Explicitly show only this isolated
        # browser's window; otherwise Chrome suspends requestAnimationFrame.
        enum_type = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
        shown = []

        @enum_type
        def show_owned(handle, _param):
            pid = w.DWORD(); c.windll.user32.GetWindowThreadProcessId(handle, c.byref(pid))
            title = c.create_unicode_buffer(512); c.windll.user32.GetWindowTextW(handle, title, 512)
            if pid.value == process.pid and 'addiDisplay browser timing' in title.value:
                c.windll.user32.ShowWindow(handle, 9)
                c.windll.user32.SetWindowPos(handle, -1, monitor['left']+10, monitor['top']+10,
                                           monitor['width']-20, monitor['height']-20, 0x0050)
                shown.append(True)
            return True

        c.windll.user32.EnumWindows(show_owned, 0)
        if not shown:
            raise RuntimeError('Isolated browser window was not found; refusing to move another window')
        time.sleep(args.seconds)
        data = page.call('Runtime.evaluate', dict(expression='JSON.stringify(window.probe)', returnByValue=True))
        report = json.loads(data['result']['value'])
        report['monitor'] = monitor
        report['windowBounds'] = browser.call('Browser.getWindowBounds', dict(windowId=window['windowId']))
        report['gpuFeatures'] = browser.call('SystemInfo.getInfo').get('gpu', {}).get('featureStatus', {})
        report['note'] = 'Isolated Chrome rAF timestamps, not physical scanout or pixel-uniqueness verification.'
        report['nativeWindowOcclusionDisabled'] = True
        report['focusEmulationEnabled'] = True
        report['pageState'] = page.call('Runtime.evaluate', dict(expression='({hidden:document.hidden,focused:document.hasFocus(),width:innerWidth,height:innerHeight})', returnByValue=True))['result']['value']
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        stable = report['samples'][3:]
        if not stable:
            raise RuntimeError('No stable browser animation samples; inspect the saved diagnostic report')
        print(json.dumps(dict(samples=len(stable), averageRafFps=sum(s['fps'] for s in stable)/len(stable),
                              minRafFps=min(s['fps'] for s in stable), maxRafFps=max(s['fps'] for s in stable),
                              screen=stable[-1], output=str(args.output))), flush=True)
    finally:
        if browser:
            try:
                browser.call('Browser.close')
            except Exception:
                pass
            browser.socket.close()
        if page:
            page.socket.close()
        try:
            process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            process.terminate()


if __name__ == '__main__':
    main()
