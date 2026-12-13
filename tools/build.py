#!/usr/bin/env python3
import argparse
import gzip
import hashlib
import io
import plistlib
import shutil
import struct
import subprocess
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = 'com.ning.neteaserecommendonly'
VERSION = '0.1.2'
NAME = 'NeteaseRecommendOnly'
MIN_IOS = '15.0'
DYNAMIC = 'Library/MobileSubstrate/DynamicLibraries'


def run(*args):
    print('+', ' '.join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), check=True)


def parent_directories(entries):
    result = {''}
    for name in entries:
        parts = name.split('/')
        if any(part in ('', '.', '..') for part in parts):
            raise ValueError('Invalid archive path: ' + name)
        result.update('/'.join(parts[:i]) for i in range(1, len(parts)))
    if result.intersection(entries):
        raise ValueError('A payload file is also a directory')
    return sorted(result, key=lambda x: (x.count('/') + bool(x), x))


def tar_gz(entries):
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.USTAR_FORMAT) as tar:
        for directory in parent_directories(entries):
            info = tarfile.TarInfo('./' + directory if directory else '.')
            info.type = tarfile.DIRTYPE
            info.mode = 0o755
            info.mtime = 0
            info.uname = info.gname = 'root'
            tar.addfile(info)
        for name, (data, mode) in sorted(entries.items()):
            info = tarfile.TarInfo('./' + name)
            info.size = len(data)
            info.mode = mode
            info.mtime = 0
            info.uname = info.gname = 'root'
            tar.addfile(info, io.BytesIO(data))
    return gzip.compress(raw.getvalue(), compresslevel=9, mtime=0)


def ar_pack(entries):
    out = bytearray(b'!<arch>\n')
    for name, data in entries:
        header = f'{name + "/":16s}{0:<12d}{0:<6d}{0:<6d}{0o100644:<8o}{len(data):<10d}`\n'.encode('ascii')
        assert len(header) == 60
        out.extend(header)
        out.extend(data)
        if len(data) & 1:
            out.extend(b'\n')
    return bytes(out)


def verify_macho(data, arch):
    assert len(data) >= 32
    magic, cpu, subtype, filetype, ncmds, sizeofcmds, _, _ = struct.unpack_from('<8I', data)
    expected_subtype = 0x80000002 if arch == 'arm64e' else 0
    assert magic == 0xFEEDFACF and cpu == 0x0100000C and filetype == 6
    assert subtype == expected_subtype, hex(subtype)
    offset = 32
    has_signature = False
    for _ in range(ncmds):
        command, size = struct.unpack_from('<2I', data, offset)
        assert size >= 8 and offset + size <= 32 + sizeofcmds
        if command == 0x1D:
            sigoff, sigsize = struct.unpack_from('<2I', data, offset + 8)
            assert sigoff + sigsize <= len(data)
            has_signature = True
        offset += size
    assert offset == 32 + sizeofcmds and has_signature


def verify_deb(path, arch, expected_payload, work):
    blob = path.read_bytes()
    assert blob.startswith(b'!<arch>\n')
    pos, members = 8, {}
    while pos < len(blob):
        header = blob[pos:pos + 60]
        assert len(header) == 60 and header[-2:] == b'`\n'
        name = header[:16].decode('ascii').strip().removesuffix('/')
        size = int(header[48:58])
        assert name not in members and pos + 60 + size <= len(blob)
        members[name] = blob[pos + 60:pos + 60 + size]
        pos += 60 + size + (size & 1)
    assert pos == len(blob) and list(members) == ['debian-binary', 'control.tar.gz', 'data.tar.gz']
    assert members['debian-binary'] == b'2.0\n'
    with tarfile.open(fileobj=io.BytesIO(members['control.tar.gz']), mode='r:gz') as tar:
        control = tar.extractfile('./control').read().decode()
        assert f'Package: {PKG}\n' in control
        assert f'Architecture: iphoneos-{arch}\n' in control
        assert f'Version: {VERSION}\n' in control
    with tarfile.open(fileobj=io.BytesIO(members['data.tar.gz']), mode='r:gz') as tar:
        files = {m.name[2:]: m for m in tar if m.isfile()}
        assert set(files) == set(expected_payload)
        for name, (expected, mode) in expected_payload.items():
            member = files[name]
            assert member.mode == mode
            content = tar.extractfile(member).read()
            assert content == expected
            if name.endswith('.dylib'):
                verify_macho(content, arch)
                verify_path = work / 'verify.dylib'
                verify_path.write_bytes(content)
                run('codesign', '--verify', '--strict', '--verbose=2', verify_path)
    return {'file': path.name, 'size': len(blob), 'sha256': hashlib.sha256(blob).hexdigest(), 'arch': arch}


