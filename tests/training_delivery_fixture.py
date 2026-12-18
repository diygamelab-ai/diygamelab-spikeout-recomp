"""Loopback-only restart, archive, identity and exact receipt tests. Always close the server and child processes."""
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from pathlib import Path
import hashlib, io, json, os, shutil, socket, subprocess, sys, tempfile, threading, zipfile
stored={}
resume=False

requests = []
archives = []
reject = False
wrong = 'digest'
support_stored = {}
support_receipts = {}
support_interrupted = False
support_drop = False
support_reject = False
support_offsets = []
support_protocols = set()
support_verifying = set()
support_verified = set()
class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args): pass
    def do_GET(self):
        requests.append(('GET', self.path))
        if self.path.startswith(('/v2/reports/', '/v3/reports/')):
            return self.support(None)
        digest = self.headers['X-Replay-Hash']
        total = int(self.headers['X-Replay-Size'])
        # Deliberately claim complete for a different file; the client must retain its copy.
        receipt={'id':self.path.rsplit('/',1)[-1],'next':len(stored.get(self.path,b'')) if resume else (total if reject else 0),
                 'complete':reject,'identity':True,'digest':digest,'size':total}
        if reject:
            if wrong=='digest': receipt['digest']='b'*128
            elif wrong=='legacy': receipt.pop('digest');receipt.pop('size')
            elif wrong=='size': receipt['size']=total+1
            elif wrong=='id': receipt['id']='different'
            elif wrong=='fractional': receipt['next']=total-.5
            elif wrong=='complete': receipt['complete']=False
        self.reply(receipt)
    def do_POST(self):
        if self.path.startswith(('/v2/reports/', '/v3/reports/')):
            requests.append(('POST', self.path))
            return self.support(self.rfile)
        data = self.rfile.read(int(self.headers['Content-Length']))
        requests.append(('POST', self.path))
        if resume:
            offset=int(self.headers['X-Replay-Offset'])
            assert offset==len(stored.get(self.path,b''))
            stored[self.path]=stored.get(self.path,b'')+data
            if len(stored[self.path])<int(self.headers['X-Replay-Size']):
                return self.reply({'id':self.path.rsplit('/',1)[-1],'next':len(stored[self.path]),'complete':False,
                                   'digest':'b'*128,'size':int(self.headers['X-Replay-Size'])})
            data=stored[self.path]
        assert hashlib.blake2b(data).hexdigest() == self.headers['X-Replay-Hash']
        if int(self.headers['X-Replay-Offset'])==0:
            assert bytes.fromhex(self.headers['X-Replay-Network-Name']).decode()=='sender2'
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            solo=self.path.rsplit('/',1)[-1].startswith('solo-')
            assert set(archive.namelist()) == {'replay.inputs.locked','replay.state.locked','replay.txt'} | (set() if solo else {'replay.events.locked'})
            meta = archive.read('replay.txt').decode()
            assert ('Solo' in meta) if solo else ('1111111111111111' in meta and 'sender2' in meta and '"seat":1' in meta)
        archives.append(data)
        self.reply({'id': self.path.rsplit('/', 1)[-1], 'next': len(data), 'complete': True,
                    'digest': self.headers['X-Replay-Hash'], 'size': len(data)}, 201)
    def support(self, body):
        global support_interrupted
        v3=self.path.startswith('/v3/reports/')
        support_protocols.add(3 if v3 else 2)
        rid=self.path.rsplit('/',1)[-1]
        assert rid==self.headers['X-Report-Request']
        digest=self.headers['X-Report-Hash']; total=int(self.headers['X-Report-Size'])
        data=support_stored.get(rid,b'')
        receipt={'request':rid,'digest':digest,'size':total,'next':len(data),
                 'complete':rid in support_receipts,'number':23 if rid in support_receipts else 0}
        if support_reject:
            receipt.update(next=total,complete=True,number=23)
            if wrong=='digest': receipt['digest']='b'*128
            elif wrong=='legacy': receipt.pop('digest'); receipt.pop('size')
            elif wrong=='size': receipt['size']=total+1
            elif wrong=='id': receipt['request']='different'
            elif wrong=='fractional': receipt['next']=total-.5
            elif wrong=='complete': receipt['complete']='true'
            return self.reply(receipt)
        if body is None:
            if rid in support_verifying:
                support_verifying.remove(rid); support_verified.add(rid)
            return self.reply(receipt)
        offset=int(self.headers['X-Report-Offset']); count=int(self.headers['Content-Length'])
        assert offset==len(data) and 0<count<=8*1024*1024
        support_offsets.append((rid,offset))
        if support_drop and offset==8*1024*1024:
            body.read(max(1,count//2)); support_interrupted=True
            self.close_connection=True
            self.connection.shutdown(socket.SHUT_RDWR); self.connection.close()
            return
        part=body.read(count); assert len(part)==count
        data+=part; support_stored[rid]=data
        receipt['next']=len(data)
        if len(data)==total:
            assert hashlib.blake2b(data).hexdigest()==digest
            with zipfile.ZipFile(io.BytesIO(data)) as archive:
                assert archive.testzip() is None and 'system.txt' in archive.namelist()
                locked=[n for n in archive.namelist() if n.endswith('.locked')]
                assert bool(locked)==(self.headers['X-Report-Recording']!='logs')
                if locked:
                    assert any(n.endswith('.state.locked') for n in locked)
                    assert any(n.endswith('.inputs.locked') for n in locked)
            support_receipts[rid]=receipt.copy()
            receipt.update(complete=True,number=23)
            if v3:
                # 0.2.107 waits for asynchronous verification before confirming.
                support_verifying.add(rid)
                receipt.update(complete=False,number=0)
                return self.reply(receipt,202)
        self.reply(receipt,201)
    def reply(self, value, status=200):
        if self.path.startswith('/v3/reports/'):
            value={k:str(v) if k in ('size','next') else v for k,v in value.items()}
        data = json.dumps(value).encode()
        self.send_response(status); self.send_header('Content-Length', str(len(data))); self.end_headers(); self.wfile.write(data)

server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
thread = threading.Thread(target=server.serve_forever, daemon=True); thread.start()
env = {**os.environ, 'SPIKEOUT_TEST_SUPPORT_URL': 'http://127.0.0.1:' + str(server.server_port)}
def run(root, phase):
    subprocess.run([sys.argv[1], str(root), phase], env=env, check=True, timeout=30)
try:
    with tempfile.TemporaryDirectory(prefix='spikeout-delivery-') as temp:
        root = Path(temp) / 'good'
        run(root, 'collect'); assert not requests, requests
        run(root,'locked'); assert not requests,requests
        run(root,'active'); assert not requests,requests
        run(root, 'nokey'); assert not requests, requests
        inputs = (root / 'net-game-fixture.inputs').read_bytes()
        run(root, 'deliver')
        assert archives and list(root.glob('*.received'))
        assert not list((root / 'network-copies').iterdir())
        assert (root / 'net-game-fixture.inputs').read_bytes() == inputs
        before=len(requests)
        run(Path(temp)/'support-missing','support-auto-missing')
        assert len(requests)==before, 'Missing automatic replay must not make an HTTP request'
        run(Path(temp)/'support-manual','support-manual-logs')
        run(Path(temp)/'support-auto','support-auto')
        interrupted=Path(temp)/'support-interrupted'; support_drop=True
        run(interrupted,'support-interrupt'); assert support_interrupted
        package=next(interrupted.glob('support-reports/*/report.zip'))
        saved=package.read_bytes(); before=len(support_offsets)
        # A new sender process resumes the same immutable ZIP, even after
        # the original recording inputs/state/events have been removed.
        for f in interrupted.glob('net-game-support.*'): f.unlink()
        support_drop=False
        run(interrupted,'support-resume')
        assert support_offsets[before][1]==8*1024*1024
        assert saved in support_stored.values()
        for wrong in ('digest','legacy','size','id','fractional','complete'):
            held=Path(temp)/('support-reject-'+wrong); support_reject=True
            run(held,'support-reject')
            package=next(held.glob('support-reports/*/report.zip'))
            saved=package.read_bytes(); support_reject=False
            run(held,'support-resume'); assert saved in support_stored.values()
        failed=Path(temp)/'packing-failed'; run(failed,'solo-packfail')
        assert list((failed/'solo-pending').glob('*/job.json'))
        for block in failed.glob('*.tmp'): shutil.rmtree(block)
        run(failed,'solo-deliver')
        run(Path(temp)/'solo-live','solo-live') # compatibility fixture for standalone Queue callers
        deferred=Path(temp)/'solo-deferred'
        run(deferred,'solo-deferred')
        run(deferred,'solo-deliver')
        durable=Path(temp)/'solo-durable'
        run(durable,'solo-durable'); assert list((durable/'solo-pending').glob('*/job.json'))
        run(durable,'solo-deliver'); assert not list((durable/'solo-pending').iterdir())
        resume=True; large=Path(temp)/'resumable'
        run(large,'solo-large-reject'); assert len(next(iter(stored.values())))==32*1024*1024
        large_zip=list(large.glob('*.zip'))[0]; checksum=hashlib.sha256(large_zip.read_bytes()).hexdigest()
        run(large,'solo-deliver'); assert hashlib.sha256(archives[-1]).hexdigest()==checksum
        resume=False
        for solo in (False,True):
            for wrong in ('digest','legacy','size','id','fractional','complete'):
                reject=True; root=Path(temp)/('reject-'+str(solo)+'-'+wrong)
                run(root,'solo-durable' if solo else 'collect'); before=len(archives)
                run(root,'solo-reject' if solo else 'reject')
                assert len(archives)==before
                assert list(root.glob('*.zip')) and not list(root.glob('*.received'))
                if not solo: assert list((root/'network-copies').iterdir())
                archive=list(root.glob('*.zip'))[0]; checksum=hashlib.sha256(archive.read_bytes()).hexdigest()
                reject=False
                run(root,'solo-deliver' if solo else 'deliver')
                assert hashlib.sha256(archives[-1]).hexdigest()==checksum, 'Retry changed archive bytes'
    assert not support_verifying
    if 3 in support_protocols: assert support_verified, 'v3 verification must be polled to completion'
    print(f'Support {support_protocols}: manual logs, automatic replay, missing-replay refusal, real TCP interruption at 8 MiB, restarted sender resume without originals, six invalid receipts retained: passed')
    print('Training: durable solo recovery, immediate solo delivery, restart-only network delivery, strict receipts, original files unchanged: passed')
finally:
    server.shutdown(); server.server_close(); thread.join(5)
    assert not thread.is_alive()
