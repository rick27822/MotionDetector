#!/usr/bin/env python3
"""Prepare the verified YOLOv8n-pose CPU resources for this arm64 Mac checkout."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[2]
WEIGHTS_URL = 'https://github.com/ultralytics/assets/releases/download/v8.3.0/yolov8n-pose.pt'
WEIGHTS_SHA = 'c6fa93dd1ee4a2c18c900a45c1d864a1c6f7aba75d84f91648a30b7fb641d212'
WHEEL_NAME = 'onnxruntime-1.20.1-cp312-cp312-macosx_13_0_universal2.whl'
WHEEL_URL = 'https://files.pythonhosted.org/packages/e5/39/9335e0874f68f7d27103cbffc0e235e32e26759202df6085716375c078bb/' + WHEEL_NAME
WHEEL_SHA = '22b0655e2bf4f2161d52706e31f517a0e54939dc393e92577df51808a7edc8c9'
IMAGE_URL = 'https://raw.githubusercontent.com/ultralytics/assets/main/im/bus.jpg'
IMAGE_SHA = 'c02019c4979c191eb739ddd944445ef408dad5679acab6fd520ef9d434bfbc63'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def obtain(url, target, expected, offline):
    if target.is_file() and digest(target) == expected:
        return
    if offline:
        raise SystemExit(f'Missing or mismatched cached resource: {target}')
    temporary = target.with_name(target.name + '.download')
    subprocess.run(['curl', '-L', '--fail', '--retry', '2', '--max-time', '180', url, '-o', str(temporary)], check=True)
    if digest(temporary) != expected:
        raise SystemExit(f'Resource checksum mismatch; retained for inspection: {temporary}')
    temporary.replace(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--python', default=sys.executable, help='Python 3.12 executable for the export environment')
    parser.add_argument('--skip-install', action='store_true')
    parser.add_argument('--offline', action='store_true', help='Use previously verified cached downloads only')
    parser.add_argument('--force-export', action='store_true')
    args = parser.parse_args()
    if platform.system() != 'Darwin' or platform.machine() != 'arm64':
        raise SystemExit('This resource recipe is verified for macOS arm64 only; use the matching runtime on another platform.')
    resources = ROOT / 'output/pose-resources'
    for name in ['downloads', 'models', 'runtime/lib', 'validation']:
        (resources / name).mkdir(parents=True, exist_ok=True)
    python = ROOT / 'output/pose-tools/bin/python'
    if not python.is_file():
        subprocess.run([args.python, '-m', 'venv', str(python.parents[1])], check=True)
    version = subprocess.check_output([str(python), '-c', 'import sys; print(f"{sys.version_info.major}.{sys.version_info.minor}")'], text=True).strip()
    if version != '3.12':
        raise SystemExit('Please recreate output/pose-tools with Python 3.12 for this pinned runtime recipe.')
    if not args.skip_install:
        if args.offline:
            raise SystemExit('Offline mode requires --skip-install and an already prepared export environment.')
        subprocess.run([str(python), '-m', 'pip', 'install', '--only-binary=:all:', '-r', str(Path(__file__).with_name('pose-requirements.txt'))], check=True)
    weights = resources / 'downloads/yolov8n-pose.pt'
    wheel = resources / 'downloads' / WHEEL_NAME
    image = resources / 'validation/bus.jpg'
    for url, path, expected in [(WEIGHTS_URL, weights, WEIGHTS_SHA), (WHEEL_URL, wheel, WHEEL_SHA), (IMAGE_URL, image, IMAGE_SHA)]:
        obtain(url, path, expected, args.offline)
    with zipfile.ZipFile(wheel) as archive:
        for source, target in [('onnxruntime/capi/libonnxruntime.1.20.1.dylib', 'runtime/lib/libonnxruntime.1.20.1.dylib'),
                               ('onnxruntime/LICENSE', 'runtime/LICENSE'), ('onnxruntime/ThirdPartyNotices.txt', 'runtime/ThirdPartyNotices.txt')]:
            (resources / target).write_bytes(archive.read(source))
    alias = resources / 'runtime/lib/libonnxruntime.dylib'
    if alias.is_symlink() or alias.exists():
        alias.unlink()
    alias.symlink_to('libonnxruntime.1.20.1.dylib')
    env = dict(os.environ, YOLO_CONFIG_DIR=str(ROOT / 'output/pose-tools-config'),
               MPLCONFIGDIR=str(ROOT / 'output/matplotlib-cache'), XDG_CACHE_HOME=str(ROOT / 'output/pose-cache'))
    model = resources / 'models/yolov8n-pose.onnx'
    if args.force_export or not model.is_file():
        code = '''import sys
from ultralytics import YOLO
YOLO(sys.argv[1]).export(format='onnx',imgsz=640,batch=1,dynamic=False,simplify=False,opset=17,half=False,device='cpu',nms=False)
'''
        subprocess.run([str(python), '-c', code, str(weights)], env=env, check=True)
        shutil.copy2(weights.with_suffix('.onnx'), model)
    code = '''import sys, json, onnx, onnxruntime as ort, cv2, importlib.metadata as md
from pathlib import Path
root=Path(sys.argv[1]); model=root/'models/yolov8n-pose.onnx'
onnx.checker.check_model(str(model))
s=ort.InferenceSession(str(model),providers=['CPUExecutionProvider'])
assert s.get_inputs()[0].shape==[1,3,640,640] and s.get_inputs()[0].type=='tensor(float)'
assert s.get_outputs()[0].shape==[1,56,8400] and s.get_outputs()[0].type=='tensor(float)'
image=cv2.imread(str(root/'validation/bus.jpg')); assert image is not None
cv2.imwrite(str(root/'validation/bus.png'),image)
clip=root/'validation/public-photo.mp4'
if not clip.is_file():
    h,w=image.shape[:2]
    writer=cv2.VideoWriter(str(clip),cv2.VideoWriter_fourcc(*'mp4v'),5,(w,h))
    assert writer.isOpened()
    for _ in range(300): writer.write(image)
    writer.release()
license=next(p for p in md.files('ultralytics') if str(p).endswith('.dist-info/LICENSE'))
(root/'MODEL-LICENSE.txt').write_bytes(Path(md.distribution('ultralytics').locate_file(license)).read_bytes())
versions={n:md.version(n) for n in ['torch','torchvision','ultralytics','onnx','onnxruntime','numpy']}
print(json.dumps(versions))
'''
    versions = json.loads(subprocess.check_output([str(python), '-c', code, str(resources)], env=env, text=True).strip().splitlines()[-1])
    manifest = {'model': 'YOLOv8n-pose', 'license': 'AGPL-3.0 (Ultralytics)', 'weightsUrl': WEIGHTS_URL,
                'weightsSha256': WEIGHTS_SHA, 'modelSha256': digest(model), 'runtimeVersion': '1.20.1',
                'runtimeWheelUrl': WHEEL_URL, 'runtimeWheelSha256': WHEEL_SHA,
                'runtimeSha256': digest(resources / 'runtime/lib/libonnxruntime.1.20.1.dylib'),
                'export': {'imgsz':640, 'batch':1, 'dynamic':False, 'simplify':False, 'opset':17, 'half':False, 'nms':False},
                'input': [1,3,640,640], 'output': [1,56,8400], 'platform':'macOS arm64 CPU',
                'tools':versions, 'publicValidationImageUrl':IMAGE_URL, 'publicValidationImageSha256':IMAGE_SHA}
    (resources / 'manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n')
    print('Verified pose resources ready:', resources)
    print('Model:', model)
    print('Runtime:', alias)


if __name__ == '__main__':
    main()
