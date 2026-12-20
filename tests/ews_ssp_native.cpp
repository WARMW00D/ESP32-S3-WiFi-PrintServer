#include "SupplyDiag.h"
#include <cassert>
#include <cstdio>
using namespace supplydiag;
static std::string record(const char* color,int pct,int pages,bool suffix=true) {
    std::string c=color;
    return "<"+c+"Supply><SuppliesStatus>0</SuppliesStatus><PercentRemaining>"+std::to_string(pct)+"</PercentRemaining><PagesRemaining>"+std::to_string(pages)+"</PagesRemaining>"+(suffix?"</"+c+"Supply>":"");
}
int main(){
    const std::string header="HTTP/1.1 200 OK\r\nContent-Type: text/xml\r\n\r\n";
    const std::string first3=record("Black",28,1104)+record("Cyan",41,1085)+record("Magenta",57,2061);
    const std::string ssp=header+"<SuppliesStatusPage xmlns=\"urn:test\">"+first3+record("Yellow",62,1638,false)+"</Y";
    auto snap=hp(ssp);
    assert(snap.partial&&snap.levels.size()==4&&snap.levels.back().percent==62&&snap.levels.back().pages==1638);
    assert(hpHasNumbers(snap)&&hpColorFieldsComplete(ssp)&&!complete(ssp,false));
    auto full=header+"<SuppliesStatusPage>"+first3+record("Yellow",62,1638)+"</SuppliesStatusPage>";
    assert(complete(full,false)&&!hp(full).partial);
    auto deviceBody=first3+record("Yellow",62,1638);
    for(size_t p=0;(p=deviceBody.find("SuppliesStatus",p))!=std::string::npos;)deviceBody.replace(p,14,"Status");
    auto device=header+"<DeviceStatusPage><SuppliesStatus>"+deviceBody+"</SuppliesStatus></DeviceStatusPage>";
    assert(complete(device,false)&&!hp(device).partial&&hpColorFieldsComplete(device));
    auto missing=header+"<SuppliesStatusPage>"+first3+"<YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>16";
    assert(hp(missing).levels.back().pages==-1&&!hpColorFieldsComplete(missing));
    assert(!hpHasNumbers(hp("HTTP/1.1 404 Not Found\r\n\r\n"+full)));
    assert(!hpHasNumbers(hp(header+"<SuppliesStatusPage></SuppliesStatusPage>")));
    auto mono=header+"<SuppliesStatusPage>"+record("Black",28,1104)+"</SuppliesStatusPage>";
    assert(hpHasNumbers(hp(mono))&&complete(mono,false)&&!hpColorFieldsComplete(mono));
    HpCache cache;cache.update(snap,1000);cache.update(hp(missing),2000);
    assert(cache.find("Yellow")->pages.value==1638&&cache.find("Yellow")->pages.stale);
    assert(!cache.find("Yellow")->percent.stale&&cache.find("Yellow")->percent.readAt==2000);
    cache.clear();assert(cache.levels().empty());
    assert(hplipRequest(true).find("GET /hp/device/info_ssp.xml HTTP/1.0\n")==0);
    assert(hplipRequest().find("GET /hp/device/info_device_status.xml HTTP/1.0\n")==0);
    assert(hplipRequest(true).find('\r')==std::string::npos);
    assert(ewsBackoffMs(1,0,5000,0)==2);
    assert(ewsBackoffMs(20,290,300,290)==10);
    assert(ewsBackoffMs(20,10,5000,14990)==10);
    assert(ewsBackoffMs(20,300,300,300)==0);
    puts("PASS: SSP, device status, partial XML, mono, HTTP error, cache, requests, deadline backoff");
}
