"""Build and validate a local beta NSP with hbstore-tools on the release workstation."""
import json
from pathlib import Path
import zipfile

import hb2nsp

name = 'openpak-sd-inspector'
binary = 'switch/OpenPak-SD-Inspector/OpenPak-SD-Inspector.nro'
pkg = dict(name=name, binary=binary, title='OpenPak SD Inspector (Beta)',
           author='OpenPak', category='tool', license='AGPL-3.0-only',
           url='https://github.com/openpak/switch-patcher/tree/sd-inspector-0.1.0-beta/inspector',
           description='Offline, read-only Switch setup checks. Inspect Atmosphere, Hekate, '
                       'certificate overlays, Loader conflicts, hosts and emuMMC settings. '
                       'Select a check for advice. No uploads or automatic repairs. '
                       'Beta, awaiting physical Switch testing.')
assert hb2nsp.title_id(name) == '01feb0e073dd5000'
out = Path(hb2nsp.OUT)
out.mkdir(parents=True, exist_ok=True)
archive = out / 'OpenPak-SD-Inspector.zip'
with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED) as z:
    z.write(Path(__file__).with_name('OpenPak-SD-Inspector.nro'), binary)
tid = hb2nsp.build(name, [pkg], zsrc=str(archive))
path = out / (tid + '.json')
meta = json.loads(path.read_text())
meta['title']['distribution']['permission'] = 'AGPL-3.0-only, published by OpenPak'
path.write_text(json.dumps(meta, indent=2))
