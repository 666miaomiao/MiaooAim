"""Verify the upstream DHCP fix and CMake source selection offline.

Only temporary SDK-file copies, CMake contract projects and host C executables
are modified. The installed ESP-IDF and actual devices are never built or changed.
"""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
import sdk_security as S

idf=Path(os.environ.get('IDF_PATH','/mnt/d/espidf/Espressif/frameworks/esp-idf-v5.5.4'))
installed_source=idf/S.SOURCE
installed_before=installed_source.read_bytes()
original=installed_source.read_text(encoding='utf-8')
action,fixed=S.prepare(idf)
assert action in ('project-overlay','sdk-already-fixed')

prefix=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8_t;typedef uint16_t u16_t;typedef int16_t s16_t;
typedef struct {uint32_t addr;} ip4_addr_t;
typedef struct {uint32_t client_address;bool renew;} dhcps_t;
struct dhcps_state {u8_t state;};
'''
main=r'''
int main(void){
    dhcps_t server={.client_address=0x04030201};
    u8_t discover[]={0,0,53,1,1,255};assert(parse_options(&server,discover,sizeof(discover))==DHCPS_STATE_OFFER);
    u8_t request[]={53,1,3,50,4,1,2,3,4,255};assert(parse_options(&server,request,sizeof(request))==DHCPS_STATE_ACK);
    request[8]=5;assert(parse_options(&server,request,sizeof(request))==DHCPS_STATE_NAK);
    uint32_t random=42;
    for(unsigned length=0;length<=320;length++)for(unsigned seed=0;seed<256;seed++){
        u8_t *data=malloc(length?length:1);assert(data);
        for(unsigned i=0;i<length;i++){random=random*1664525u+1013904223u;data[i]=(u8_t)(random>>24);}
        if(length)data[0]=(u8_t)seed;
        (void)parse_options(&server,data,(s16_t)length);free(data);
    }
    puts("DHCP security: upstream parser, actual source constants, valid packets and 82176 bounded inputs passed");
}'''


def run(command,env=None,expect=None):
    result=subprocess.run(command,env=env,capture_output=True,text=True)
    if expect is None:
        if result.returncode:
            raise AssertionError(f'Command failed ({result.returncode}): {command}\n{result.stdout}\n{result.stderr}')
    else:
        assert result.returncode, 'Invalid contract unexpectedly configured'
        assert expect in result.stdout+result.stderr, result.stdout+result.stderr
    return result


def reject_source(source,sdk,text):
    source.write_text(text,encoding='utf-8',newline='\n')
    try:S.prepare(sdk)
    except ValueError:return
    raise AssertionError('Unrecognized SDK source was accepted')


def fixture_root(temp):
    """Keep even touched build-system inputs in the disposable test tree."""
    project_root=temp/'project-files'
    for name in ('cmake/sdk_security.cmake','tools/sdk_security.py',
                 'vendor/patches/esp-idf-dhcp.json','vendor/patches/esp-idf-5.5-dhcp-bounds.patch'):
        destination=project_root/name
        destination.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(ROOT/name,destination)
    return project_root


def cmake_contract(temp,project_root,text,case='normal',enabled=True):
    sdk=temp/'sdk';source=sdk/S.SOURCE;source.parent.mkdir(parents=True)
    source.write_text(text,encoding='utf-8',newline='\n')
    component=source.parents[2]
    dummy=component/'dummy.c';dummy.write_text('int fixture_dummy;\n')
    actual='apps/dhcpserver/dhcpserver.c'
    sources=[actual,'dummy.c']
    if case=='foreign':
        foreign=temp/'override/apps/dhcpserver/dhcpserver.c'
        foreign.parent.mkdir(parents=True);foreign.write_text(text,encoding='utf-8')
        sources=[foreign.as_posix(),'dummy.c']
    elif case=='duplicate':sources=[actual,actual,'dummy.c']
    elif case=='missing':sources=['dummy.c']
    elif case=='absolute':
        actual=source.as_posix()
        sources=[actual,dummy.as_posix()]
    elif case!='normal':raise AssertionError(case)
    arguments=' '.join('"'+item+'"' for item in sources)
    (component/'CMakeLists.txt').write_text(f'add_library(lwip STATIC {arguments})\n')
    project=temp/'contract';project.mkdir()
    (project/'fixture-config.cmake').write_text('set(CONFIG_LWIP_DHCPS '+('ON' if enabled else 'OFF')+')\n')
    (project/'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.16)
project(sdk_hook_contract C)
set(PROJECT_DIR "{project_root.as_posix()}")
# ESP-IDF 5.5.4 loads its generated config through nested macros, in this scope.
macro(load_fixture_config)
  include("${{CMAKE_CURRENT_SOURCE_DIR}}/fixture-config.cmake")
endmacro()
macro(process_fixture_components)
  load_fixture_config()
  add_subdirectory("{component.as_posix()}" lwip)
endmacro()
process_fixture_components()
function(idf_build_get_property out key)
  if(NOT key STREQUAL "PYTHON")
    message(FATAL_ERROR "Unexpected property ${{key}}")
  endif()
  set(${{out}} "{sys.executable}" PARENT_SCOPE)
endfunction()
function(idf_component_get_property out component key)
  if(NOT component STREQUAL "lwip" OR NOT key STREQUAL "COMPONENT_LIB")
    message(FATAL_ERROR "Unexpected component property")
  endif()
  set(${{out}} lwip PARENT_SCOPE)
endfunction()
include("{project_root.as_posix()}/cmake/sdk_security.cmake")
get_target_property(final_sources lwip SOURCES)
file(WRITE "${{CMAKE_BINARY_DIR}}/selected.txt" "${{final_sources}}")
file(APPEND "${{CMAKE_BINARY_DIR}}/configure-count.txt" "configured\\n")
# This target only verifies Ninja's regeneration; it never compiles lwIP.
add_custom_target(contract_probe COMMAND "${{CMAKE_COMMAND}}" -E true)
''',encoding='utf-8')
    env=dict(os.environ,IDF_PATH=str(sdk));build=temp/'contract-build'
    expected_error=None
    if enabled and case=='foreign':expected_error='Custom DHCP source'
    if enabled and case in ('duplicate','missing'):expected_error='exactly one lwIP DHCP source'
    result=run(['cmake','-S',str(project),'-B',str(build),'-G','Ninja'],env,expected_error)
    assert source.read_text(encoding='utf-8')==text
    if expected_error:return None
    selected=(build/'selected.txt').read_text().split(';')
    if not enabled:
        assert selected==sources
        assert not (build/'msp-sdk-fixes/dhcpserver.c').exists()
    else:
        expected_action=S.prepare(sdk)[0]
        assert 'MSP DHCP security: '+expected_action in result.stdout
        expected_first=(build/'msp-sdk-fixes/dhcpserver.c').as_posix() if expected_action=='project-overlay' else actual
        assert selected==[expected_first,sources[1]],selected
        if expected_action=='project-overlay':
            assert (build/'msp-sdk-fixes/dhcpserver.c').read_text()==fixed
        else:assert not (build/'msp-sdk-fixes/dhcpserver.c').exists()
    return sdk,source,build,env


