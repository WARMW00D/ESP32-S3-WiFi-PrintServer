#include <cstring>
#include <cassert>
#include <iostream>
#include "MobilePrint.h"
using namespace mobileprint;
static smarthome::Status live={true,false,0x18,{{"Black","#000000","unknown",28}}};
static smarthome::Status tele(){return live;}
static bool ready(){return true;}
static bool flush(){return true;}
static void activity(bool){}
static bool writer(const uint8_t*,size_t){return true;}
static std::vector<uint8_t> query(Server& s,uint16_t op,std::initializer_list<const char*> names={},unsigned dpi=0){
  Request req;req.id=42;Response q(req,op);
  q.text(0x45,"printer-uri","ipp://192.168.4.1:631/ipp/print");
  bool first=true;for(auto n:names){q.text(0x44,first?"requested-attributes":"",n);first=false;}
  if(dpi){q.group(2);q.resolution("printer-resolution",dpi);}
  q.end();
  auto p=std::make_shared<Socket>();
  std::string h="POST /ipp/print HTTP/1.1\r\nContent-Type: application/ipp\r\nContent-Length: "+std::to_string(q.bytes.size())+"\r\n\r\n";
  p->input.assign(h.begin(),h.end());p->input.insert(p->input.end(),q.bytes.begin(),q.bytes.end());
  WiFiServer::incoming.push_back(p);
  for(unsigned i=0;i<1000&&p->open;++i){s.poll();++testMillis;}
  assert(!p->open);std::string raw(p->output.begin(),p->output.end());size_t off=raw.find("\r\n\r\n");
  assert(off!=std::string::npos);return {p->output.begin()+off+4,p->output.end()};
}
static bool has(const std::vector<uint8_t>& v,const char* s){return std::search(v.begin(),v.end(),s,s+strlen(s))!=v.end();}
int main(){
  static Server s(writer,ready,flush,activity);s.begin();s.setTelemetry(tele);
  pjlcap::Details d;d.configKnown=true;d.papers={"A4","LETTER"};d.inputs={{"INTRAY1","MP"},{"INTRAY2","PC"}};d.variablesKnown=true;d.resolutions={600};d.defaultDpi=600;
  s.configure(true,true,false,"Printer A","MFG:HP;MDL:A;CMD:PCLXL;",OutputLanguage::PclXL,true,&d,1);
  auto full=query(s,GetPrinterAttributes);
  auto filtered=query(s,GetPrinterAttributes,{"printer-name","printer-state"});
  assert(be16(full.data()+2)==0&&be16(filtered.data()+2)==0);
  assert(has(filtered,"Printer A")&&has(filtered,"printer-state")&&!has(filtered,"media-supported"));
  assert(has(full,"RS600")&&!has(full,"RS300-600")&&has(full,"INTRAY2"));
  assert(has(full,"printer-supply-description")&&has(full,"level=28"));
  auto before=query(s,GetPrinterAttributes,{"marker-levels","printer-supply"});
  live.markers[0].level=17;auto after=query(s,GetPrinterAttributes,{"marker-levels","printer-supply"});
  assert(has(before,"level=28")&&has(after,"level=17"));
  assert(be16(query(s,ValidateJob,{},300).data()+2)==AttributesUnsupported);
  assert(be16(query(s,ValidateJob,{},600).data()+2)==Ok);
  live.port=0x38;assert(has(query(s,GetPrinterAttributes,{"printer-state-reasons"}),"media-empty"));
  d.resolutions={300,600,1200};d.inputs={{"NEWTRAY","PC"}};s.configure(true,false,true,"Printer B","MFG:HP;MDL:B;CMD:PCLXL;",OutputLanguage::PclXL,true,&d,2);
  auto swapped=query(s,GetPrinterAttributes,{"printer-name","urf-supported","printer-input-tray"});
  assert(has(swapped,"Printer B")&&!has(swapped,"Printer A")&&has(swapped,"RS600-1200")&&has(swapped,"NEWTRAY")&&!has(swapped,"INTRAY2"));
  assert(be16(query(s,ValidateJob,{},300).data()+2)==AttributesUnsupported);
  assert(be16(query(s,ValidateJob,{},1200).data()+2)==Ok);
  s.configure(true,false,true,"Printer B","MFG:HP;MDL:B;CMD:PCLXL;",OutputLanguage::Pcl5,true,&d,2);
  assert(!has(query(s,GetPrinterAttributes),"RS600-1200"));
  assert(be16(query(s,ValidateJob,{},1200).data()+2)==AttributesUnsupported);
  s.configure(true,false,true,"Printer B","MFG:HP;MDL:B;CMD:PCLXL;",OutputLanguage::PostScript,true,&d,2);
  assert(has(query(s,GetPrinterAttributes),"RS600-1200"));
  assert(be16(query(s,ValidateJob,{},1200).data()+2)==Ok);
  auto unknown=query(s,GetPrinterAttributes,{"no-such-attribute"});assert(unknown.back()==3&&!has(unknown,"printer-name"));
  printf("PASS: live HTTP/IPP filter: complete %zu B, two attributes %zu B; dynamic markers and hot-swap profile\n",full.size(),filtered.size());
}
