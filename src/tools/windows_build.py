"""Windows launchers for local builds only. No device or serial operations."""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from package_usb import package
from version_manager import build_number, read_manifest

ROOT = Path(__file__).resolve().parents[2]
SDK = '5.5.4'


def info(text):
    print(text, flush=True)


def run(*args, env=None, capture=False):
    result = subprocess.run(args, cwd=ROOT, env=env, check=True,
                            stdout=subprocess.PIPE if capture else None,
                            text=capture, encoding='utf-8' if capture else None)
    return result.stdout.strip() if capture else None


def check_project(root, target):
    if re.search(r'\s|[()]', str(root)):
        raise ValueError(r'工程路径含空格或括号。请把源码完整解压到 D:\msp 等简短路径。')
    for name in ('CMakeLists.txt', 'partitions.csv', 'src/config/edition.txt',
                 'src/tools/requirements-fonts.txt', 'src/main/app_main.c'):
        if not (root / name).is_file():
            raise ValueError(f'缺少 {name}，请重新完整解压 main 源码包。')
    if (root / 'src/config/edition.txt').read_text('utf8').strip() != 'all':
        raise ValueError('此脚本仅用于公开的融合版工程。')
    if target and target != 'esp32s3':
        raise ValueError(f'当前终端指定了 {target}，请打开未指定其他芯片的 ESP-IDF 终端。')
    cfg = root / 'sdkconfig'
    if cfg.exists():
        text = cfg.read_text('utf8')
        for key, expected in [('IDF_TARGET', 'esp32s3'), ('ESPTOOLPY_FLASHSIZE', '16MB')]:
            match = re.search(rf'^CONFIG_{key}="([^"]+)"', text, re.M)
            if match and match[1] != expected:
                raise ValueError(f'sdkconfig 中 {key} 与 {expected} 不符。请保留旧工程，在新解压目录重试。')
    return read_manifest(root)['version']


def check_idf():
    idf = Path(os.environ['IDF_PATH']) / 'tools/idf.py'
    venv = Path(os.environ['IDF_PYTHON_ENV_PATH']).resolve()
    if not idf.is_file() or Path(sys.prefix).resolve() != venv or sys.prefix == sys.base_prefix:
        raise ValueError('未进入 ESP-IDF 虚拟环境。请打开 ESP-IDF PowerShell 5.5.4 后重试。')
    if sys.version_info < (3, 10):
        raise ValueError('请使用带 Python 3.11 的 ESP-IDF 5.5.4 环境。')
    version = run(sys.executable, idf, '--version', capture=True)
    if not re.search(r'(?m)^ESP-IDF v?5\.5\.4(?:$|[-\s])', version):
        raise ValueError(f'当前版本为 {version}，请切换到 ESP-IDF {SDK}。')
    info(f'[OK] ESP-IDF {SDK}   Python {sys.version.split()[0]}   {sys.executable}')
    for tool in ('git', 'cmake', 'ninja', 'xtensa-esp32s3-elf-gcc'):
        if not shutil.which(tool):
            raise ValueError(f'找不到 {tool}，请通过乐鑫安装器补齐 ESP32-S3 工具链。')
    cmake = run('cmake', '--version', capture=True).splitlines()[0]
    if tuple(map(int, cmake.split()[2].split('.')[:2])) < (3, 19):
        raise ValueError('请使用 ESP-IDF 终端自带的 CMake 3.19 或更新版本。')
    run(sys.executable, '-m', 'pip', '--version', capture=True)
    info(f'[OK] {cmake}   Git / Ninja / ESP32-S3 GCC / pip')
    return idf


