# Disposable end-4 VM

The session domain `nitinol-vm` uses KVM, four host-passthrough vCPUs, 6 GiB RAM, a 40 GiB qcow2 disk, UEFI, passt networking (127.0.0.1:2222 to guest port 22), and a virtio GPU with virgl on `/dev/dri/renderD129`. Shared memfd memory supports virtiofs; the host checkout is mounted read-only at `/mnt/nitinol`. The serial guest agent channel is available for commands even when SSH is unavailable. VM data and the console password are in `~/VMs/nitinol/`; the SSH identity is `~/.ssh/nitinol-vm`.

Run `tools/vm.sh up`, `down`, `status`, `ssh [command...]`, `exec 'command'`, `shot /path/to/file.png`, `key KEY_LEFTCTRL KEY_LEFTALT KEY_F2`, `type 'text'`, or `viewer`. `key` passes Linux key names to `virsh send-key`; `type` supports ASCII keyboard characters. Guest-agent commands run as root and capture output and the exit status; the agent may truncate large output. `shot` tries `virsh screenshot` (with ImageMagick `convert`) first and falls back to `grim` via the guest agent when `virtio-gpu-gl` has no 2D scanout surface for QMP `screendump`. Settings can be overridden with `VM_URI`, `VM_NAME`, `VM_SSH_PORT`, `VM_SSH_KEY`, `VM_SSH_USER`, and `VM_DIR`. The SSH user defaults to the contents of `~/VMs/nitinol/ssh-user` (or `dev`).

For snapshots, shut down and wait for `tools/vm.sh status` to report `shut off`. Run `tools/vm.sh snapshot name` and later `tools/vm.sh revert name` while shut off. A revert discards subsequent guest disk changes. Keep a separate backup if those changes matter. Snapshot support depends on the installed libvirt/QEMU version and the VM's firmware configuration.

## Golden captures and spike measurements

`tools/golden-capture.sh` captures the end-4 Resources widget (and its hover popup) from the guest, for `tools/golden-diff.sh`. Start the VM first. The script stops the guest's `hypridle` (it locks the session after 5 minutes and blanks the display after 10) and the live `qs -c ii` for the run, then restores both. It asserts one monitor at scale 1 and at least 1200 px wide and records the mode in `capture-info.txt`.

```bash
tools/golden-capture.sh --shell qs                       # patched copy of the guest's ii config, run with qs -p
tools/golden-capture.sh --shell nitinol \
  --build /mnt/nitinol/.claude/worktrees/spike/build-release   # a build visible inside the guest
tools/golden-diff.sh reference/golden/spike/qs/mid-1.png reference/golden/spike/nitinol/mid-1.png --out /tmp/mid
tools/golden-diff.sh --calibrate reference/golden/spike/nitinol
```

- Output goes to `<repo>/reference/golden/spike/{qs,nitinol}/<fixture>-<n>.png` (gitignored) next to the logged `.geom` rect and the popup crops. Run both halves from the same checkout, or copy the `qs` directory across worktrees: each checkout writes its own `reference/`.
- `--build` is a path inside the guest. The guest mounts only the main checkout, so a worktree build is reachable under `/mnt/nitinol/.claude/worktrees/<name>/build-release`. The default is `/mnt/nitinol/build-release`.
- The nitinol half runs the binary with a temporary `XDG_*` config enabling `[ii.bar]`, and with `NITINOL_II_COLORS_JSON` pointing at the guest's `~/.local/state/quickshell/user/generated/colors.json`. Without that variable the spike falls back to palette literals that differ from the generated palette by up to 7/255 in one channel.
- Fixtures are `tools/fixture/resources/*.fixture` (one `NITINOL_FIXTURE_RESOURCES=...` line each). The qs patches `golden-resources-fixture` and `golden-resources-geometry` are applied to a copy in the guest; the live `ii` config is never modified.
- The guest monitor is `Virtual-1`, 1280x800, scale 1, 74.994 Hz, so the frame period is 13.34 ms. Moving the pointer for hover uses `hyprctl dispatch 'hl.dsp.cursor.move({ x = X, y = Y })'`.
- `tools/golden-diff.sh --measure PNG` prints the pie fill fraction of each disc. It reads about 0.04 above the true fraction (round caps and the sampling ring); compare readings with each other, not with the source value. A pie at exactly 0 reads as 1.0 because the end-4 shell draws a radial line there and nitinol draws nothing.
- `tools/spike-measure.sh g4 FRAME_LOG --period-ms 13.34 --idle-log LOG` and `tools/spike-measure.sh g5 --breakdown` run inside the guest (the worktree is mounted there). The idle profile is printed every 10 s by `NITINOL_IDLE_PROFILE=1`.
- A reboot clears the guest's `/tmp`; the script re-stages what it needs. The environment of a restarted live `qs` is copied from `/proc/<pid>/environ` of the running one, so keep the guest's own `qs -c ii` running when you start a capture.

