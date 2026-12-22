#define PROGMEM
#include "DashboardHtml.h"
#include "PortalPacked.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
int main(int argc,char** argv){
    assert(argc==2);
    std::ifstream f(argv[1],std::ios::binary);
    std::string expected((std::istreambuf_iterator<char>(f)),{});
    const std::string token="@PRINTSERVER_VERSION@";
    size_t p=expected.find(token);assert(p!=std::string::npos);
    expected.replace(p,token.size(),PRINTSERVER_VERSION);
    std::vector<uint8_t> out(DASHBOARD_SIZE);
    assert(portalpacked::unpack(DASHBOARD_PACKED,sizeof(DASHBOARD_PACKED),out.data(),out.size()));
    assert(std::string(out.begin(),out.end())==expected);
    assert(!portalpacked::unpack(DASHBOARD_PACKED,sizeof(DASHBOARD_PACKED)-1,out.data(),out.size()));
    assert(!portalpacked::unpack(DASHBOARD_PACKED,sizeof(DASHBOARD_PACKED),out.data(),out.size()-1));
    for(auto marker:{"__LANG__","__HTMLLANG__","__NEXTLANG__","__NEXTLANGLABEL__","/api/status","testOled()","/set-portal-pass","/reset-wifi","/supplies","/airprint","/smart-home","/capabilities"}){
        assert(expected.find(marker)!=std::string::npos);
    }
    std::cout<<"PASS packed dashboard exact UTF-8 bytes, placeholders, routes and OLED; malformed bounds rejected\n";
}
