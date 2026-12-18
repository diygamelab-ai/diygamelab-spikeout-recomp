"""Actual C++ HTTP client against disposable, independently routed VPS and edge listeners."""
import http.server
import json
import subprocess
import sys
import threading
import tempfile
import pathlib
import time
import socket
import os

class Handler(http.server.BaseHTTPRequestHandler):
    requests=[]
    def log_message(self,*_): pass
    def do_POST(self):
        body=json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        self.requests.append((self.path,body,self.headers.get('Authorization')))
        assert bool(getattr(self.server,'edge',False))==(self.path=='/v2/voice/credentials'), 'Wrong VPS/edge routing'
        status=200
        if self.path in ('/v1/game/login','/v1/game/start'):
            if self.path.endswith('/login') and (body.get('email') not in ('CasePlayer','LegacyBackend') or body.get('password')!='Ab12'):
                status,response=401,{'error':'Invalid credentials'}
            else:
                assert body.get('voiceProtocol')==2
                response={'token':'g_test','voiceProtocol':0 if body.get('email')=='LegacyBackend' else 2,'member':{'username':'CasePlayer'}}
                if self.path.endswith('/login'): response['deviceToken']='d_'+'a'*43
        elif self.path=='/v1/social/state':response={'profile':{'username':'CasePlayer','nameVisibility':'friends'},'friends':[]}
        elif self.path=='/v1/social/ticket':response={'ticket':'A'*43}
        elif self.path=='/v1/social/resolve':
            assert body.get('viewerSeat')==0 and isinstance(body.get('played'),bool)
            response={'names':[{'seat':1,'username':'AllowedFriend'}] if body['tickets'] else []}
            if body.get('friendlyFire') and body.get('played') and body['tickets']:
                response['friendlyFire']=[{'seat':1,'receipt':'sealed-room-identity'}]
        elif self.path=='/v1/social/friendly-fire-sync':
            assert self.headers.get('Authorization')=='Bearer g_test'
            assert body['gameSession']=='1234567890abcdef'
            tries=sum(path==self.path for path,_,_ in self.requests)
            assert body['opponents']==[{'receipt':'sealed-room-identity','hits':2 if tries<=4 else 1,'hp':75 if tries<=4 else 99,'ko':1 if tries<=4 else 0}]
            tries=sum(path==self.path for path,_,_ in self.requests)
            if tries==1:status,response=503,{'error':'Simulated unavailable server'}
            elif tries==2:response={'ok':True,'uploadId':'wrong'}
            elif tries==3:response={'ok':True,'uploadId':body['uploadId']}
            else:response={'ok':True,'uploadId':body['uploadId'],'timingSaved':True}
            assert body['startedAt']==1796870000000 and body['endedAt']==1796870600000
        elif self.path=='/v2/voice/credentials':
            assert body.get('roomGrant') in ('initial-grant','renewed-grant')
            response={'roomId':'r'*24,'credentialId':'renewed-credential' if body['roomGrant']=='renewed-grant' else 'initial-credential',
                'expiresAt':int(time.time()*1000)+28800000,'iceServers':[{'username':'test-turn','credential':'test-secret','urls':['turn:127.0.0.1:3478?transport=udp']}]}
        elif self.path=='/v1/game/presence':
            time.sleep(.2)
            if any(path=='/v1/game/reset-voice' for path,_,_ in self.requests):
                status,response=401,{'error':'Sign in required'}
            else:
                status,response=503,{'error':'simulated telemetry outage'}
        elif self.path in ('/v1/game/closed','/v1/game/reset-voice','/v1/game/logout'):response={'ok':True}
        elif self.path.endswith('/grant'):response={'roomGrant':'renewed-grant'}
        elif self.path=='/v1/login':
            if body.get('email')=='InvalidJson':response=b'not JSON'
            elif body.get('email')=='MissingToken':response={'member':{'username':'MissingToken'}}
            elif body=={'email':'CasePlayer','password':'Ab12'}:response={'token':'test-session-token','member':{'username':'CasePlayer'}}
            else:status,response=401,{'error':'Invalid credentials'}
        elif self.path in ('/v1/rooms','/v1/rooms/join'):
            host=self.path=='/v1/rooms'
            expected={'gameSession':'1234567890abcdef','seat':0 if host else 3,'gameCode' if host else 'secret':'ABC123' if host else 'test-room-secret'}
            assert body==expected and self.headers.get('Authorization')=='Bearer test-session-token'
            response={'roomId':'test-room','secret':'test-room-secret','roomGrant':'test-room-grant'}
        else:status,response=404,{'error':'Not found'}
        encoded=response if isinstance(response,bytes) else json.dumps(response).encode()
        self.send_response(status);self.send_header('Content-Type','application/json');self.send_header('Content-Length',str(len(encoded)));self.end_headers();self.wfile.write(encoded)