## Rebuilding

The following commands reproduce the setup. Start from a new domain name and empty VM directory; do not overwrite an existing disk or key without backing them up. The following uses Arch's current cloud image, so package versions may differ. The pinned end-4 commit does not pin the versions of the packages its installer downloads.

```bash
mkdir -p "$HOME/VMs/nitinol" "$HOME/.ssh"
cd "$HOME/VMs/nitinol"
curl -fLO https://geo.mirror.pkgbuild.com/images/latest/Arch-Linux-x86_64-cloudimg.qcow2
curl -fLO https://geo.mirror.pkgbuild.com/images/latest/Arch-Linux-x86_64-cloudimg.qcow2.SHA256
sha256sum -c Arch-Linux-x86_64-cloudimg.qcow2.SHA256
cp --reflink=auto Arch-Linux-x86_64-cloudimg.qcow2 disk.qcow2
qemu-img resize disk.qcow2 40G
ssh-keygen -t ed25519 -N '' -f "$HOME/.ssh/nitinol-vm"
umask 077
openssl rand -base64 24 > credentials.txt
printf '%s\n' dev > ssh-user
python3 - <<'PY'
import pathlib, subprocess
h = pathlib.Path.home(); d = h / 'VMs/nitinol'
password = (d / 'credentials.txt').read_text().strip()
pub = (h / '.ssh/nitinol-vm.pub').read_text().strip()
hashed = subprocess.check_output(['openssl', 'passwd', '-6', '-stdin'], input=password, text=True).strip()
(d / 'user-data').write_text(f'''#cloud-config
hostname: nitinol-vm
timezone: Asia/Ho_Chi_Minh
users:
  - name: dev
    groups: [wheel]
    shell: /bin/bash
    sudo: ALL=(ALL) NOPASSWD:ALL
    lock_passwd: false
    passwd: {hashed}
    ssh_authorized_keys:
      - {pub}
ssh_pwauth: false
growpart:
  mode: auto
  devices: ['/']
  ignore_growroot_disabled: false
resize_rootfs: true
packages:
  - qemu-guest-agent
runcmd:
  - [systemctl, enable, --now, qemu-guest-agent]
  - [mkdir, -p, /mnt/nitinol]
  - [sh, -c, "echo 'nitinol /mnt/nitinol virtiofs ro,nofail 0 0' >> /etc/fstab"]
  - [mount, /mnt/nitinol]
''')
(d / 'meta-data').write_text('instance-id: nitinol-vm-1\nlocal-hostname: nitinol-vm\n')
PY
mkisofs -quiet -output seed.iso -volid cidata -joliet -rock user-data meta-data
```

Create `domain.xml`, substituting paths using Python so the domain does not depend on a particular home directory:

```bash
python3 - <<'PY'
from pathlib import Path
from xml.sax.saxutils import escape
h = Path.home(); d = h / 'VMs/nitinol'; source = h / 'Codes/My-projects/nitinol'
x = f'''<domain type='kvm'>
<name>nitinol-vm</name><memory unit='MiB'>6144</memory><vcpu>4</vcpu>
<memoryBacking><source type='memfd'/><access mode='shared'/></memoryBacking>
<os><type arch='x86_64' machine='q35'>hvm</type><loader readonly='yes' type='pflash'>/usr/share/edk2/x64/OVMF_CODE.4m.fd</loader><nvram template='/usr/share/edk2/x64/OVMF_VARS.4m.fd'>{escape(str(d / 'OVMF_VARS.fd'))}</nvram><boot dev='hd'/></os>
<cpu mode='host-passthrough'/><features><acpi/><apic/></features>
<devices>
<disk type='file' device='disk'><driver name='qemu' type='qcow2'/><source file='{escape(str(d / 'disk.qcow2'))}'/><target dev='vda' bus='virtio'/></disk>
<disk type='file' device='cdrom'><driver name='qemu' type='raw'/><source file='{escape(str(d / 'seed.iso'))}'/><target dev='sda' bus='sata'/><readonly/></disk>
<interface type='user'><mac address='52:54:00:36:29:a8'/><backend type='passt'/><model type='virtio'/><portForward proto='tcp' address='127.0.0.1'><range start='2222' to='22'/></portForward></interface>
<filesystem type='mount' accessmode='passthrough'><driver type='virtiofs'/><source dir='{escape(str(source))}'/><target dir='nitinol'/><readonly/></filesystem>
<channel type='unix'><target type='virtio' name='org.qemu.guest_agent.0'/></channel>
<graphics type='spice'><listen type='none'/><gl enable='yes' rendernode='/dev/dri/renderD129'/></graphics>
<video><model type='virtio'><acceleration accel3d='yes'/></model></video>
<console type='pty'/><input type='tablet' bus='usb'/>
</devices></domain>'''
(d / 'domain.xml').write_text(x)
PY
virsh -c qemu:///session define --validate "$HOME/VMs/nitinol/domain.xml"
virsh -c qemu:///session start nitinol-vm
```

Wait for SSH and cloud-init. If first boot waits indefinitely for NTP, confirm the guest clock is correct and run `tools/vm.sh exec 'systemctl stop systemd-time-wait-sync.service && systemctl disable systemd-time-wait-sync.service'`. Then, from the worktree:

```bash
tools/vm.sh ssh 'cloud-init status --wait; sudo pacman -Syu --noconfirm --needed base-devel git hyprland qemu-guest-agent'
tools/vm.sh ssh 'sudo mkdir -p /usr/local/bin; sudo tee /usr/local/bin/ninja >/dev/null' <<'NINJA'
#!/bin/sh
exec /usr/bin/ninja -j4 "$@"
NINJA
tools/vm.sh ssh 'sudo chmod 755 /usr/local/bin/ninja'
tools/vm.sh ssh 'git clone https://github.com/end-4/dots-hyprland ~/dots-hyprland && cd ~/dots-hyprland && git checkout 21733c3ca7f4edc20faafedea844dc96002c6f7f && MAKEFLAGS=-j4 ./setup install --force --skip-sysupdate'
```

Configure getty autologin and launch Hyprland from the guest login profile:

```bash
tools/vm.sh ssh 'bash -s' <<'GUEST'
sudo mkdir -p /etc/systemd/system/getty@tty1.service.d
sudo tee /etc/systemd/system/getty@tty1.service.d/autologin.conf >/dev/null <<'CONFIG'
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin dev --noclear %I $TERM
CONFIG
cat > ~/.bash_profile <<'PROFILE'
[[ -f ~/.bashrc ]] && . ~/.bashrc
if [[ $(tty) == /dev/tty1 && -z $WAYLAND_DISPLAY ]]; then
  exec Hyprland
fi
PROFILE
sudo systemctl daemon-reload
GUEST
```

Reboot the guest and verify `pgrep -a qs`, `hyprctl monitors`, and the graphical screenshot before creating the `clean-end4` snapshot. The exact installed state and any unresolved limitations are recorded in the task result.
