#ifndef OLED_H
#define OLED_H

#include "commonlibs.h"
#include <Wire.h>
#include "baseconfig.h"

#include "SSD1306Wire.h"
#include "SH1106.h"
#include <sstream>

extern BaseConfig* Config;

class OLED {
   
  public:
    OLED();
    void      loop();
    void      init(uint8_t sda, uint8_t scl, uint8_t i2cAddress, uint8_t type, bool flipvertically);
    
    void      SetLevel(uint8_t Level);
    void      SetDeviceName(String s);
    void      Enable(bool e);
    void      SetIP(String ip);
    void      SetSSID(String ssid);
    void      SetRSSI(int rssi);
    void      SetWiFiConnected(bool c);
    void      SetMqttConnected(bool c);
    void      reinit();
    
    const bool& GetEnabled() const {return enabled;}
    
  private:
    uint8_t   SensorLevel = 0;
    String    DeviceName;
    bool      enabled;
    String    ip = "";
    String    ssid = "";
    int       rssi = 0;
    bool      WiFiConnected = false;
    bool      MqttConnected = false;
    bool      flipvertically = false;
    
    uint8_t   pin_sda = 0;
    uint8_t   pin_scl = 0;
    uint8_t   i2cAddress = 0;
    uint8_t   type = 0;
    
    OLEDDisplay* ssd = nullptr;
    
    void      display_header();
    void      display_wifibars();
    void      display_MqttConnectInfo();
    void      SetLevel(uint8_t Level, bool force);
    void      UpdateAll();
        
};

#endif