def fonts_env(root, install):
    requirements = root / 'src/tools/requirements-fonts.txt'
    digest = hashlib.sha256(requirements.read_bytes()).hexdigest()[:12]
    cache = root / 'output/python' / f'{sys.implementation.cache_tag}-{digest}'
    env = os.environ.copy()
    # Probe with the same interpreter and search path as the build subprocess.
    probe = (
        "import sys, pathlib, importlib.metadata as m\n"
        "from PIL import Image, ImageFont\n"
        "from fontTools import subset\n"
        "for line in pathlib.Path(sys.argv[1]).read_text('utf8').splitlines():\n"
        "    if line and not line.startswith('#'):\n"
        "        name, pin = line.split('==')\n"
        "        if m.version(name) != pin: sys.exit(1)\n"
    )
    def ready():
        return subprocess.run([sys.executable, '-B', '-c', probe, requirements], env=env,
                              cwd=root, capture_output=True).returncode == 0
    if cache.is_dir():
        env['PYTHONPATH'] = str(cache)
    if ready():
        info('[OK] Pillow / fontTools 版本与工程要求一致。')
        return env
    if not install:
        info('[待安装] 字库工具缺失或版本不同。编译或打包时会自动安装到工程的 output 目录。')
        return None
    if cache.exists():
        raise ValueError(f'字库工具缓存不完整。请将该目录移到工程外再试：{cache}')
    info('[准备] 首次补齐字库工具，需要联网。不会修改全局 Python 或 ESP-IDF 环境。')
    cache.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=cache.parent) as temp:
        dest = Path(temp) / 'packages'
        # Both pinned wheels are standalone. Keep unrelated packages in the
        # user's IDF environment outside this project's dependency resolution.
        run(sys.executable, '-m', 'pip', 'install', '--no-input', '--disable-pip-version-check', '--no-deps',
            '--target', dest, '-r', requirements, env=env)
        env['PYTHONPATH'] = str(dest)
        if not ready():
            raise ValueError('字库工具安装失败，请查看 docs/RELEASE.md 的常见编译问题。')
        dest.rename(cache)
    env['PYTHONPATH'] = str(cache)
    return env


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('check', 'build', 'package'))
    action = parser.parse_args().action
    info(f'MiaooAim  |  {ROOT}')
    version = check_project(ROOT, os.getenv('IDF_TARGET'))
    info(f'[OK] 融合版 v{version}   构建号 {build_number(version, "community")}   ESP32-S3 / 16 MiB')
    idf = check_idf()
    env = fonts_env(ROOT, action != 'check')
    if action == 'check':
        info('工具链检查完成。首次编译还需要联网下载组件和字体。未连接设备。')
        return
    info('[编译] 请等到窗口显示完成，首次构建需要下载资源。')
    run(sys.executable, idf, 'build', env=env)
    build = ROOT / 'build'
    meta = json.loads((build / 'project_description.json').read_text('utf8'))
    app = build / 'epaper_uploader.bin'
    if (meta['project_version'] != version or meta['target'] != 'esp32s3'
            or Path(meta['project_path']).resolve() != ROOT or not app.is_file()):
        raise ValueError('编译结果与当前版本或目录不符，请在新解压的工程中重试。')
    info(f'[完成] 应用分段：{app}\n请勿把这个分段单独写到 0x0。')
    if action == 'package':
        dest = ROOT / 'output/usb' / datetime.now().strftime('%Y%m%d-%H%M%S-%f')
        result = package(ROOT, build, dest)
        info(f'[完成] 16 MiB 全量固件：{dest / result["file"]}')
        info(f'校验清单：{dest / "SHA256SUMS"}\nSHA-256: {result["sha256"]}')
        info('全量写入会清空设备数据。请先备份，勿把全量固件用于 OTA。')
    info('本次仅在电脑上生成文件，没有烧录设备。')


if __name__ == '__main__':
    try:
        main()
    except subprocess.CalledProcessError as exc:
        sys.exit(f'[失败] 命令 {Path(exc.cmd[0]).name} 退出码 {exc.returncode}。请向上找第一条错误，参阅 docs/RELEASE.md。')
    except (KeyError, OSError, ValueError, TypeError, subprocess.TimeoutExpired) as exc:
        sys.exit(f'[失败] {exc}\n请参阅 docs/RELEASE.md。')
