from pathlib import Path
from datetime import datetime
from zoneinfo import ZoneInfo
import subprocess, tempfile, hashlib, struct, zipfile, shutil, os
from subprocess import run
root=Path.cwd()
def check(cmd, path, expected=0,env=None):
    proc=run(cmd,cwd=path,env=env,capture_output=True,text=True)
    if proc.returncode!=expected:
        raise Exception((proc.returncode,proc.stdout,proc.stderr))
    return proc.stdout + (proc.stderr if expected else "")
with tempfile.TemporaryDirectory() as td:
    t=Path(td)
    (t/'tools').mkdir()
    (t/'tools/ak3-core.sh').write_text('''
AKHOME="$PWD"
BOOTIMG="$PWD/boot.img"
SLOT="$TEST_SLOT"
BLOCK="$PWD/$TEST_BLOCK"
abort() { echo "abort: $1"; exit 1; }
split_boot() { echo SPLIT; }
flash_boot() { echo FLASH; }
''')
    (t/'boot_a').touch()
    (t/'boot_b').touch()
    data=b'mock test image only'
    (t/'Image').write_bytes(data)
    (t/'Image.sha256').write_text(hashlib.sha256(data).hexdigest()+'  Image\n')
    src=(root/'positron/anykernel.sh').read_text()
    assert src.count('[ -b "$BLOCK" ]')==1
    (t/'test.sh').write_text(src.replace('[ -b "$BLOCK" ]','[ -f "$BLOCK" ]'))
    for slot,partition,version,corrupt,reason in [
        ('_a','boot_a',3,False,None),('_b','boot_b',3,False,None),
        ('_a','boot_b',3,False,'active boot'),('','boot_a',3,False,'active boot'),
        ('_a','vendor_boot_a',3,False,'active boot'),('_b','boot_b',4,False,'header v3'),
        ('_b','boot_b',3,True,'checksum failed'),('_a','boot_a',0,False,'Unexpected')]:
        (t/'boot.img').write_bytes((b'ANDROID!' if version else b'BADIMAGE')+bytes(32)+struct.pack('<I',version))
        (t/'Image').write_bytes(data if not corrupt else data+b'x')
        out=check(['dash','test.sh'],t,int(bool(reason)),{**os.environ,"TEST_SLOT":slot,"TEST_BLOCK":partition})
        if reason:
            assert reason in out and 'FLASH' not in out, out
        else: assert 'FLASH' in out and 'SPLIT' in out, out
        print('PASS',slot,partition,version,reason or 'mock install')
    target=t/'positron'
    target.mkdir()
    shutil.copy(root/'positron/anykernel.sh',target)
    ak=t/'test-ak'
    ak.mkdir()
    for f in ['LICENSE','META-INF/com/google/android/update-binary','META-INF/com/google/android/updater-script','tools/busybox','tools/magiskboot','tools/ak3-core.sh']:
        (ak/f).parent.mkdir(parents=True,exist_ok=True)
        (ak/f).write_text('fixture only')
    for args in [['init','-q'],['add','.'],['-c','user.name=Fixture','-c','user.email=fixture@example.invalid','commit','-qm','fixtures']]:
        check(['git']+args,ak)
    rev=check(['git','rev-parse','HEAD'],ak).strip()
    (target/'package.sh').write_text((root/'positron/package.sh').read_text().replace('41f04bdb4ee30a44e429c2c1131d5e8bb32b15f1',rev))
    image=t/'out/arch/arm64/boot/Image'
    image.parent.mkdir(parents=True)
    image.write_bytes(b'X'*2100000)
    cmd=['bash','positron/package.sh',str(ak)]
    check(['git','init','-q'], t)
    check(['git','-c','user.name=Fixture','-c','user.email=fixture@example.invalid',
           'commit','--allow-empty','-qm','fixture'], t)
    (t/'dist').mkdir()
    versions = t/'dist/versions.txt'
    versions.write_text(check(['git','rev-parse','HEAD'], t))
    def stamp():
        files = (image, target/'anykernel.sh')
        (t/'dist/verified-image.sha256').write_text(''.join(
            hashlib.sha256(p.read_bytes()).hexdigest() + '\n' for p in files))
    stamp()
    assert 'Invalid arm64 Image' in check(cmd,t,1)
    print('PASS invalid Image rejected')
    image.write_bytes(bytes(56)+b'ARM\x64'+bytes(2100000))
    check(cmd,t,1)
    stamp()
    ist = ZoneInfo('Asia/Kolkata')
    before = datetime.now(ist).strftime('%d-%m-%y')
    check(cmd,t)
    after = datetime.now(ist).strftime('%d-%m-%y')
    archives = list((t/'dist').glob('*.zip'))
    assert len(archives) == 1, archives
    archive = archives[0]
    assert archive.name in {f'Positron-KSUNext-SUSFS-veux_{day}.zip'
                            for day in (before, after)}, archive.name
    with zipfile.ZipFile(archive) as z:
        assert z.read('Image')==image.read_bytes()
        assert z.read('anykernel.sh')== (root/'positron/anykernel.sh').read_bytes()
        assert z.testzip()==None
    check(['sha256sum','-c',archive.name+'.sha256'],t/'dist')
    print('PASS package layout, kernel bytes and SHA-256 on synthetic fixtures')

    saved = archive.read_bytes()
    import fcntl
    with (t/'dist/.build.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        assert 'already in progress' in check(cmd,t,1)
    print('PASS concurrent packaging rejected')
    versions.write_text('stale\n')
    assert 'Build revision changed' in check(cmd,t,1)
    versions.write_text(check(['git','rev-parse','HEAD'], t))
    image.write_bytes(image.read_bytes()+b'x')
    check(cmd,t,1)
    stamp()
    (target/'anykernel.sh').write_text('exit 1')
    check(cmd,t,1)
    assert archive.read_bytes() == saved
    print('PASS stale revision, changed image and modified installer rejected')
