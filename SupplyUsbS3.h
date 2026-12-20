#pragma once
#include <Arduino.h>
#include <usb/usb_host.h>
#include "SupplyDiag.h"

// HPLIP-sized Bulk IN URBs; USB packet size remains unchanged.
#ifndef EWS_USB_READ_SIZE
#define EWS_USB_READ_SIZE 8192
#endif
static_assert(EWS_USB_READ_SIZE>=128 && EWS_USB_READ_SIZE<=16384 && EWS_USB_READ_SIZE%64==0, "Invalid EWS read size");

// Dedicated host client: never claims the printer interface or switches the
// existing EspUsbHost bulk queue to management traffic.
class SupplyUsbS3 {
    usb_host_client_handle_t client=nullptr;
    usb_device_handle_t dev=nullptr;
    usb_transfer_t* x=nullptr;
    bool done=false,gone=false,claimed=false,blocked=false;
    esp_err_t submitError=ESP_OK;
    bool timedOut=false;
    uint8_t intf=0;
    static void event(const usb_host_client_event_msg_t* m,void* arg){
        if(m->event==USB_HOST_CLIENT_EVENT_DEV_GONE)static_cast<SupplyUsbS3*>(arg)->gone=true;
    }
    static void finished(usb_transfer_t* t){static_cast<SupplyUsbS3*>(t->context)->done=true;}
    void pump(){if(client)usb_host_client_handle_events(client,pdMS_TO_TICKS(10));}
    bool run(uint8_t ep,size_t n,uint32_t timeout){
        done=false;timedOut=false;
        x->device_handle=dev;x->bEndpointAddress=ep;x->num_bytes=n;x->callback=finished;x->context=this;
        submitError=usb_host_transfer_submit(x);
        if(submitError!=ESP_OK)return false;
        uint32_t t=millis();
        while(!done&&millis()-t<timeout&&!gone){pump();}
        if(!done){
            timedOut=!gone;
            usb_host_endpoint_halt(dev,ep);
            usb_host_endpoint_flush(dev,ep);
            t=millis();while(!done&&millis()-t<1000){pump();delay(1);}
            if(!done){blocked=true;return false;} // never free an in-flight DMA buffer
            if(!gone)usb_host_endpoint_clear(dev,ep);
            return false;
        }
        return !gone&&x->status==USB_TRANSFER_STATUS_COMPLETED;
    }
    void close(){
        if(blocked)return;
        if(x){usb_host_transfer_free(x);x=nullptr;}
        if(claimed){usb_host_interface_release(client,dev,intf);claimed=false;}
        if(dev){usb_host_device_close(client,dev);dev=nullptr;}
        if(client){usb_host_client_deregister(client);client=nullptr;}
    }
public:
    bool query(uint8_t addr,const supplydiag::Interface& i,std::string& raw,const std::string& req){
        if(blocked)return false;
        gone=false;intf=i.number;
        usb_host_client_config_t cfg={};
        cfg.is_synchronous=false;cfg.max_num_event_msg=5;
        cfg.async.client_event_callback=event;cfg.async.callback_arg=this;
        if(usb_host_client_register(&cfg,&client)!=ESP_OK)return false;
        if(usb_host_device_open(client,addr,&dev)!=ESP_OK){close();return false;}
        if(usb_host_interface_claim(client,dev,intf,i.alt)!=ESP_OK){close();return false;}
        claimed=true;
        if(usb_host_transfer_alloc(EWS_USB_READ_SIZE,0,&x)!=ESP_OK){close();Serial.println("[Supplies] EWS allocation failed");return false;}
        // Submit the HTTP request in one URB, as on a normal USB host.
        if(req.size()>EWS_USB_READ_SIZE){close();return false;}
        memcpy(x->data_buffer,req.data(),req.size());
        bool ok=run(i.out,req.size(),1500)&&size_t(x->actual_num_bytes)==req.size();
        if(ok&&req.size()%i.outMps==0)ok=run(i.out,0,1000);
        const uint32_t start=millis();
        uint32_t lastData=start;
        bool allFields=false;
        const char* stopReason=ok?"read limit":"request failed";
        unsigned reads=0,zeros=0,zeroStreak=0;
        int transferStatus=-1;
        while(ok&&millis()-start<15000&&raw.size()<16384){
            const uint32_t idle=millis()-lastData;
            const uint32_t idleLimit=allFields?300u:5000u;
            if(idle>=idleLimit){stopReason=allFields?"all CMYK fields; idle":"idle (no payload)";break;}
            // Round down to the endpoint's MPS; do not extend the 16 KiB raw buffer.
            const size_t n=std::min<size_t>(EWS_USB_READ_SIZE,16384-raw.size())/i.inMps*i.inMps;
            if(!n){stopReason="buffer limit";break;}
            const uint32_t remaining=idleLimit-idle;
            ++reads;
            if(!run(i.in,n,std::min<uint32_t>(remaining,3000))){
                if(done)transferStatus=int(x->status);
                stopReason=gone?"device gone":blocked?"transfer blocked":submitError!=ESP_OK?"submit failed":timedOut?(allFields?"all CMYK fields; idle":"IN timeout"):"IN transfer error";
                break;
            }
            transferStatus=int(x->status);
            const int received=x->actual_num_bytes;
            if(received<=0){
                ++zeros;++zeroStreak;
                const uint32_t pause=supplydiag::ewsBackoffMs(zeroStreak,millis()-lastData,idleLimit,millis()-start);
                if(pause)delay(pause);
                continue;
            }
            zeroStreak=0;
            if(size_t(received)>n){stopReason="invalid length";break;}
            lastData=millis();
            raw.append((const char*)x->data_buffer,received);
            if(PRINTSERVER_DEBUG)Serial.printf("[Supplies] EWS block: %d bytes, total=%u\n",received,unsigned(raw.size()));
            if(supplydiag::complete(raw,false)){stopReason="XML end";break;}
            allFields=supplydiag::hpColorFieldsComplete(raw);
        }
        Serial.printf("[Supplies] EWS IN: %u bytes, %u transfers, %u ZLP, %lu ms, stop=%s, status=%d, submit=0x%x, readSize=%u\n",
            unsigned(raw.size()),reads,zeros,(unsigned long)(millis()-start),stopReason,transferStatus,unsigned(submitError),unsigned(EWS_USB_READ_SIZE));
        close();return ok&&!raw.empty();
    }
};

