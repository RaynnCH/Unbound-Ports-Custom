from pathlib import Path
import argparse,subprocess
p=argparse.ArgumentParser();p.add_argument('--scratch',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[2];w=a.scratch.resolve();w.mkdir(parents=True,exist_ok=True)
s=(r/'soh/soh/ModApi/UserFiles/UserFiles.cpp').read_text()
def block(prefix,semicolon=False):
 start=s.index(prefix);end=s.index('{',start)+1;depth=1
 while depth:
  depth+=(s[end]=='{')-(s[end]=='}');end+=1
 return s[start:end]+(';' if semicolon else '')
fixture=r'''
#include <cassert>
#include <cstdio>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <filesystem>
#include "soh/soh/ModApi/UserFiles/UserFiles.h"
#define SPDLOG_ERROR(...) ((void)0)
struct ModIdentity{};bool allowed=false;std::filesystem::path selected,original;
bool CanUseFiles(const ModIdentity*){return allowed;}
std::filesystem::path ChooseFile(const ModIdentity*,const char*,const char*,const char*){return selected;}
std::filesystem::path AssetSetup_GetOtherGameRom(){return original;}
@TEMP@
@STRUCT@
@OPEN@
@READ@
@CLOSE@
int main(int argc,char**argv){
 assert(argc==2);std::filesystem::path root=argv[1];original=root/"original";selected=original;
 {std::ofstream f(original);f<<"0123456789";}
 ModIdentity mod;SOHUserFileStream file{};file.structSize=sizeof(file);
 assert(!OpenFor(&mod,"","","",&file));assert(std::filesystem::exists(original));allowed=true;
 assert(OpenFor(&mod,"","","",&file));assert(file.size==10);char data[4]={};
 assert(UserFiles_Read(&file,2,data,3)&&std::string(data,3)=="234");
 assert(!UserFiles_Read(&file,UINT64_MAX,data,1));assert(!UserFiles_Read(&file,9,data,2));
 UserFiles_Close(&file);UserFiles_Close(&file);assert(file.handle==nullptr&&std::filesystem::exists(original));
 selected=root/"temporary";{std::ofstream f(selected);f.seekp((1ULL<<30)+3);f.put('Z');}
 assert(OpenFor(&mod,"","","",&file));assert(file.size==(1ULL<<30)+4&&std::filesystem::exists(selected));
 assert(UserFiles_Read(&file,(1ULL<<30)+3,data,1)&&data[0]=='Z');UserFiles_Close(&file);
 assert(!std::filesystem::exists(selected)&&std::filesystem::exists(original));
 selected=root/"absent";assert(!OpenFor(&mod,"","","",&file));std::filesystem::remove(original);
}
'''
for token,prefix,semi in [('TEMP','bool IsTemporaryPickedFile(',False),('STRUCT','struct OpenedFile {',True),('OPEN','bool OpenFor(',False),('READ','extern "C" bool UserFiles_Read(',False),('CLOSE','extern "C" void UserFiles_Close(',False)]:fixture=fixture.replace('@'+token+'@',block(prefix,semi))
(w/'streams.cpp').write_text(fixture)
subprocess.run(['c++','-std=c++20','-D__ANDROID__','-fsanitize=address,undefined','-I'+str(r),str(w/'streams.cpp'),'-o',str(w/'streams')],check=True)
subprocess.run([str(w/'streams'),str(w)],check=True)
print('PASS: production file-stream permissions, random access beyond 1 GB, overflow/bounds rejection, original-file preservation and temporary-file lifetime/cleanup')
