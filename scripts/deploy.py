"""Resolve only the PE dependency closure of our installed executable and Qt plugins."""
import json, shutil, sys, csv, os
from pathlib import Path
import pefile

env=Path(sys.prefix)
sdk=env/'Library'
dest=Path('dist/MineVisionStudio_V2')
lic=dest/'LICENSES'
lic.mkdir(exist_ok=True)
owners={}
for file in (env/'conda-meta').glob('*.json'):
    m=json.loads(file.read_text(encoding='utf8'))
    for p in m['files']:
        if p.lower().endswith('.dll'):
            owners[Path(p).name.lower()]=m
pending=[dest/'MineVisionStudio.exe']
for plugin in ('platforms/qwindows','styles/qmodernwindowsstyle','imageformats/qjpeg','imageformats/qsvg','imageformats/qtiff','imageformats/qico'):
    f=sdk/'lib/qt6/plugins'/(plugin+'.dll')
    (dest/f.parent.name).mkdir(exist_ok=True)
    pending.append(Path(shutil.copy2(f,dest/f.parent.name)))
shutil.copy2(sdk/'share/qt6/translations/qtbase_zh_CN.qm',dest/'resources')
seen=set()
rows=[]
system=Path(os.environ['SystemRoot'])/'System32'
libs={p.name.lower():p for p in (sdk/'bin').glob('*.dll')}
while pending:
    f=pending.pop()
    key=f.name.lower()
    if key in seen: continue
    seen.add(key)
    if key.endswith('.dll'):
        m=owners.get(key,{})
        folder=env.parent.parent/'pkgs'/(m.get('name','')+'-'+m.get('version','')+'-'+m.get('build',''))/'info/licenses'
        if m.get('name')=='libfreetype6' and not folder.exists():
            folder=next((env.parent.parent/'pkgs').glob("freetype-"+m["version"]+"-*/info/licenses"))
        if folder.exists():
            shutil.copytree(folder,lic/m['name'],dirs_exist_ok=True)
        rows.append([f.name,m.get('name'),m.get('version'),m.get('license'),folder.exists()])
    with pefile.PE(str(f),fast_load=True) as pe:
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_IMPORT']])
        for dep in getattr(pe,'DIRECTORY_ENTRY_IMPORT',[]):
            name=dep.dll.decode().lower()
            if name in seen or name.startswith(('api-ms-','ext-ms-')): continue
            if name=='opengl32.dll': continue  # Use the OS OpenGL driver, not the Conda Mesa shim.
            if name in libs:
                pending.append(Path(shutil.copy2(libs[name],dest)))
            elif not (system/name).exists():
                raise RuntimeError((f.name,name))
with (lic/'dependencies.csv').open('w',newline='',encoding='utf-8-sig') as file:
    writer=csv.writer(file)
    writer.writerow(['DLL','package','version','license','package_notices'])
    writer.writerows(sorted(rows))
(dest/'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=.\n')
print(len(rows),'DLLs',set(row[1] for row in rows if not row[4]))
