from pathlib import Path
import json, subprocess, sys, tempfile
script=Path(__file__).resolve().parents[1]/"python/examples/demo_algorithm/main.py"
with tempfile.TemporaryDirectory() as directory:
    sample=Path(directory)/'测试 文件.bin'
    sample.write_bytes(bytes(range(10)))
    for payload,code in [(b'{',2),(b'{"sample_size":0}',2),(json.dumps(dict(sample_size=7,input=str(sample))).encode(),0)]:
        p=subprocess.run([sys.executable,'-I','-B','-X','utf8',script],input=payload,cwd=directory,capture_output=True,timeout=10)
        assert p.returncode==code,p.stderr
        events=[json.loads(line) for line in p.stdout.splitlines()]
        if code:
            assert events[-1]['type']=='error'
        else:
            assert [e['value'] for e in events if e['type']=='progress']==list(range(10,101,10))
            assert json.loads((Path(directory)/'result.json').read_bytes())==dict(count=7,total=21,mean=3)
            assert '统计' in events[0]['message']
