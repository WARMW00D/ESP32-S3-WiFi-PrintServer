#include "IppPrinterProfile.h"
#include <cassert>
#include <cstdio>
using namespace mobileprint;
static Request parse(const Response& wire){
  RequestParser p;
  for(size_t i=0;i<wire.bytes.size();++i)
    assert(p.feed(wire.bytes[i])==(i+1==wire.bytes.size()?1:0));
  return p.request();
}
static bool contains(const Response& r,const char* s){
  return std::search(r.bytes.begin(),r.bytes.end(),s,s+strlen(s))!=r.bytes.end();
}
int main(){
  Request q; q.operation=GetPrinterAttributes;q.id=7;
  Response wire(q,GetPrinterAttributes);wire.text(0x44,"requested-attributes","printer-name");
  wire.text(0x44,"","media-col-database");wire.text(0x44,"","printer-name");wire.end();
  auto parsed=parse(wire);assert(parsed.id==7&&parsed.requested.size()==3&&parsed.wants("printer-name"));
  assert(!parsed.wants("printer-state"));
  Response full(q);size_t start=full.bytes.size();
  full.text(0x42,"printer-name","Printer");
  full.beginCollection("media-col-database");full.member("media-size");full.beginCollection("");
  full.member("x-dimension");full.integer("",21000);full.endCollection();full.endCollection();
  full.beginCollection("");full.member("media-size");full.beginCollection("");full.member("x-dimension");full.integer("",21000);full.endCollection();full.endCollection();
  full.text(0x44,"printer-state-reasons","none");full.text(0x44,"","other");
  AttributeCache cache;assert(cache.build(full,start));
  Response filtered(q);cache.append(filtered,parsed);
  assert(contains(filtered,"media-col-database")&&contains(filtered,"x-dimension")&&!contains(filtered,"printer-state-reasons"));
  // Wire bytes for the selected attributes are identical including nested collections and repeated values.
  Response expected(q);expected.bytes.insert(expected.bytes.end(),full.bytes.begin()+start,full.bytes.end()- (5+strlen("printer-state-reasons")+4+5+5));
  assert(filtered.bytes==expected.bytes);
  parsed.requested={"all","printer-name"};Response all(q);cache.append(all,parsed);assert(all.bytes==full.bytes);
  parsed.requested={"printer-description"};assert(parsed.wants("printer-state")&&!parsed.wants("media-supported"));
  parsed.requested={"job-template"};assert(parsed.wants("printer-resolution-supported")&&!parsed.wants("printer-name"));
  parsed.requested={"unknown-attribute"};Response none(q);cache.append(none,parsed);assert(none.bytes==Response(q).bytes);
  pjlcap::Details d;d.configKnown=true;d.papers={"A4","LETTER"};d.inputs={{"INTRAY1","MP"},{"INTRAY2","PC"}};d.outputs={{"NORMAL","FACEDOWN"}};
  d.variablesKnown=true;d.resolutions={600};d.defaultDpi=600;
  PrinterProfile cp;cp.fromPjl(&d);assert(cp.dpiMask==2&&cp.defaultDpi==600&&cp.urfResolution()=="RS600"&&cp.inputs.size()==2);
  Response trays(q);cp.trays(trays);assert(contains(trays,"INTRAY1")&&contains(trays,"INTRAY2")&&contains(trays,"NORMAL"));
  d.resolutions={300,600,1200};d.defaultDpi=1200;PrinterProfile p2015;p2015.fromPjl(&d);
  assert(!p2015.supports(300)&&p2015.supports(600)&&p2015.supports(1200)&&p2015.defaultDpi==600);
  d.resolutions={1200};p2015.fromPjl(&d);assert(p2015.usable()&&p2015.defaultDpi==1200);p2015.fromPjl(&d,false);assert(!p2015.usable());
  d.papers={"LETTER"};d.resolutions={600};p2015.fromPjl(&d);assert(!p2015.usable());
  p2015.fromPjl(nullptr);assert(p2015.usable()&&p2015.inputs.empty()&&p2015.dpiMask==2);
  printf("PASS: named/group filtering, nested collections, repeated values, resolution intersection, unplug reset\n");
}
