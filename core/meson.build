# ── Rust core (nitinol-core staticlib + cxx bridge) ──────────────────────────
# Outputs: nitinol_core_dep (generated bridge header, its C++ half and the Rust
# archive). C++ includes the bridge as "core/nitinol_core.rs.h".

cargo = find_program('cargo')

# The C++ half of the bridge must come from the exact cxx release the Rust half
# uses; Cargo.toml pins it (`cxx = "=x.y.z"`) and `just setup` installs that
# cxxbridge-cmd into .tools/bin.
_cxx_version = ''
foreach _line : fs.read('Cargo.toml').split('\n')
  if _line.startswith('cxx = "=')
    _cxx_version = _line.split('"=')[1].split('"')[0]
  endif
endforeach
if _cxx_version == ''
  error('core/Cargo.toml must pin cxx with an exact version: cxx = "=x.y.z"')
endif
cxxbridge = find_program('cxxbridge',
  dirs: [meson.project_source_root() / '.tools' / 'bin'],
  version: _cxx_version,
  required: false,
)
if not cxxbridge.found()
  error('cxxbridge ' + _cxx_version + ' not found; run `just setup`')
endif

_cargo_profile = get_option('buildtype') == 'release' ? 'release' : 'dev'

_nitinol_core_rust = custom_target('nitinol-core-rust',
  output: 'libnitinol_core.a',
  command: [
    files('../tools/cargo-staticlib.sh'),
    cargo,
    meson.current_source_dir() / 'Cargo.toml',
    _cargo_profile,
    meson.current_build_dir() / 'cargo-target',
    '@OUTPUT@',
  ],
  # Cargo does its own up-to-date check; the script only touches the output
  # when the archive changed.
  build_always_stale: true,
)

_bridge_rs = files('nitinol-core/src/bridge/mod.rs')

_nitinol_core_bridge_h = custom_target('nitinol-core-bridge-header',
  input: _bridge_rs,
  output: 'nitinol_core.rs.h',
  command: [cxxbridge, '@INPUT@', '--header', '--output', '@OUTPUT@'],
)

_nitinol_core_bridge_cc = custom_target('nitinol-core-bridge-source',
  input: _bridge_rs,
  output: 'nitinol_core.rs.cc',
  command: [cxxbridge, '@INPUT@', '--output', '@OUTPUT@'],
)

# Generated code: compiled without the project's warning set.
_nitinol_core_bridge_lib = static_library('nitinol_core_bridge',
  sources: [_nitinol_core_bridge_cc, _nitinol_core_bridge_h],
  override_options: ['warning_level=0'],
)

# Native libraries rustc reports for the staticlib (`--print native-static-libs`);
# on glibc most are stubs, but other libcs need them.
_nitinol_core_native_deps = [dependency('threads')]
foreach _lib : ['dl', 'rt', 'util', 'm']
  _found = cc.find_library(_lib, required: false)
  if _found.found()
    _nitinol_core_native_deps += [_found]
  endif
endforeach

# Bridge objects first: they call into the Rust archive (GNU ld resolves left to right).
nitinol_core_dep = declare_dependency(
  sources: [_nitinol_core_bridge_h],
  link_with: [_nitinol_core_bridge_lib, _nitinol_core_rust],
  dependencies: _nitinol_core_native_deps,
)