def build(arch, sdk):
    roothide = arch == 'arm64e'
    out = ROOT / 'build' / arch
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    (ROOT / 'dist').mkdir(exist_ok=True)
    dylib = out / (NAME + '.dylib')
    prefix = '@loader_path/.jbroot/' if roothide else '/var/jb/'
    install_name = prefix + DYNAMIC + '/' + NAME + '.dylib'
    target = f'{arch}-apple-ios{MIN_IOS}'
    run('xcrun', '--sdk', 'iphoneos', 'clang', '-target', target, '-isysroot', sdk,
        '-O2', '-fobjc-arc', '-fblocks', '-Wall', '-Wextra', '-Werror',
        '-fvisibility=hidden', '-dynamiclib', ROOT / 'Sources' / (NAME + '.m'),
        '-framework', 'Foundation', '-framework', 'UIKit', '-framework', 'CoreGraphics', '-framework', 'QuartzCore',
        '-Wl,-install_name,' + install_name, '-Wl,-dead_strip', '-o', dylib)
    run('codesign', '--force', '--sign', '-', '--timestamp=none', dylib)
    dylib_data = dylib.read_bytes()
    verify_macho(dylib_data, arch)

    root_prefix = '' if roothide else 'var/jb/'
    dynamic_dir = root_prefix + DYNAMIC
    filter_data = plistlib.dumps({'Filter': {'Bundles': ['com.netease.cloudmusic']}}, fmt=plistlib.FMT_XML)
    payload = {
        dynamic_dir + '/' + NAME + '.dylib': (dylib_data, 0o755),
        dynamic_dir + '/' + NAME + '.plist': (filter_data, 0o644),
    }
    control = (ROOT / 'control').read_text()
    control = control.replace('Architecture: iphoneos-arm64e', 'Architecture: iphoneos-' + arch)
    assert f'Architecture: iphoneos-{arch}\n' in control
    installed = (sum(len(data) for data, _ in payload.values()) + 1023) // 1024
    control = control.rstrip() + f'\nInstalled-Size: {installed}\n'
    package = ar_pack([
        ('debian-binary', b'2.0\n'),
        ('control.tar.gz', tar_gz({'control': (control.encode(), 0o644)})),
        ('data.tar.gz', tar_gz(payload)),
    ])
    filename = f'{PKG}_{VERSION}_iphoneos-{arch}.deb'
    package_path = out / filename
    package_path.write_bytes(package)
    result = verify_deb(package_path, arch, payload, out)
    shutil.copyfile(package_path, ROOT / 'dist' / filename)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--targets', choices=('roothide', 'rootless', 'both'), default='both')
    args = parser.parse_args()
    if __import__('platform').system() != 'Darwin':
        raise SystemExit('Package build requires macOS and the Xcode iPhoneOS SDK.')
    sdk = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip()
    variants = {'roothide': ['arm64e'], 'rootless': ['arm64'], 'both': ['arm64', 'arm64e']}[args.targets]
    result = [build(arch, sdk) for arch in variants]
    (ROOT / 'dist' / 'verification.json').write_text(__import__('json').dumps(result, indent=2) + '\n')
    for row in result:
        print('PACKAGE_OK', row['file'], row['size'], row['sha256'], row['arch'])


if __name__ == '__main__':
    main()
