// Runs in a separate process against the installed Android engine. No game/GUI initialization.
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/ResourceLoader.h>
#include <ship/resource/archive/ArchiveManager.h>
#include <ship/resource/archive/Archive.h>
#include <fast/resource/ResourceType.h>
#include <fast/resource/factory/TextureFactory.h>
#include <fast/resource/type/Texture.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <cstring>
#include <cstdio>
#include <stdexcept>
#include <dlfcn.h>
#include "soh/Enhancements/BundledMlGraphics.h"
static void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
extern "C" int VerifyCompatibility(const char* configPath){
 try{
  nlohmann::json config;std::ifstream(configPath)>>config;
  Ship::Context::SetAndroidDataRootPath(config["scratch"].get<std::string>());
  auto ctx=Ship::Context::CreateUninitializedInstance("Compatibility Check","compatibility-check","config.json");
  require(ctx&&ctx->InitConfiguration()&&ctx->InitConsoleVariables(),"context init failed");
  if(config.contains("code_mod_binary")){
   auto handle=dlopen(config["code_mod_binary"].get<std::string>().c_str(),RTLD_NOW|RTLD_LOCAL);
   if(!handle){fprintf(stderr,"CODEMOD_LINK_ERROR %s\n",dlerror());throw std::runtime_error("updated code mod cannot link to installed engine");}
   printf("CODEMOD_LINK_CHECK passed (link only; ModInit not called)\n");fflush(stdout);dlclose(handle);
  }
  if(config.contains("bundle_index")){
   const auto packs=BundledMlGraphics::Read(config["bundle_index"].get<std::string>());
   require(packs.size()==7 && std::count_if(packs.begin(),packs.end(),[](const auto& pack){return pack.kind=="graphics";})==6,
           "bundled index must contain six graphics packs and one code pack");
   auto order=BundledMlGraphics::Order(config["bundle_user_order"].get<std::vector<std::string>>(),packs);
   auto names=config["bundle_user_paths"].get<std::map<std::string,std::string>>();
   for(const auto& pack:packs)names[pack.name]=pack.path.generic_string();
   auto planned=config["bundle_base_archives"].get<std::vector<std::string>>();
   for(const auto& name:order)if(names.contains(name))planned.push_back(names.at(name));
   config["archives"]=planned;
   for(auto& entry:config["entries"]){
    auto expected=entry["target_metadata"]["pack"].get<std::string>();
    if(!expected.starts_with("/")){
     auto id=std::filesystem::path(expected).stem().string();require(names.contains(id),"unknown expected bundled target");
     entry["target_metadata"]["pack"]=names.at(id);
    }
   }
   if(config.value("require_reloaded_first",false))require(!order.empty()&&BundledMlGraphics::IsReloaded(order.front()),"Reloaded is not lowest priority");
   printf("BUNDLE_ORDER_CHECK passed: %zu automatically enabled bundle packs\n",packs.size());fflush(stdout);
  }
  std::vector<std::string> paths=config["archives"].get<std::vector<std::string>>();
  require(ctx->InitResourceManager(paths,{},64),"resource manager init failed");
  auto rm=ctx->GetResourceManager();auto loader=rm->GetResourceLoader();
  loader->RegisterResourceFactory(std::make_shared<Fast::ResourceFactoryBinaryTextureV0>(),RESOURCE_FORMAT_BINARY,"Texture",static_cast<uint32_t>(Fast::ResourceType::Texture),0);
  loader->RegisterResourceFactory(std::make_shared<Fast::ResourceFactoryBinaryTextureV1>(),RESOURCE_FORMAT_BINARY,"Texture",static_cast<uint32_t>(Fast::ResourceType::Texture),1);
  auto texture=[&](const std::string& path){auto t=std::dynamic_pointer_cast<Fast::Texture>(rm->LoadResourceProcess(path));require(t!=nullptr,"texture failed to load");return t;};
  std::string mode=config.value("mode","source");size_t originals=0,aliases=0,fallbacks=0;
  rm->SetAltAssetsEnabled(false);
  for(auto& entry:config["entries"]){auto t=texture(entry["source"]);require(t->Width==entry["original"]["width"]&&t->Height==entry["original"]["height"],"original dimensions mismatch");originals++;}
  rm->SetAltAssetsEnabled(true);
  for(auto& entry:config["entries"]){
   std::string source=entry["source"],target=entry["target"];
   auto alias=texture(mode=="original"?source:entry.value("alternate_load_path",source));
   if(mode=="original"){
    require(alias->Width==entry["original"]["width"]&&alias->Height==entry["original"]["height"],"missing-HD fallback failed");fallbacks++;continue;
   }
   auto winning=rm->GetArchiveManager()->GetArchiveFromFile("alt/"+target);
   if(mode=="bundled-only"&&!winning){
    require(alias->Width==entry["original"]["width"]&&alias->Height==entry["original"]["height"],"bundled missing-target fallback failed");fallbacks++;continue;
   }
   auto hd=texture("alt/"+target);
   std::string expected=mode=="fallback"?config["fallback"].get<std::string>():entry["target_metadata"]["pack"].get<std::string>();
   require(winning&&winning->GetPath()==expected,"graphics load order mismatch");
   if(!(alias->Width==hd->Width&&alias->Height==hd->Height&&alias->Type==hd->Type&&alias->Flags==hd->Flags&&alias->HByteScale==hd->HByteScale&&alias->VPixelScale==hd->VPixelScale)){
    fprintf(stderr,"DETAIL %s -> %s: alias %ux%u type=%u flags=%u scales=%g,%g bytes=%u; target %ux%u type=%u flags=%u scales=%g,%g bytes=%u\n",source.c_str(),target.c_str(),alias->Width,alias->Height,(unsigned)alias->Type,alias->Flags,alias->HByteScale,alias->VPixelScale,alias->ImageDataSize,hd->Width,hd->Height,(unsigned)hd->Type,hd->Flags,hd->HByteScale,hd->VPixelScale,hd->ImageDataSize);
    throw std::runtime_error("alias metadata mismatch");
   }
   if(mode=="source")require(alias->Width==entry["target_metadata"]["width"]&&alias->Height==entry["target_metadata"]["height"],"reviewed HD dimensions mismatch");
   require(alias->ImageDataSize==hd->ImageDataSize&&std::memcmp(alias->ImageData,hd->ImageData,hd->ImageDataSize)==0,"alias pixel payload mismatch");aliases++;
  }
  printf("COMPAT_CHECK {\"mode\":\"%s\",\"originals\":%zu,\"aliases_matching_actual_hd_pixels\":%zu,\"missing_hd_fallbacks\":%zu}\n",mode.c_str(),originals,aliases,fallbacks);fflush(stdout);
  Ship::Context::DestroyInstance();return 0;
 }catch(const std::exception& e){fprintf(stderr,"COMPAT_CHECK_ERROR %s\n",e.what());fflush(stderr);Ship::Context::DestroyInstance();return 1;}
}