with tempfile.TemporaryDirectory(prefix='msp-sdk-security-') as directory:
    temp=Path(directory);project_root=fixture_root(temp)
    sdk=temp/'prepare-sdk';source=sdk/S.SOURCE;source.parent.mkdir(parents=True)
    variants=[('installed',original,action)]
    if action=='project-overlay':variants.append(('already-fixed',fixed,'sdk-already-fixed'))
    for label,text,expected_action in variants:
        source.write_text(text,encoding='utf-8',newline='\n');before=source.read_bytes()
        output=temp/label/'build/msp-sdk-fixes/dhcpserver.c'
        assert S.prepare(sdk,output)[0]==expected_action
        assert source.read_bytes()==before
        if expected_action=='project-overlay':assert output.read_text()==fixed
        else:assert not output.exists()
        for forbidden in (source,temp/'unexpected.c'):
            if expected_action=='project-overlay':
                try:S.prepare(sdk,forbidden)
                except ValueError:pass
                else:raise AssertionError('Unsafe output accepted')
            else:
                assert S.prepare(sdk,forbidden)[0]=='sdk-already-fixed'
                assert source.read_bytes()==before and not (temp/'unexpected.c').exists()
        reject_source(source,sdk,text.replace('static u8_t parse_options(', 'static u8_t parse_options_changed(',1))
        for case in ('normal','absolute','foreign','duplicate','missing'):
            cmake_contract(temp/(label+'-'+case),project_root,text,case)
        cmake_contract(temp/(label+'-disabled'),project_root,text,enabled=False)
    print(f'SDK security: {len(variants)} SDK variants, safe/no-op outputs, actual target provenance, duplicate/missing sources and DHCP-disabled contracts passed')

    for name,value in S.PARSER_CONSTANTS.items():
        changed=re.sub(r'(^\s*#define\s+'+name+r'\s+)'+str(value)+r'\b',
                       lambda match:match[1]+str(value+1),fixed,count=1,flags=re.MULTILINE)
        assert changed!=fixed
        reject_source(source,sdk,changed)
    pad=re.search(r'^#define DHCP_OPTION_PAD[^\r\n]*',fixed,re.MULTILINE)[0]
    for changed in (fixed.replace(pad,'/* '+pad+' */'),fixed+'\n'+pad+'\n',
                    fixed+'\n#undef DHCP_OPTION_PAD\n',fixed.replace(pad,'')):
        reject_source(source,sdk,changed)
    print('SDK security: all 15 parser constants, commented/missing/duplicate definitions and undef drift rejected')

    c=temp/'test.c';c.write_text(prefix+S.parser_definitions(fixed)+S.parser_body(fixed)+main,encoding='utf-8')
    exe=temp/'parser-test'
    run(['cc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie',str(c),'-o',str(exe)])
    print(run([str(exe)]).stdout.strip())
    if action=='project-overlay':
        c.write_text(prefix+S.parser_definitions(fixed)+S.parser_body(original)+'int main(void){dhcps_t s={0};u8_t *p=malloc(1);p[0]=53;return parse_options(&s,p,1);}',encoding='utf-8')
        run(['cc','-std=c11','-fsanitize=address','-no-pie',str(c),'-o',str(exe)])
        bad=subprocess.run([str(exe)],capture_output=True,text=True)
        assert bad.returncode and 'AddressSanitizer' in bad.stderr,'Baseline must reproduce the out-of-bounds read'
        print('SDK security: unpatched baseline bounds failure reproduced in a disposable host process')

    # Check real Ninja automatic regeneration rather than calling cmake twice.
    sdk,source,build,env=cmake_contract(temp/'incremental',project_root,original)
    counter=build/'configure-count.txt'
    run(['cmake','--build',str(build),'--target','contract_probe'],env)
    count=len(counter.read_text().splitlines())
    for name in ('tools/sdk_security.py','vendor/patches/esp-idf-dhcp.json','vendor/patches/esp-idf-5.5-dhcp-bounds.patch'):
        os.utime(project_root/name,None)
        run(['cmake','--build',str(build),'--target','contract_probe'],env)
        current=len(counter.read_text().splitlines());assert current>count,(name,current,count);count=current
    source.write_text(fixed,encoding='utf-8',newline='\n')
    run(['cmake','--build',str(build),'--target','contract_probe'],env)
    current=len(counter.read_text().splitlines());assert current>count
    assert (build/'selected.txt').read_text().split(';')==['apps/dhcpserver/dhcpserver.c','dummy.c']
    source.write_text(fixed.replace(pad,pad+'1'),encoding='utf-8')
    run(['cmake','--build',str(build),'--target','contract_probe'],env,'Unrecognized DHCP parser constant')
    print('SDK security: Ninja regenerated for script/manifest/patch/SDK changes, selected fixed SDK, and rejected invalid SDK on incremental build')

assert installed_source.read_bytes()==installed_before
print('SDK security: installed SDK unchanged; CMake contracts and host sanitizers passed (not a firmware build)')
