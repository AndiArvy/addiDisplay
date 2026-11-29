"""Fetch pinned build dependencies into the workspace from their publishers."""
from pathlib import Path
import hashlib
import json
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / '.tools'

ANDROID_PACKAGES = (
    ('platforms;android-35', 'platform-35_r02.zip',
     '0988cacad01b38a18a47bac14a0695f246bc76c1b06c0eeb8eb0dc825ab0c8e0'),
    ('build-tools;35.0.0', 'build-tools_r35_windows.zip',
     '5753c679a1b90bcf6fbc9945a2ce39dfb9e74f1df0831a1e1866ae5b594326f0'),
    ('platform-tools', 'platform-tools_r37.0.1-win.zip',
     '45f4d63113e895ebde0c90f194099a4676b6ac653bd28d54314a9e022bbc1a99'),
)

def verify(path, digest):
    checksum = hashlib.sha256()
    with path.open('rb') as source:
        while block := source.read(1024 * 1024):
            checksum.update(block)
    if checksum.hexdigest() != digest:
        raise RuntimeError(f'Checksum mismatch: {path}')

def download(url, destination, digest):
    if destination.exists():
        verify(destination, digest)
        return
    destination.parent.mkdir(parents=True, exist_ok=True)
    print('Downloading', url, flush=True)
    temporary = destination.with_suffix('.partial')
    with urllib.request.urlopen(url, timeout=60) as source, temporary.open('wb') as target:
        while block := source.read(1024 * 1024):
            target.write(block)
    verify(temporary, digest)
    temporary.replace(destination)

def extract_android(archive, destination):
    with zipfile.ZipFile(archive) as z:
        for member in z.infolist():
            parts = Path(member.filename).parts
            if len(parts) < 2 or member.is_dir():
                continue
            output = destination.joinpath(*parts[1:])
            if not output.resolve().is_relative_to(destination.resolve()):
                raise RuntimeError('Unsafe archive path')
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_bytes(z.read(member))

def main():
    TOOLS.mkdir(exist_ok=True)
    records = []
    for name, filename, digest in ANDROID_PACKAGES:
        url = 'https://dl.google.com/android/repository/' + filename
        archive = TOOLS / 'downloads' / filename
        download(url, archive, digest)
        destination = TOOLS / 'android-sdk' / Path(name.replace(';', '/'))
        if not destination.exists():
            print('Extracting', name, flush=True)
            extract_android(archive, destination)
        records.append({'package': name, 'url': url, 'sha256': digest})

    gradle_url = 'https://services.gradle.org/distributions/gradle-8.11.1-bin.zip'
    gradle_hash = 'f397b287023acdba1e9f6fc5ea72d22dd63669d59ed4a289a29b1a76eee151c6'
    gradle_zip = TOOLS / 'downloads' / 'gradle-8.11.1-bin.zip'
    download(gradle_url, gradle_zip, gradle_hash)
    if not (TOOLS / 'gradle-8.11.1').exists():
        with zipfile.ZipFile(gradle_zip) as z:
            z.extractall(TOOLS)
    records.append({'package': 'gradle-8.11.1', 'url': gradle_url, 'sha256': gradle_hash})

    nv_url = 'https://raw.githubusercontent.com/FFmpeg/nv-codec-headers/n13.0.19.0/include/ffnvcodec/nvEncodeAPI.h'
    nv_hash = '4fe4094541ef0f8a13249d97a8692dc5f835a6e9dd42eeadb3e2f7321d54dc7e'
    download(nv_url, TOOLS / 'nvcodec' / 'nvEncodeAPI.h', nv_hash)
    records.append({'package': 'nv-codec-headers-n13.0.19.0', 'url': nv_url, 'sha256': nv_hash})

    (TOOLS / 'dependencies.json').write_text(json.dumps(records, indent=2), encoding='utf-8')
    print('Build dependencies ready', flush=True)

if __name__ == '__main__':
    main()
