import subprocess as s,time,concurrent.futures
from pathlib import Path
bin='src/out/mini/'
server=bin+'mini_test_server'
cmd=[server,'--server','--service=update']
ver=''
for args in [[],['--wake'],['--install'],['--uninstall'],['--server'],['--server','--service=update-internal'],cmd[1:]+['--wake']]:
 assert s.run([bin+'mini_edge_updater',*args],timeout=2).returncode==64
print('7 invalid modes OK',flush=True)
def check(mode):
 return s.run([bin+'mini_client','--isolated-test','--'+mode],timeout=12).returncode
start=time.monotonic()
p=s.Popen(cmd)
try:
 for i in range(30):
  time.sleep(.15)
  if check('update')==0:break
  assert p.poll()==None
 else:raise Exception('not ready')
 print('ready',flush=True)
 for mode in ['metadata='+ver,'install','installer','check','update','all']:
  assert check(mode)==0,mode
  print(mode,'OK',flush=True)
 with concurrent.futures.ThreadPoolExecutor(8) as pool:
  assert list(pool.map(check,['update','check']*8))==[0]*16
  assert all(x==0 for x in pool.map(lambda n:s.run(cmd,timeout=2).returncode,range(8)))
 print('16 parallel requests + 8 duplicates OK',flush=True)
 time.sleep(max(0,28.5-time.monotonic()+start))
 assert check('update')==0
 last=time.monotonic()
 time.sleep(3)
 assert p.poll()==None
 assert p.wait(timeout=32)==0
 elapsed=time.monotonic()-last
 assert 29<elapsed<34,elapsed
 print('idle exit',elapsed,'total',time.monotonic()-start,flush=True)
finally:
 if p.poll()==None:p.terminate();p.wait()
