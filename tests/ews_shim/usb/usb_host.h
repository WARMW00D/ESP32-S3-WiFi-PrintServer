#pragma once
#include <string>
#include <vector>
#include <cassert>
#include <algorithm>
#include <Arduino.h>
using esp_err_t=int;
constexpr esp_err_t ESP_OK=0;
using usb_host_client_handle_t=void*;
using usb_device_handle_t=void*;
enum{USB_HOST_CLIENT_EVENT_DEV_GONE=1,USB_TRANSFER_STATUS_COMPLETED=0,USB_TRANSFER_STATUS_CANCELED=3};
struct usb_host_client_event_msg_t{int event;};
struct usb_host_client_config_t {
 bool is_synchronous;int max_num_event_msg;
 struct {void(*client_event_callback)(const usb_host_client_event_msg_t*,void*);void* callback_arg;} async;
};
struct usb_transfer_t {
 usb_device_handle_t device_handle;uint8_t bEndpointAddress;int num_bytes,actual_num_bytes,status;
 void(*callback)(usb_transfer_t*);void* context;uint8_t* data_buffer;
};
extern std::vector<std::string> inputBlocks;
extern std::vector<int> inputLengths,outputLengths;
extern size_t inputIndex;
extern usb_transfer_t* pending;
extern bool holdInput;
extern int frees;
inline esp_err_t usb_host_client_register(const usb_host_client_config_t*,usb_host_client_handle_t* p){*p=(void*)1;return 0;}
inline esp_err_t usb_host_device_open(void*,uint8_t,void** p){*p=(void*)2;return 0;}
inline esp_err_t usb_host_interface_claim(void*,void*,uint8_t,uint8_t){return 0;}
inline esp_err_t usb_host_interface_release(void*,void*,uint8_t){return 0;}
inline esp_err_t usb_host_device_close(void*,void*){return 0;}
inline esp_err_t usb_host_client_deregister(void*){return 0;}
inline esp_err_t usb_host_transfer_alloc(size_t n,int,usb_transfer_t** p){*p=new usb_transfer_t{};(*p)->data_buffer=new uint8_t[n];return 0;}
inline esp_err_t usb_host_transfer_free(usb_transfer_t* t){assert(!pending);delete[] t->data_buffer;delete t;++frees;return 0;}
inline esp_err_t usb_host_transfer_submit(usb_transfer_t* t){assert(!pending);pending=t;return 0;}
inline esp_err_t usb_host_client_handle_events(void*,uint32_t t){
 fakeMillis+=t;
 if(!pending)return 0;
 auto* x=pending;
 if(x->bEndpointAddress&128){
  if(holdInput && inputIndex>=inputBlocks.size())return 0;
  inputLengths.push_back(x->num_bytes);
  std::string b=inputIndex<inputBlocks.size()?inputBlocks[inputIndex++]:std::string{};
  assert(b.size()<=size_t(x->num_bytes));
  std::memcpy(x->data_buffer,b.data(),b.size());x->actual_num_bytes=b.size();
 }else{outputLengths.push_back(x->num_bytes);x->actual_num_bytes=x->num_bytes;}
 x->status=USB_TRANSFER_STATUS_COMPLETED;pending=nullptr;x->callback(x);return 0;
}
inline esp_err_t usb_host_endpoint_halt(void*,uint8_t){return 0;}
inline esp_err_t usb_host_endpoint_flush(void*,uint8_t){
 if(pending){auto* x=pending;pending=nullptr;x->status=USB_TRANSFER_STATUS_CANCELED;x->actual_num_bytes=0;x->callback(x);}return 0;
}
inline esp_err_t usb_host_endpoint_clear(void*,uint8_t){return 0;}
