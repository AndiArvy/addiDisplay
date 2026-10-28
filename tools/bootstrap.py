"""Fetch pinned build dependencies into the workspace from their publishers."""
from pathlib import Path
import hashlib
import json
import urllib.request
import zipfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / '.tools'

def download(url, destination, digest=None, algorithm='sha256'):
    destination.parent.mkdir(parents=True, exist_ok=True)
    if not destination.exists():
        print('Downloading', url, flush=True)
        temporary = destination.with_suffix('.partial')
        with urllib.request.urlopen(url, timeout=60) as source, temporary.open('wb') as target:
            while block := source.read(1024 * 1024):
                target.write(block)
        temporary.replace(destination)
    if digest and hashlib.new(algorithm, destination.read_bytes()).hexdigest() != digest:
        raise RuntimeError(f'Checksum mismatch: {destination}')

def main():
    TOOLS.mkdir(exist_ok=True)
    metadata = urllib.request.urlopen('https://dl.google.com/android/repository/repository2-1.xml', timeout=30).read()
    tree = ET.fromstring(metadata)
    wanted = {'platforms;android-35', 'build-tools;35.0.0', 'platform-tools'}
    records = []
    for package in tree.findall('remotePackage'):
        name = package.attrib['path']
        channel = package.find('channelRef')
        if channel is not None and channel.attrib.get('ref') != 'channel-0':
            continue
        if name == 'platforms;android-35' and '-ext' in (package.findtext('./archives/archive/complete/url') or ''):
            continue
        if name not in wanted or any(r['package'] == name for r in records):
            continue
        destination = TOOLS / 'android-sdk' / Path(name.replace(';', '/'))
        for archive in package.findall('./archives/archive'):
            host = archive.findtext('host-os')
            if host not in (None, 'windows'):
                continue
            complete = archive.find('complete')
            url = 'https://dl.google.com/android/repository/' + complete.findtext('url')
            expected_archives = {
                'platforms;android-35': 'platform-35_r02.zip',
                'build-tools;35.0.0': 'build-tools_r35_windows.zip',
                'platform-tools': 'platform-tools_r37.0.1-win.zip',
            }
            if url.rsplit('/', 1)[-1] != expected_archives[name]:
                continue
            checksum = complete.findtext('checksum')
            blob = TOOLS / 'downloads' / url.rsplit('/', 1)[-1]
            download(url, blob, checksum, 'sha1')
            if not destination.exists():
                print('Extracting', name, flush=True)
                with zipfile.ZipFile(blob) as z:
                    for member in z.infolist():
                        parts = Path(member.filename).parts
                        if len(parts) < 2 or member.is_dir():
                            continue
                        output = destination.joinpath(*parts[1:])
                        if not output.resolve().is_relative_to(destination.resolve()):
                            raise RuntimeError('Unsafe archive path')
                        output.parent.mkdir(parents=True, exist_ok=True)
                        output.write_bytes(z.read(member))
            records.append({'package': name, 'url': url, 'sha1': checksum})
            break
    if {r['package'] for r in records} != wanted:
        raise RuntimeError('Required SDK package missing from publisher manifest')
    gradle_url = 'https://services.gradle.org/distributions/gradle-8.11.1-bin.zip'
    gradle_hash = urllib.request.urlopen(gradle_url + '.sha256', timeout=30).read().decode().strip()
    gradle_zip = TOOLS / 'downloads' / 'gradle-8.11.1-bin.zip'
    download(gradle_url, gradle_zip, gradle_hash)
    if not (TOOLS / 'gradle-8.11.1').exists():
        with zipfile.ZipFile(gradle_zip) as z:
            z.extractall(TOOLS)
    records.append({'package': 'gradle-8.11.1', 'url': gradle_url, 'sha256': gradle_hash})
    nv_url = 'https://raw.githubusercontent.com/FFmpeg/nv-codec-headers/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h'
    download(nv_url, TOOLS / 'nvcodec' / 'nvEncodeAPI.h', '4fe4094541ef0f8a13249d97a8692dc5f835a6e9dd42eeadb3e2f7321d54dc7e')
    records.append({'package': 'nv-codec-headers-n13.0.19.0', 'url': nv_url,
                    'sha256': hashlib.sha256((TOOLS / 'nvcodec' / 'nvEncodeAPI.h').read_bytes()).hexdigest()})
    (TOOLS / 'dependencies.json').write_text(json.dumps(records, indent=2))
    print('Build dependencies ready', flush=True)

if __name__ == '__main__':
    main()
