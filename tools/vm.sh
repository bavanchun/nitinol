#!/usr/bin/env bash
set -euo pipefail
uri=${VM_URI:-qemu:///session}
name=${VM_NAME:-nitinol-vm}
port=${VM_SSH_PORT:-2222}
key=${VM_SSH_KEY:-$HOME/.ssh/nitinol-vm}
dir=${VM_DIR:-$HOME/VMs/nitinol}
virsh_cmd=(virsh -c "$uri")
usage() { echo 'Usage: vm.sh {up|down|status|ssh [cmd...]|exec <cmd>|shot <file.png>|key <keys...>|type <text|->|snapshot <name>|revert <name>|viewer}' >&2; exit 2; }
[[ $# -gt 0 ]] || usage
cmd=$1; shift
case $cmd in
  up) "${virsh_cmd[@]}" start "$name" ;;
  down) "${virsh_cmd[@]}" shutdown "$name" ;;
  status) "${virsh_cmd[@]}" dominfo "$name" ;;
  ssh)
    if [[ -n ${VM_SSH_USER:-} ]]; then
      user=$VM_SSH_USER
    elif [[ -r "$dir/ssh-user" ]]; then
      user=$(<"$dir/ssh-user")
    else
      user=dev
    fi
    exec ssh -i "$key" -p "$port" -o IdentitiesOnly=yes -o UserKnownHostsFile="$dir/known_hosts" -o StrictHostKeyChecking=accept-new "$user@127.0.0.1" "$@"
    ;;
  exec)
    [[ $# -eq 1 ]] || usage
    python3 - "$uri" "$name" "$1" <<'PY'
import base64,json,subprocess,sys,time
uri,domain,command=sys.argv[1:]
def agent(request):
    p=subprocess.run(['virsh','-c',uri,'qemu-agent-command',domain,json.dumps(request)],capture_output=True,text=True,check=True)
    result=json.loads(p.stdout)
    if 'error' in result: raise RuntimeError(result['error'])
    return result['return']
r=agent({'execute':'guest-exec','arguments':{'path':'/bin/sh','arg':['-c',command],'capture-output':True}})
pid=r['pid']
while True:
    r=agent({'execute':'guest-exec-status','arguments':{'pid':pid}})
    if r.get('exited'): break
    time.sleep(.2)
for field,stream in [('out-data',sys.stdout.buffer),('err-data',sys.stderr.buffer)]:
    if field in r: stream.write(base64.b64decode(r[field])); stream.flush()
if r.get('out-truncated') or r.get('err-truncated'): print('guest agent output truncated',file=sys.stderr)
sys.exit(r.get('exitcode',128+r.get('signal',1)))
PY
    ;;
  shot)
    [[ $# -eq 1 ]] || usage
    tmp=$(mktemp "${TMPDIR:-/tmp}/nitinol-shot.XXXXXX.ppm")
    trap 'rm -f "$tmp"' EXIT
    if "${virsh_cmd[@]}" screenshot "$name" "$tmp" >/dev/null 2>&1; then
      convert "$tmp" "$1"
    else
      # virtio-gpu-gl (virgl) has no 2D DisplaySurface for QMP screendump; fall back to grim via guest agent.
      python3 - "$uri" "$name" "$1" <<'PY'
import base64,json,subprocess,sys,time
uri,domain,out_path=sys.argv[1:]
def agent(request):
    p=subprocess.run(['virsh','-c',uri,'qemu-agent-command',domain,json.dumps(request)],capture_output=True,text=True,check=True)
    result=json.loads(p.stdout)
    if 'error' in result: raise RuntimeError(result['error'])
    return result['return']
cmd='for s in /run/user/*/wayland-[0-9]*; do case "$s" in *.lock) continue;; esac; [ -S "$s" ] || continue; rt=${s%/*}; uid=${rt##*/}; u=$(id -nu "$uid"); exec runuser -u "$u" -- env XDG_RUNTIME_DIR="$rt" WAYLAND_DISPLAY="${s##*/}" grim -t png -; done; echo "No Wayland display found" >&2; exit 1'
r=agent({'execute':'guest-exec','arguments':{'path':'/bin/sh','arg':['-c',cmd],'capture-output':True}})
pid=r['pid']
while True:
    r=agent({'execute':'guest-exec-status','arguments':{'pid':pid}})
    if r.get('exited'): break
    time.sleep(.2)
if r.get('exitcode',1)!=0:
    sys.stderr.buffer.write(base64.b64decode(r.get('err-data','')))
    sys.exit(r.get('exitcode',1))
with open(out_path,'wb') as f:
    f.write(base64.b64decode(r['out-data']))
PY
    fi
    ;;
  key) [[ $# -gt 0 ]] || usage; "${virsh_cmd[@]}" send-key "$name" "$@" ;;
  type)
    [[ $# -eq 1 ]] || usage
    # fd 3 keeps the caller's stdin: the heredoc below is the script itself.
    python3 - "$uri" "$name" "$1" 3<&0 <<'PY'
import json,os,subprocess,sys,time
uri,domain,s=sys.argv[1:]
if s=='-': s=os.fdopen(3).read()  # text from stdin keeps secrets out of argv
shifted=dict(zip('ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()_+{}|:"<>?~','abcdefghijklmnopqrstuvwxyz1234567890-=[]\\;\',./`'))
names={' ':'spc','\n':'ret','\t':'tab','-':'minus','=':'equal','[':'bracket_left',']':'bracket_right','\\':'backslash',';':'semicolon',"'":'apostrophe',',':'comma','.':'dot','/':'slash','`':'grave_accent'}
for c in s:
    base=shifted.get(c,c)
    if base not in names and not (base.isascii() and base.isalnum()): raise SystemExit('Unsupported character: '+repr(c))
    keys=([{'type':'qcode','data':'shift'}] if c in shifted else [])+[{'type':'qcode','data':names.get(base,base)}]
    q=json.dumps({'execute':'send-key','arguments':{'keys':keys,'hold-time':30}})
    subprocess.run(['virsh','-c',uri,'qemu-monitor-command',domain,q],check=True,stdout=subprocess.DEVNULL)
    time.sleep(.04)
PY
    ;;
  snapshot|revert)
    [[ $# -eq 1 ]] || usage
    state=$("${virsh_cmd[@]}" domstate "$name")
    [[ $state == 'shut off' ]] || { echo 'Shut down the VM before snapshot or revert.' >&2; exit 1; }
    if [[ $cmd == snapshot ]]; then "${virsh_cmd[@]}" snapshot-create-as "$name" "$1"; else "${virsh_cmd[@]}" snapshot-revert "$name" "$1"; fi ;;
  viewer) exec virt-viewer --connect "$uri" "$name" ;;
  *) usage ;;
esac
