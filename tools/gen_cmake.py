"""Generate a CMake build from the SDK's VS2003 projects (Release|Win32).

Build events from the SDK are deliberately not carried over.
Usage: python -I gen_cmake.py <source tree> <output dir>
"""
import glob
import os
import re
import sys
import xml.etree.ElementTree as ET

src, out = [os.path.abspath(a) for a in sys.argv[1:3]]
here = os.path.dirname(os.path.abspath(__file__))
RELEASE = os.environ.get('SPLIT_RELEASE') == '1'


def cpath(p):
    return os.path.normpath(p).replace('\\', '/')


with open(os.path.join(src, 'Game', 'Game.sln'), encoding='latin-1') as fh:
    sln = fh.read()
guid_to_name, deps = {}, {}
for m in re.finditer(r'^Project\("[^"]+"\) = "([^"]+)", "[^"]+", "(\{[^}]+\})"(.*?)^EndProject\s*$',
                     sln, re.M | re.S):
    name, guid, body = m.groups()
    guid_to_name[guid.upper()] = name
    deps[name] = [g.upper() for g in re.findall(r'(\{[^}]+\}) = \{', body)]

lines = [
    'cmake_minimum_required(VERSION 3.20)',
    'project(FearGame CXX RC)',
    'set(CMAKE_CXX_STANDARD 14)',
    'set(CMAKE_CXX_FLAGS "/DWIN32")',
    'set(CMAKE_CXX_FLAGS_RELEASE "")',
    # Release (SPLIT_RELEASE=1): the C++ runtime linked in, so players need no VC++ redistributable.
    'set(CMAKE_MSVC_RUNTIME_LIBRARY %s)' % ('MultiThreaded' if RELEASE else 'MultiThreadedDLL'),
]
# Switches that restore VC 7.1 language and ABI defaults.
compat = ['/nologo', '/O2', '/Oy', '/GS-', '/Gy', '/MP', '/W1', '/wd4530', '/permissive', '/Zi',
          '/Zc:forScope-', '/Zc:wchar_t-', '/Zc:threadSafeInit-', '/arch:IA32']
compat_defs = ['_CRT_SECURE_NO_WARNINGS', '_CRT_NONSTDC_NO_WARNINGS', '_WINSOCK_DEPRECATED_NO_WARNINGS',
               '_SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS'] + (['SPLIT_RELEASE'] if RELEASE else [])

links = []
for path in sorted(glob.glob(os.path.join(src, 'Game', '**', '*.vcproj'), recursive=True) +
                   glob.glob(os.path.join(src, 'libs', '**', '*.vcproj'), recursive=True)):
    project = ET.parse(path).getroot()
    base = os.path.dirname(path)
    name = project.get('Name')
    cfg = next(c for c in project.iter('Configuration')
               if c.get('Name', '').startswith('Release|') and c.get('ConfigurationType'))
    tools = {t.get('Name'): t for t in cfg.findall('Tool')}
    cl = tools['VCCLCompilerTool']

    files = []
    for f in project.iter('File'):
        rel = f.get('RelativePath', '')
        if not re.search(r'\.(cpp|c|rc)$', rel, re.I):
            continue
        if any(fc.get('ExcludedFromBuild', '').upper() == 'TRUE'
               for fc in f.findall('FileConfiguration') if fc.get('Name', '').startswith('Release|')):
            continue
        files.append(cpath(os.path.join(base, rel)))

    shared = cfg.get('ConfigurationType') == '2'
    lines.append('add_library(%s %s\n  %s)' % (
        name, 'SHARED' if shared else 'STATIC', '\n  '.join('"%s"' % f for f in files)))
    incs = [i.strip('"') for i in re.split('[;,]', cl.get('AdditionalIncludeDirectories', '')) if i]
    incs = [base] + [os.path.join(base, i) for i in incs] + [os.path.join(here, 'compat')]
    lines.append('target_include_directories(%s PRIVATE %s)' % (
        name, ' '.join('"%s"' % cpath(i) for i in incs)))
    defs = [d for d in re.split('[;,]', cl.get('PreprocessorDefinitions', '')) if d] + compat_defs
    if cfg.get('CharacterSet') == '2':
        defs.append('_MBCS')
    lines.append('target_compile_definitions(%s PRIVATE %s)' % (name, ' '.join(defs)))
    flags = compat + ['/FIvc143_compat.h', '/GR'if cl.get('RuntimeTypeInfo') == 'TRUE' else '/GR-']
    if RELEASE:
        # Source paths in asserts relative to the work folder: no build-machine paths in a release.
        # (backslashes as __FILE__ has them, escaped for CMake)
        flags.append('/d1trimfile:%s\\\\' % os.path.dirname(here).replace('\\', '\\\\'))
    lines.append('target_compile_options(%s PRIVATE $<$<COMPILE_LANGUAGE:CXX>:%s>)' % (
        name, ';'.join(flags)))

    if not shared:
        continue
    link = tools['VCLinkerTool']
    fname = os.path.basename(link.get('OutputFile').replace('\\', '/'))
    stem, ext = os.path.splitext(fname)
    lines.append('set_target_properties(%s PROPERTIES PREFIX "" OUTPUT_NAME "%s" SUFFIX "%s" '
                 'RUNTIME_OUTPUT_DIRECTORY "%s")' % (name, stem, ext, cpath(os.path.join(out, 'bin'))))
    sdk_lib = os.path.join(src, 'engine', 'sdk', 'lib', 'win')
    lines.append('target_link_directories(%s PRIVATE "%s" "%s")' % (
        name, cpath(os.path.join(sdk_lib, 'Release')), cpath(sdk_lib)))
    extra = [l for l in link.get('AdditionalDependencies', '').split()
             if not l.lower().startswith('game_shared')]
    extra += ['user32.lib', 'advapi32.lib', 'legacy_stdio_definitions.lib']
    opts = ['/SAFESEH:NO', '/DEBUG', '/OPT:REF', '/OPT:ICF']
    if RELEASE:
        # The SDK's prebuilt libs ask for the DLL runtime; the static one stands in for it.
        opts += ['/NODEFAULTLIB:msvcrt.lib', '/NODEFAULTLIB:msvcprt.lib']
        opts.append('/PDBALTPATH:%_PDB%')		# the .pdb's name only, not where it was built
    opts += ['/NODEFAULTLIB:' + l for l in link.get('IgnoreDefaultLibraryNames', '').split(';') if l]
    lines.append('target_link_options(%s PRIVATE %s)' % (name, ' '.join(opts)))
    todo, found = list(deps.get(name, [])), []
    while todo:
        dep = guid_to_name.get(todo.pop(0))
        if dep and dep not in found:
            found.append(dep)
            todo += deps.get(dep, [])
    links.append((name, found, extra))

static = {m.group(1) for m in re.finditer(r'add_library\((\S+) STATIC', '\n'.join(lines))}
for name, found, extra in links:
    items = [d for d in found if d in static] + extra
    lines.append('target_link_libraries(%s PRIVATE %s)' % (name, ' '.join(items)))
    print(name, '->', items)

os.makedirs(out, exist_ok=True)
with open(os.path.join(out, 'CMakeLists.txt'), 'w') as fh:
    fh.write('\n'.join(lines) + '\n')
