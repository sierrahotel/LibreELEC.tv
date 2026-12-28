#!/usr/bin/env python3
"""Compile the real startup failure writer with controlled Kodi adapters and files."""
import argparse
from pathlib import Path
import subprocess
import tempfile
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--sanitize',action='store_true');a=p.parse_args()
with tempfile.TemporaryDirectory(prefix='isa-startup-signal-') as temp:
    d=Path(temp);(d/'kodi').mkdir();(d/'utils').mkdir()
    (d/'CompKodiProps.h').write_text('#pragma once\n#include <string>\nstruct Config { std::string startupFailureToken; };\n')
    (d/'SrvBroker.h').write_text('#pragma once\n#include "CompKodiProps.h"\ninline Config config; struct Props {const Config& GetConfig(){return config;}}; struct CSrvBroker {static Props GetKodiProps(){return {};}};\n')
    (d/'utils/FileUtils.h').write_text('#pragma once\n#include <string>\ninline std::string root; namespace UTILS::FILESYS {inline std::string GetAddonUserPath(){return root;} inline std::string PathCombine(const std::string& a,const std::string& b){return a+"/"+b;} }\n')
    (d/'kodi/Filesystem.h').write_text('''#pragma once
#include <fstream>
#include <cstdio>
#include <stdexcept>
inline bool partial=false, explode=false;
namespace kodi::vfs {
inline std::string TranslateSpecialProtocol(const std::string& s){return s;}
inline bool RenameFile(const std::string& a,const std::string& b){return std::rename(a.c_str(),b.c_str())==0;}
inline bool FileExists(const std::string& s,bool){return std::ifstream(s).good();}
class CFile { std::ofstream file; public:
 bool OpenFileForWrite(const std::string& s,bool){if(explode)throw std::runtime_error("secret");file.open(s);return file.good();}
 long Write(const char* p,size_t n){if(partial)--n;file.write(p,n);return file.good()?n:-1;}
 void Close(){file.close();}
};}
''')
    cpp=d/'test.cpp';cpp.write_text('''#include "decrypters/widevine/StartupFailure.h"
#include <cassert>
#include <iostream>
int main(int argc,char**argv){
 root=argv[1];using DRM::STARTUP_FAILURE::Report;
 assert(!Report("license_http",403));
 config.startupFailureToken="../../invalid";assert(!Report("license_http",403));
 config.startupFailureToken=std::string(32,'a');assert(!Report("license_http",403));
 std::string base=root+"/startup-failure-"+config.startupFailureToken;
 std::ofstream(base+".ready")<<"1";
 assert(Report("license_http",403));
 std::ifstream in(base+".json");std::string text((std::istreambuf_iterator<char>(in)),{});
 assert(text=="{\\"version\\":1,\\"reason\\":\\"license_http\\",\\"http_status\\":403}");
 assert(Report("output_restricted"));
 partial=true;assert(!Report("internal_error"));partial=false;
 explode=true;assert(!Report("internal_error"));explode=false;
 config.startupFailureToken=std::string(31,'a')+"/";assert(!Report("license_http",403));
 std::cout<<"9 startup-signal contract checks passed\\n";
}''')
    exe=d/'test';cmd=['g++','-std=c++17','-I'+str(d),'-I'+str(a.source.resolve()/'src'),str(cpp),'-o',str(exe)]
    if a.sanitize:cmd+=['-fsanitize=address,undefined','-fno-omit-frame-pointer','-g']
    subprocess.run(cmd,check=True);subprocess.run([str(exe),temp],check=True,timeout=15)
