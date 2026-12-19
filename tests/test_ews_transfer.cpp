#include "../SupplyUsbS3.h"
#include <cassert>
uint32_t fakeMillis;
MockSerial Serial;
std::vector<std::string> inputBlocks;
std::vector<int> inputLengths,outputLengths;
size_t inputIndex;
usb_transfer_t* pending;
bool holdInput;
int frees;
static void reset(std::vector<std::string> blocks,bool hold=false){
 fakeMillis=0;inputBlocks=blocks;inputLengths.clear();outputLengths.clear();inputIndex=0;holdInput=hold;assert(!pending);
}
int main(){
 supplydiag::Interface i;i.number=1;i.in=0x8b;i.out=0x0b;i.inMps=i.outMps=64;
 SupplyUsbS3 u;
 std::string a="HTTP/1.1 200 OK\r\n\r\n<DeviceStatusPage><SuppliesStatus>";
 a+=std::string(2048-a.size(),' ');
 std::string b="<YellowSupply><PercentRemaining>62</PercentRemaining><PagesRemaining>1626</PagesRemaining></YellowSupply></SuppliesStatus></DeviceStatusPage>";
 std::string raw;
 reset({a,"",b});
 assert(u.query(1,i,raw)&&raw==a+b);
 assert(inputLengths.size()==3&&inputLengths[0]==8192&&inputLengths[1]==8192&&inputLengths[2]==8192);
 assert(outputLengths.size()==1&&outputLengths[0]==int(supplydiag::request().size()));
 auto hp=supplydiag::hp(raw);assert(!hp.partial&&hp.levels.size()==1&&hp.levels[0].pages==1626);
 raw.clear();reset({a});assert(u.query(1,i,raw)&&raw==a&&fakeMillis<6000);
 raw.clear();reset({a},true);assert(u.query(1,i,raw)&&raw==a&&fakeMillis<4000);
 assert(frees==3&&!pending);
}
