"""Exercise the production Android refresh, isolated from user files/network."""
from pathlib import Path
import argparse,re,subprocess
p=argparse.ArgumentParser();p.add_argument('--scratch',type=Path,required=True);a=p.parse_args()
r=Path(__file__).resolve().parents[2];w=a.scratch.resolve();w.mkdir(parents=True,exist_ok=True)
source=(r/'soh/soh/ModApi/ModStore/ModStore.cpp').read_text()
def function(name):
 start=source.index('void '+name+'(');end=source.index('{',start)+1;depth=1
 while depth:
  depth+=(source[end]=='{')-(source[end]=='}');end+=1
 return source[start:end]
fixture=r'''
#include <cassert>
#include <filesystem>
#include <mutex>
#include <map>
#include <nlohmann/json.hpp>
#include "soh/soh/ModApi/ModStore/StoreAndroidCatalog.h"
namespace fs=std::filesystem;using Json=nlohmann::json;
enum class SignedDocumentKind{Catalog,AndroidCatalog};
const char* CatalogUrl="desktop";const char* AndroidCatalogUrl="android";const char* StateFileName="state";
struct View{StoreCatalog catalog;std::map<std::string,int> states;std::optional<StoreRelease> newerRelease;bool hasCatalog=false;std::string status;};
View sView;std::mutex sViewMutex;bool sAnnounceNextRefresh=false;int mode=0;Json saved=Json::object();
void SetStatus(const std::string& s){sView.status=s;}
std::optional<std::string> DownloadSignedDocument(const char* url,SignedDocumentKind kind,std::string& error){
 if(std::string(url)=="desktop"){assert(kind==SignedDocumentKind::Catalog);return "desktop";}
 assert(kind==SignedDocumentKind::AndroidCatalog);if(mode==1){error="offline";return std::nullopt;}return "android";
}
std::optional<StoreCatalog> ModStore_ParseCatalog(const std::string& document){
 StoreCatalog c;c.sequence=document=="desktop"?10:20;StoreMod mod;mod.id="turbo";mod.name="Turbo";mod.build.file="turbo.o2r";
 mod.build.url=document=="desktop"?"https://github.com/skijer/Shipwright/releases/download/mods/turbo.o2r":"https://github.com/linkzenic/Unbound-Android-Mods/releases/download/mods/turbo-new.o2r";
 if(mode==2&&document=="android")mod.build.url="https://wrong.example/turbo.o2r";
 c.mods[mod.id]=mod;return c;
}
fs::path ModStore_ModsDirectory(){return "isolated";}
Json LoadJsonFile(const fs::path&){return saved;}void SaveJsonFile(const fs::path&,const Json& s){saved=s;}
using UserCopies=std::map<std::string,std::vector<fs::path>>;
UserCopies FindUserCopies(const StoreCatalog&){return {};}
void ScheduleDuplicateRemoval(const UserCopies&){}
std::map<std::string,int> ReadStates(const StoreCatalog&,const UserCopies&){return {};}
std::optional<StoreRelease> FetchNewerRelease(const std::string&){return {};}
void QueueAnnouncements(const View&){}
@REFRESH@
int main(){
 RefreshNow("");assert(sView.hasCatalog&&sView.catalog.mods.at("turbo").androidBuild);
 assert(sView.catalog.mods.at("turbo").build.url.find("Unbound-Android-Mods/")!=std::string::npos);
 assert(saved["sequence"]==10&&saved["android_sequence"]==20);
 const auto original=sView.catalog.mods.at("turbo").build.url;
 for(int scenario=1;scenario<=3;scenario++){
  mode=scenario;if(mode==3)saved["android_sequence"]=21;
  RefreshNow("");assert(sView.catalog.mods.at("turbo").build.url==original);
  assert(sView.status.find("Could not load Android")!=std::string::npos);
 }
}
'''.replace('@REFRESH@',function('RefreshNow'))
(w/'refresh.cpp').write_text(fixture)
json_include=next(d for d in [Path('/opt/homebrew/include'),r/'libultraship/extern/nlohmann-json/single_include',r/'build-host-tools/_deps/nlohmann_json-src/single_include',Path('/usr/include')] if (d/'nlohmann/json.hpp').exists())
subprocess.run(['c++','-std=c++20','-D__ANDROID__','-fsanitize=address,undefined','-I'+str(r),'-I'+str(json_include),str(w/'refresh.cpp'),'-o',str(w/'refresh')],check=True)
subprocess.run([str(w/'refresh')],check=True)
headers=(r/'soh/soh/OTRGlobals.h').read_text().split('#define M_PIf')[0]
(w/'buttons.cpp').write_text('#include <cstdint>\n#include <cassert>\n#define CONTROLLERBUTTONS_T uint32_t\n'+headers+'\nint main(){uint32_t buttons[]={BTN_CUSTOM_JUMP,BTN_CUSTOM_MODIFIER3,BTN_CUSTOM_MODIFIER4,BTN_CUSTOM_MODIFIER5,BTN_CUSTOM_MODIFIER6,BTN_CUSTOM_MODIFIER7,BTN_CUSTOM_MODIFIER8};for(auto a:buttons)for(auto b:buttons)if(a!=b)assert((a&b)==0);assert(BTN_CUSTOM_JUMP==0x01000000);for(int i=0;i<7;i++)for(int j=i+1;j<7;j++)assert(buttons[i]!=buttons[j]);}\n')
subprocess.run(['c++','-std=c++17',str(w/'buttons.cpp'),'-o',str(w/'buttons')],check=True);subprocess.run([str(w/'buttons')],check=True)
print('PASS: production Android catalog refresh/key-kind routing, desktop-update replacement, offline/rollback/origin preservation, manual-jump and mod-button identities')
