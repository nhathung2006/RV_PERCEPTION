"""Build and exercise portable C++ code; no camera, RKNN runtime, or robot required."""
import argparse
import importlib.util
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def run(args, **kwargs):
    try:
        return subprocess.run([str(x) for x in args], check=True, **kwargs)
    except subprocess.CalledProcessError as error:
        if error.stdout:
            print(error.stdout, end='', flush=True)
        if error.stderr:
            print(error.stderr, end='', file=sys.stderr, flush=True)
        raise


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build/host-direct')
    args = parser.parse_args()
    if os.name == 'nt' and Path(args.cxx).is_file():
        # MinGW's cc1plus and linker load their DLLs from the compiler's bin.
        os.environ['PATH'] = str(Path(args.cxx).resolve().parent) + os.pathsep + os.environ.get('PATH', '')
    build = args.build_dir.resolve()
    build.mkdir(parents=True, exist_ok=True)
    flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-pthread',
             '-I', ROOT / 'include', '-I', ROOT / 'third_party',
             '-I', ROOT / 'third_party/bytetrack', '-isystem', ROOT / 'third_party/eigen']
    objects = []
    sources = ['src/core/geometry.cpp', 'src/core/perception.cpp', 'src/core/output.cpp',
               'src/core/config.cpp', 'src/core/runtime_factory.cpp',
               'src/network/network_protocol.cpp', 'src/network/network_session.cpp', 'src/detector/yolo_decode.cpp',
               'src/detector/rknn_detector.cpp', 'src/tracker/lightfc_placeholder.cpp',
               'src/camera/camera_unavailable.cpp', 'src/tracker/bytetrack_tracker.cpp',
               'src/reid/person_crop.cpp', 'src/reid/osnet_rknn.cpp',
               'third_party/bytetrack/BYTETracker.cpp', 'third_party/bytetrack/STrack.cpp',
               'third_party/bytetrack/kalmanFilter.cpp', 'third_party/bytetrack/lapjv.cpp',
               'third_party/bytetrack/utils.cpp']
    test_suites = ['geometry', 'decoder', 'pipeline', 'config', 'bytetrack', 'reid_association', 'reid',
                   'network_protocol', 'network_session']
    apps = [('vision_replay', 'apps/vision_replay.cpp'), ('tracker_replay', 'apps/tracker_replay.cpp'),
            ('vision_stream', 'apps/vision_stream.cpp'), ('cpp_consumer', 'examples/cpp_consumer.cpp')]
    if sys.platform.startswith('linux'):
        sources.append('src/network/network_io.cpp')
        test_suites.append('network_io')
        apps.append(('vision_receive', 'apps/vision_receive.cpp'))
    inputs = []
    for directory in ('include','src','apps','tests','tools','examples','configs','scripts','third_party'):
        inputs.extend(p for p in (ROOT/directory).rglob('*') if p.is_file() and
                      '__pycache__' not in p.parts and (p.suffix in {'.cpp','.h','.hpp','.py','.json','.sh','.txt'} or
                                                      'eigen' in p.relative_to(ROOT).parts))
    verified_inputs={p.relative_to(ROOT).as_posix():hashlib.sha256(p.read_bytes()).hexdigest()
                     for p in sorted(inputs)}
    for source in sources:
        dest = build / (Path(source).stem + '.o')
        print('Building', source, flush=True)
        run([args.cxx, *flags, '-c', ROOT / source, '-o', dest])
        objects.append(dest)
    # Compile the actual SDK-facing implementation against its shipped RKNN header.
    # This is a syntax check, not a hardware test or a cross-build.
    run([args.cxx, *flags, '-DRVP_WITH_RKNN=1', '-I', ROOT / 'third_party/rknn',
         '-c', ROOT / 'src/detector/rknn_detector.cpp', '-o', build / 'rknn_sdk_syntax.o'])
    run([args.cxx, *flags, '-DRVP_WITH_RKNN=1', '-I', ROOT / 'third_party/rknn',
         '-c', ROOT / 'src/reid/osnet_rknn.cpp', '-o', build / 'osnet_sdk_syntax.o'])
    executables = {}
    for name, source in [('test_' + x, 'tests/test_' + x + '.cpp') for x in test_suites] + apps:
        exe = build / (name + ('.exe' if os.name == 'nt' else ''))
        static = ['-static'] if os.name == 'nt' else []
        run([args.cxx, *flags, *static, ROOT / source, *objects, '-o', exe])
        executables[name] = exe
    test_output = {}
    for name in test_suites:
        extra = [ROOT.as_posix()] if name == 'config' else []
        result = run([executables['test_' + name], *extra], capture_output=True, text=True)
        test_output[name] = result.stdout.strip()
        print(result.stdout.strip(), flush=True)
    abi_executable=build / ('test_osnet_backend.exe' if os.name=='nt' else 'test_osnet_backend')
    abi_sources=['tests/test_osnet_backend.cpp','src/reid/osnet_rknn.cpp',
                 'src/reid/person_crop.cpp','src/core/geometry.cpp']
    run([args.cxx,*flags,*(['-static'] if os.name=='nt' else []),'-DRVP_WITH_RKNN=1',
         '-I',ROOT/'third_party/rknn',*[ROOT/source for source in abi_sources],'-o',abi_executable])
    abi=run([abi_executable,build/'simulated_osnet.rknn'],capture_output=True,text=True)
    test_output['osnet_backend_simulated']=abi.stdout.strip()
    print(abi.stdout.strip(),flush=True)
    detector_abi_executable=build / ('test_detector_backend.exe' if os.name=='nt' else 'test_detector_backend')
    detector_abi_sources=['tests/test_detector_backend.cpp','src/detector/rknn_detector.cpp',
                          'src/detector/yolo_decode.cpp','src/core/geometry.cpp']
    run([args.cxx,*flags,*(['-static'] if os.name=='nt' else []),'-DRVP_WITH_RKNN=1',
         '-I',ROOT/'third_party/rknn',*[ROOT/source for source in detector_abi_sources],'-o',detector_abi_executable])
    detector_abi=run([detector_abi_executable,build/'simulated_detector.rknn'],capture_output=True,text=True)
    test_output['detector_backend_simulated']=detector_abi.stdout.strip()
    print(detector_abi.stdout.strip(),flush=True)
    replay = run([executables['vision_replay'], ROOT / 'tests/fixtures/recorded_detections.jsonl'],
                 capture_output=True, text=True)
    frames = [json.loads(line) for line in replay.stdout.splitlines()]
    assert len(frames) == 3
    assert frames[0]['objects'][0]['center'] == [0.3125, 5 / 12]
    assert frames[0]['objects'][0]['track_id'] is None
    assert frames[1]['objects'] == []
    assert frames[2]['objects'][0]['center'] == [0.5, 0.5]
    assert len(frames[2]['objects']) == 1
    assert all(f['mode'] == 'replay' for f in frames)
    tracking = run([executables['tracker_replay'], ROOT / 'tests/fixtures/tracking_detections.jsonl'],
                   capture_output=True, text=True)
    tracked = [json.loads(line) for line in tracking.stdout.splitlines()]
    assert len(tracked) == 6
    first_id = tracked[0]['objects'][0]['track_id']
    assert first_id is not None
    assert tracked[1]['objects'][0]['track_id'] == first_id
    assert tracked[2]['objects'][0]['status'] == 'lost'
    assert tracked[2]['objects'][0]['center'] is None
    assert tracked[3]['objects'][0]['track_id'] == first_id
    assert tracked[-1]['objects'][0]['track_id'] != first_id
    (build / 'tracking_output.jsonl').write_text(tracking.stdout, encoding='utf-8')
    (build / 'replay_output.jsonl').write_text(replay.stdout, encoding='utf-8')
    example = run([sys.executable, '-B', '-S', ROOT / 'examples/python_consumer.py'],
                  input=replay.stdout, capture_output=True, text=True)
    assert len(example.stdout.splitlines()) == 2
    spec = importlib.util.spec_from_file_location('rvp_consumer', ROOT / 'examples/python_consumer.py')
    consumer = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(consumer)
    invalid = frames[0]
    invalid['objects'][0]['center'] = [1.1, 0.5]
    try:
        list(consumer.objects_from_line(json.dumps(invalid)))
    except ValueError:
        pass
    else:
        raise AssertionError('consumer accepted out-of-range center')
    lightfc = json.loads((ROOT / 'configs/rv1106.json').read_text())
    lightfc['tracker']['backend'] = 'lightfc'
    lightfc_config = build / 'lightfc_unavailable.json'
    lightfc_config.write_text(json.dumps(lightfc))
    unavailable = subprocess.run([str(executables['vision_stream']), '--config', str(lightfc_config)],
                                 capture_output=True, text=True)
    assert unavailable.returncode != 0 and unavailable.stdout == ''
    assert 'LightFC backend is not implemented' in unavailable.stderr
    host_only = subprocess.run([str(executables['vision_stream']), '--config', str(ROOT / 'configs/rv1106.json')],
                              capture_output=True, text=True)
    assert host_only.returncode != 0 and 'has no RV1106 RKNN backend' in host_only.stderr
    assert host_only.stdout == ''
    help_result = run([executables['vision_stream'], '--help'], capture_output=True, text=True)
    assert 'normalized centers' in help_result.stdout
    if 'vision_receive' in executables:
        receive_help = run([executables['vision_receive'], '--help'], capture_output=True, text=True)
        assert 'RGB888' in receive_help.stdout
        receive_host_only = subprocess.run([str(executables['vision_receive']), '--config',
                                            str(ROOT / 'configs/rv1106.json')], capture_output=True, text=True)
        assert receive_host_only.returncode != 0 and 'has no RV1106 RKNN backend' in receive_host_only.stderr
        assert receive_host_only.stdout == '' and 'listening' not in receive_host_only.stderr
    run([executables['cpp_consumer']], capture_output=True, text=True)
    for relative, expected in verified_inputs.items():
        if hashlib.sha256((ROOT/relative).read_bytes()).hexdigest()!=expected:
            raise RuntimeError('Source changed during verification; rerun on frozen tree: '+relative)
    report = {'status': 'passed', 'cpp_unit_suites': test_output,
              'integration_checks': ['recorded pixel boxes to normalized centers', 'empty frame',
                                     'clipped/degenerate box', 'Python consumer reads JSONL',
                                     'invalid normalized center rejected', 'LightFC explicitly unavailable',
                                     'host build refuses fake RKNN inference', 'CLI help and C++ example'],
              'tracking_replay_checks': ['low-score rescue', 'lost center null', 'recovery before capture-time timeout',
                                         'new ID after timeout', 'skipped capture frame IDs'],
              'rknn_header_syntax_checked': True, 'camera_npu_tested': False,
              'osnet_rknn_header_syntax_checked': True, 'bytetrack_implemented': True,
              'arm_cross_compiled': False, 'lightfc_implemented': False,
              'verified_inputs': verified_inputs,
              'compiler': run([args.cxx, '--version'], capture_output=True, text=True).stdout.splitlines()[0]}
    (build / 'host_verification.json').write_text(json.dumps(report, indent=2) + '\n')
    summary={key:value for key,value in report.items() if key!='verified_inputs'}
    summary['verified_input_count']=len(verified_inputs)
    print(json.dumps(summary, indent=2), flush=True)


if __name__ == '__main__':
    main()