with http.server.HTTPServer(('127.0.0.1',0),Handler) as server,http.server.HTTPServer(('127.0.0.1',0),Handler) as edge:
    edge.edge=True
    threads=[threading.Thread(target=s.serve_forever,daemon=True) for s in (server,edge)]
    for thread in threads:thread.start()
    try:
        account_test=len(sys.argv)>2 and sys.argv[2]=='account'
        social_test=len(sys.argv)>2 and sys.argv[2]=='social'
        with tempfile.TemporaryDirectory(prefix='voice-account-test-') as folder:
            args=[sys.argv[1],f'http://127.0.0.1:{server.server_port}']
            if account_test or social_test:args.append(str(pathlib.Path(folder)/'voice-account.ini'))
            result=subprocess.run(args,timeout=30,env=dict(os.environ,SPIKEOUT_TEST_VOICE_EDGE_URL=f'http://127.0.0.1:{edge.server_port}'))
        assert result.returncode==0,'C++ client checks failed'
        requests=Handler.requests
        assert not any(path=='/v1/game/heartbeat' for path,_,_ in requests)
        if account_test:
            starts=[body for path,body,_ in requests if path in ('/v1/game/login','/v1/game/start')]
            assert len(starts)==2 and starts[0]['launchId']!=starts[1]['launchId']
            assert sum(path=='/v1/game/logout' for path,_,_ in requests)==1
            assert [body['roomGrant'] for path,body,_ in requests if path=='/v2/voice/credentials']==['initial-grant','renewed-grant']
            assert not any(path=='/v1/game/presence' for path,_,_ in requests)
            assert sum(path=='/v1/game/reset-voice' for path,_,_ in requests)==1
            print('PASS: direct edge credentials, explicit reset, saved login and logout, zero presence heartbeats')
        elif social_test:
            assert any(path=='/v1/social/ticket' for path,_,_ in requests)
            assert any(path=='/v1/social/resolve' for path,_,_ in requests)
            resolved=[body for path,body,_ in requests if path=='/v1/social/resolve']
            preflight=[body for body in resolved if not body['played']]
            assert len(preflight)==1, preflight
            assert [r['seat'] for r in preflight[0]['tickets']]==[0,1], preflight
            assert any(body['played'] and [r['seat'] for r in body['tickets']]==[0,1,2] for body in resolved), resolved
            assert any(body.get('friendlyFire') and body['played'] for body in resolved), resolved
            actions=[path for path,_,_ in requests if path.startswith('/v1/social/')]
            assert actions.count('/v1/social/state')==1
            assert actions.index('/v1/social/ticket') < actions.index('/v1/social/state')
            assert actions.index('/v1/social/resolve') < actions.index('/v1/social/state')
            syncs=[body for path,body,_ in requests if path=='/v1/social/friendly-fire-sync']
            assert len(syncs)==5 and all(s==syncs[0] for s in syncs[:4]) and syncs[4]['uploadId']!=syncs[0]['uploadId'], 'All attempts must retry the same durable summary'
            print('PASS: room identity, local persistence, retries and acknowledged startup sync')
        else:
            assert len(requests)==9,'Expected five legacy logins, two game logins and two room requests'
            print('PASS: actual HTTP client metadata, backend compatibility, credentials and room grants')
    finally:
        server.shutdown();edge.shutdown()
        for thread in threads:thread.join()
for port in (server.server_port,edge.server_port):
    with socket.socket() as probe:
        probe.settimeout(1)
        assert probe.connect_ex(('127.0.0.1',port))!=0,'Fixture listener not closed'
