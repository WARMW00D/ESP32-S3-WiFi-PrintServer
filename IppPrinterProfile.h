#pragma once
#include "IppCodec.h"
#include "PjlCapabilities.h"
namespace mobileprint {
struct PrinterProfile {
  unsigned dpiMask=2; // 2=600, 4=1200
  uint32_t defaultDpi=600;
  bool a4=true;
  std::vector<std::string> inputs,outputs;
  bool supports(uint32_t dpi)const{return dpi==600?(dpiMask&2):dpi==1200?(dpiMask&4):false;}
  bool operator==(const PrinterProfile& o)const{
    return dpiMask==o.dpiMask&&defaultDpi==o.defaultDpi&&a4==o.a4&&inputs==o.inputs&&outputs==o.outputs;
  }
  bool usable()const{return a4&&dpiMask;}
  std::string urfResolution()const{return dpiMask==6?"RS600-1200":dpiMask==4?"RS1200":dpiMask==2?"RS600":"";}
  static std::string safeName(std::string n){
    if(n.empty()||n.size()>64)return {};
    for(char c:n)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return {};
    return n;
  }
  void fromPjl(const pjlcap::Details* d,bool highResolution=true){
    *this=PrinterProfile{};
    if(!d)return;
    if(d->configKnown&&!d->papers.empty())a4=std::find(d->papers.begin(),d->papers.end(),"A4")!=d->papers.end();
    if(d->variablesKnown&&!d->resolutions.empty()){
      dpiMask=0;
      for(auto dpi:d->resolutions){if(dpi==600)dpiMask|=2;if(dpi==1200&&highResolution)dpiMask|=4;}
      defaultDpi=dpiMask&2?600:dpiMask&4?1200:0;
    }
    if(d->configKnown){
      for(const auto& t:d->inputs){auto n=safeName(t.name);if(!n.empty())inputs.push_back(n);}
      for(const auto& t:d->outputs){auto n=safeName(t.name);if(!n.empty())outputs.push_back(n);}
    }
  }
  void resolutions(Response& r,const char* name)const{
    if(dpiMask&2){r.resolution(name,600);name="";}
    if(dpiMask&4)r.resolution(name,1200);
  }
  void trays(Response& r)const{
    // Physical inventory only, not a selectable source. No capacity/size inferred.
    for(size_t i=0;i<inputs.size();++i)
      r.text(0x30,i?"":"printer-input-tray","type=unknown;mediafeed=-2;mediaxfeed=-2;maxcapacity=-2;level=-2;status=0;name="+inputs[i]+";");
    for(size_t i=0;i<outputs.size();++i)
      r.text(0x30,i?"":"printer-output-tray","type=unknown;maxcapacity=-2;remaining=-2;status=0;name="+outputs[i]+";");
  }
};
}
