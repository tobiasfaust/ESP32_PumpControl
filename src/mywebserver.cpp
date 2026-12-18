#include "mywebserver.h" 

MyWebServer::MyWebServer(fs::LittleFSFS& sysFS, fs::LittleFSFS& configFS, AsyncWebServer *server, DNSServer* dns): 
        sysFS(sysFS),
        configFS(configFS),
        server(server), 
        dns(dns), 
        DoReboot(false),
        RequestRebootTime(0) {
  
  fsfiles = new handleFiles(server);
  fsfiles->registerLogCallback(std::bind(&BaseConfig::logN, Config, std::placeholders::_1, std::placeholders::_2));
  fsfiles->registerLittleFS(&sysFS, "/web");
  fsfiles->registerLittleFS(&configFS, "/config");

  _wsclientRequests = new std::vector<wsclient_t>();
  
  #ifdef USE_DOIF
    Config->logN(1, "Starting DoIf Module");
    doif = new doIf(configFS);
  #endif

  #ifdef USE_FLOWERCARE
    Config->logN(1, "Starting FlowerCare");
    flowerCare = new flowercareWeb(configFS);
    flowerCare->onLog(std::bind(&BaseConfig::logN, Config, std::placeholders::_1, std::placeholders::_2));
    flowerCare->onScanEnd(std::bind(&MyWebServer::flowerCareOnScanEndCallback, this));
    flowerCare->LoadJsonConfig();
  #endif

  this->ws = new AsyncWebSocket("/ajaxws");

  ElegantOTA.setTargetPartition("webdata");  // Set default partition for OTA LittleFS/SPIFFS updates
  ElegantOTA.setGitEnv(String(GIT_OWNER), String(GIT_REPO), String(GIT_BRANCH), String(GITHUB_RUN).toInt());
  ElegantOTA.setFWVersion(String(Config->GetReleaseName() + " / Build: " + GITHUB_RUN ));
  ElegantOTA.setFWVariant(String(GIT_VARIANT));
  ElegantOTA.setAutoReboot(true);
  ElegantOTA.onStart(std::bind(&MyWebServer::onOTAStart, this));
  ElegantOTA.onProgress(std::bind(&MyWebServer::onOTAProgress, this, std::placeholders::_1, std::placeholders::_2));
  ElegantOTA.onEnd(std::bind(&MyWebServer::onOTAEnd, this, std::placeholders::_1));
  ElegantOTA.begin(server);
  

  server->on("/", HTTP_GET, std::bind(&MyWebServer::handleRoot, this, std::placeholders::_1), nullptr, nullptr);
  server->onNotFound(std::bind(&MyWebServer::handleNotFound, this, std::placeholders::_1));
  
  this->ws->onEvent(std::bind(&MyWebServer::onWsEvent, this, std::placeholders::_1, 
    std::placeholders::_2, 
    std::placeholders::_3, 
    std::placeholders::_4, 
    std::placeholders::_5, 
    std::placeholders::_6 ));

  server->addHandler(ws);
  
  server->serveStatic("/web/", sysFS, "/", "max-age=3600").setDefaultFile("/web/index.html");
  server->serveStatic("/config/", configFS, "/");

  // try to start the server if wifi is connected, otherwise wait for wifi connection
  if (mqtt->GetConnectStatusWifi()) {
    server->begin();
    Config->logN(1, "WebServer has been started ...");
  } else {
    mqtt->improvSerial.onImprovConnected(std::bind(&MyWebServer::onImprovWiFiConnectedCb, this, std::placeholders::_1, std::placeholders::_2));
  }
}

#ifdef USE_OLED
void MyWebServer::SetOled(OLED* oled) {
  this->oled = oled;  
}
#endif

void MyWebServer::onImprovWiFiConnectedCb(const char *ssid, const char *password) {
  server->begin();
  Config->logN(1, "WebServer has been started now ...");
}

void MyWebServer::onOTAStart() {
  // Log when OTA has started
  Config->logN(3, "OTA update started!");
}

void MyWebServer::onOTAProgress(size_t current, size_t final) {
  // Log every 1 second
  if (millis() - ota_progress_millis > 1000) {
    ota_progress_millis = millis();
    Config->logN(4, "OTA Progress Current: %u bytes, Final: %u bytes", current, final);
  }
}

void MyWebServer::onOTAEnd(bool success) {
  // Log when OTA has finished
  if (success) {
    Config->logN(3, "OTA update finished successfully!");
  } else {
    Config->logN(3, "There was an error during OTA update!");
  }
}

void MyWebServer::handleRoot(AsyncWebServerRequest *request) {
  request->redirect("/web/index.html");
}

void MyWebServer::loop() {
  //delay(1); // slow response Issue: https://github.com/espressif/arduino-esp32/issues/4348#issuecomment-695115885
  if (this->DoReboot) {
    if (this->RequestRebootTime == 0) {
      this->RequestRebootTime = millis();
      Config->logN(1, "Request to Reboot, wait 5sek ...");
    }
    if (millis() - this->RequestRebootTime > 5000) { // wait 3sek until reboot
      Config->logN(1, "Rebooting...");
      ESP.restart();
    }
  }

  ElegantOTA.loop();
  this->ws->cleanupClients();

  #ifdef USE_FLOWERCARE
    if (flowerCare) {
      flowerCare->loop();
    }
  #endif
}

void MyWebServer::handleNotFound(AsyncWebServerRequest *request) {
  request->send(404, "text/plain", "404: Not found"); // Send HTTP status 404 (Not Found) when there's no handler for the URI in the request
}

bool MyWebServer::handleReset() {
  Config->logN(3, "deletion of all config files was requested ....");

  bool result = configFS.format();
  if (!result) {
    Config->logN(2, "formatting of config Filesystem failed");
  } else {
    Config->logN(4, "formatting of config Filesystem was successful");
  }
  this->DoReboot = true;

  return result;
}

void MyWebServer::onWsEvent(AsyncWebSocket * server, AsyncWebSocketClient * client, AwsEventType type, void * arg, uint8_t *data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    Config->logN(4, "[Client: %u] WebSocket client connected", client->id());
  
  } else if (type == WS_EVT_DISCONNECT) {
    Config->logN(4, "[Client: %u] WebSocket client disconnected", client->id());
    
    // Remove client from WebSocket client requests if it exists
    for (uint8_t i = 0; i < this->_wsclientRequests->size(); i++) {
      if (this->_wsclientRequests->at(i).ws_id == client->id()) {
        
        #ifdef USE_FLOWERCARE
        if (this->_wsclientRequests->at(i).requestData == wsclient_t::FLOWERCARE_DATA) { flowerCare->onValues(nullptr); }
        #endif
        #ifdef USE_FLOWCONTROL
          if (this->_wsclientRequests->at(i).requestData == wsclient_t::FLOWCONTROL_DATA) { FlowCtrl->onValues(nullptr); }
        #endif

        if (this->_wsclientRequests->at(i).requestData == wsclient_t::ADS1115_DATA) { LevelSensor->onValues(nullptr); }
        if (this->_wsclientRequests->at(i).requestData == wsclient_t::LOG_DATA) { Config->onLogValues(nullptr); }
        
        this->_wsclientRequests->erase(this->_wsclientRequests->begin() + i);
      }
    }
    _wsclientRequests->shrink_to_fit();

  } else if (type == WS_EVT_DATA) {
    String msg(""); msg.reserve(len + 1);
    for (size_t i = 0; i < len; i++) { msg += (char)data[i]; } msg += '\0';
    Config->logN(4, "[Client: %u] WebSocket data received: %s", client->id(), msg.c_str()); 
    
    JsonDocument ret;
    this->processCommand(ret, msg, client->id());
    this->ws->text(client->id(), ret.as<String>());
  }
}

void MyWebServer::processCommand(JsonDocument& ret, String& jsonStr, uint32_t client_id) {
  // This function can be used to process commands received from other sources (e.g., MQTT)
  // For now, it just logs the received command
  Config->logN(4, "Processing command: %s", jsonStr.c_str());

  String action(""), subaction(""), item(""), item2("");
  bool newState = false;
  DeserializationError error = deserializeJson(ret, jsonStr.c_str());
  if (!error) {
      if (ret["cmd"]) {
        if (ret["cmd"]["action"])      { action    = ret["cmd"]["action"].as<String>();}
        if (ret["cmd"]["subaction"])   { subaction = ret["cmd"]["subaction"].as<String>();}
        if (ret["cmd"]["newState"])    { newState  = ret["cmd"]["newState"].as<bool>();}
        if (ret["cmd"]["item"])        { item      = ret["cmd"]["item"].as<String>(); }
        if (ret["cmd"]["item2"])       { item2     = ret["cmd"]["item2"].as<String>(); }
        
    }

    if (action && action == "subscribe") {
      if (subaction && subaction == "flowercare_data") {
        #ifdef USE_FLOWERCARE
          this->_wsclientRequests->push_back({client_id, wsclient_t::FLOWERCARE_DATA});
          flowerCare->onValues(std::bind(&MyWebServer::flowerCareGetValuesCallback, this, std::placeholders::_1, client_id));
        #endif
      } else if (subaction && subaction == "ads1115_data") {
        this->_wsclientRequests->push_back({client_id, wsclient_t::ADS1115_DATA});
        LevelSensor->onValues(std::bind(&MyWebServer::LevelSensorGetValuesCallback, this, std::placeholders::_1, client_id));
      } else if (subaction && subaction == "flowcontrol_data") {
        #ifdef USE_FLOWCONTROL
          this->_wsclientRequests->push_back({client_id, wsclient_t::FLOWCONTROL_DATA});
          FlowCtrl->onValues(std::bind(&MyWebServer::flowControlGetValuesCallback, this, std::placeholders::_1, client_id));
        #endif
      } else if (subaction && subaction == "log_data") {
        this->_wsclientRequests->push_back({client_id, wsclient_t::LOG_DATA});
        Config->onLogValues(std::bind(&MyWebServer::logGetValuesCallback, this, std::placeholders::_1, ret, client_id));
      }
    }

    if (action && action == "reset") {
      if (handleReset()) {
        ret["response"]["status"] = 1;
        ret["response"]["text"] = "all config files deleted successfully";
      } else {
        ret["response"]["status"] = 0;
        ret["response"]["text"] = "deletion of config files failed";
      }
    }

    if(action && action == "reboot") {
      this->DoReboot = true;
      ret["response"]["status"] = 1;
      ret["response"]["text"] = "reboot after 5sec...";
    }

    if(action && action == "GetInitData")  {
      if (subaction && subaction == "status") {
        this->GetInitDataStatus(ret);
        VStruct->getWebJsParameter(ret);
      } else if (subaction && subaction == "navi") {
        this->GetInitDataNavi(ret);
      } else if (subaction && subaction == "baseconfig") {
        Config->GetInitData(ret);
        VStruct->getWebJsParameter(ret);
        ret["js"]["gpio_disabled"] = Config->disabledGPIO.getArrayExcludeIdentifier(BaseConfig::GpioIdentifier::BASECONFIG);
      } else if (subaction && subaction == "valveconfig") {
        VStruct->GetInitData(ret);
        VStruct->getWebJsParameter(ret);
        ret["js"]["gpio_disabled"] = Config->disabledGPIO.getArrayExcludeIdentifier(BaseConfig::GpioIdentifier::VALVES);
      } else if (subaction && subaction == "1wireconfig") {
        VStruct->GetInitData1Wire(ret);
        //VStruct->getWebJsParameter(ret);
      } else if (subaction && subaction == "sensorconfig") {
        LevelSensor->GetInitData(ret);
        //VStruct->getWebJsParameter(ret);
        ret["js"]["gpio_disabled"] = Config->disabledGPIO.getArrayExcludeIdentifier(BaseConfig::GpioIdentifier::SENSOR);
      } else if (subaction && subaction == "relations") {
        ValveRel->GetInitData(ret);
        VStruct->getWebJsParameter(ret);
      } else if (subaction && subaction == "flowcontrol") {
        #ifdef USE_FLOWCONTROL
          FlowCtrl->GetInitData(ret);
          VStruct->getWebJsParameter(ret);
          ret["js"]["gpio_disabled"] = Config->disabledGPIO.getArrayExcludeIdentifier(BaseConfig::GpioIdentifier::FLOWCONTROL);
        #endif
      } else if (subaction && subaction == "flowercare") {
        #ifdef USE_FLOWERCARE
          flowerCare->GetInitData(ret);
          VStruct->getWebJsParameter(ret);
        #endif
      } else if (subaction && subaction == "doif") {
        #ifdef USE_DOIF
          doif->GetInitData(ret);
          VStruct->getWebJsParameter(ret);
        #endif
      } else {
        ret["response"]["status"] = 0;
        ret["response"]["text"] = "unknown subaction";
      }
    }

    if(action && action == "ReloadConfig")  {
      if (subaction && subaction == "baseconfig") {
        Config->LoadJsonConfig();
      } 
        
      if (subaction && subaction == "valveconfig") {
        VStruct->LoadJsonConfig();
      } 
        
      if (subaction && subaction == "sensorconfig") {
        LevelSensor->LoadJsonConfig();
      } 
        
      if (subaction && subaction == "relations") {
        ValveRel->LoadJsonConfig();
      }

      #ifdef USE_FLOWCONTROL
        if (subaction && subaction == "flowcontrol") {
          FlowCtrl->LoadJsonConfig();
        }
      #endif
      #ifdef USE_FLOWERCARE
        if (subaction && subaction == "flowercare") {
          flowerCare->LoadJsonConfig();
        }
      #endif

      #ifdef USE_DOIF
        if (subaction && subaction == "doif") {
          doif->LoadJsonConfig();
        }
      #endif
      
      ret["response"]["status"] = 1;
      ret["response"]["text"] = "new config reloaded sucessfully";
    }

    if(action && action == "handlefiles") {
      fsfiles->HandleRequest(ret);
    }

    #ifdef USE_OLED
      if (oled && action && action == "oled") {
        if (subaction && subaction == "reinit") {
          oled->reinit();
        }
      }
    #endif
     
    #ifdef USE_ADS1115
    if (action && action == "sensor") {
      if (subaction && subaction == "requestMeasurementMoisture") {
        LevelSensor->RequestMeasurementMoisture();
        ret["response"]["status"] = 1;
        ret["response"]["text"] = "Measurement requested";
      }
    }
    #endif

    #ifdef USE_FLOWERCARE
    if (action && action == "flowercare") {
      if (flowerCare && subaction && subaction == "scan") {
        flowerCare->ScanBLE();
        ret["response"]["status"] = 1;
        ret["response"]["text"] = "scan started, please wait 10sec .....";
      }

    if (flowerCare && subaction && subaction == "forceUpdate") {
        if (item && item.length() > 0) {
          if (flowerCare->forceUpdate(item)) {
            ret["response"]["status"] = 1;
            ret["response"]["text"] = "update requested for device with macaddress: " + item;
          } else {
              ret["response"]["status"] = 0;
              ret["response"]["text"] = "device with macaddress: " + item + " not found";
          }
        } else {
          ret["response"]["status"] = 0;
          ret["response"]["text"] = "no macaddress provided";
        }
      }

      if (flowerCare && subaction && subaction == "activateDevice") {
        if (flowerCare->setActive(item, newState)) {
          ret["response"]["status"] = 1;
          ret["response"]["text"] = String("device set to ") + (newState ? "active" : "inactive");
        } else {
          ret["response"]["status"] = 0;
          ret["response"]["text"] = "device not found";
        }
      }
    }
    #endif

    #ifdef USE_DOIF
    if (action && action == "doif") {
      if (subaction && subaction == "activateRelation") {
        if (item && item2 && newState) {
          // item -> mqtttopic, item2 -> port
          if (doif->setActive(item, item2.toInt(), newState)) {
            if (newState) mqtt->Subscribe(item, MyMQTT::DOIF); // do not unsubscribe, because it is possible that the same topic is used by another relation
            ret["response"]["status"] = 1;
            ret["response"]["text"] = (newState ? "relation activated" : "relation deactivated");
          } else {
            ret["response"]["status"] = 0;
            ret["response"]["text"] = "relation not found, please save first";
          }
      
        }
      }
    }
    #endif

    if(action && action == "SetValve") {
      uint8_t port = item.toInt();
      if (item && port > 0 && !VStruct->GetEnabled(port)) { 
        ret["response"]["status"] = 0; 
        ret["response"]["text"] = "Requested Port not enabled. Please enable first!";
      }
      else if (item && port > 0 )  { 
        if (newState) {
          VStruct->SetOn(port); 
        } else { 
          VStruct->SetOff(port); 
        }

        ret["response"]["status"] = 1;
        ret["response"]["text"] =(VStruct->GetState(port)?"Valve is now: ON":"Valve is now: OFF");
        ret["data"][subaction] = (VStruct->GetState(port)?"Set Off":"Set On"); // subaction = button.id
      }
    }

    if(action && action == "EnableValve") {
      uint8_t port = item.toInt();
      if (item && port > 0) {
        if (newState) VStruct->SetEnable(port, true);
        if (!newState) VStruct->SetEnable(port, false);
        ret["response"]["status"] = 1;
        ret["response"]["text"] = (VStruct->GetEnabled(port)?"valve now enabled":"valve now disabled");
      }
    }

    if (action && action == "RefreshWifiAPs") {
      bool result = Config->addWifiBssid(ret, true);  
      ret["response"]["status"] = (result ? 1 : 0);
       ret["response"]["text"] = (result ? "Wifi AP-Scan completed" : "Wifi AP-Scan failed");
    }

    #ifdef USE_I2C
    if (action && action == "RefreshI2C") {
      I2Cdetect->i2cScan();  
      
      ret["data"].to<JsonObject>();
      ret["data"]["showI2C"] = I2Cdetect->i2cGetAddresses();
      ret["response"]["status"] = 1;
      ret["response"]["text"] = "successful";
    }
    #endif
      
    #ifdef USE_ONEWIRE
    if (action && action == "Refresh1Wire") {
      uint8_t ow = VStruct->Refresh1WireDevices();  
      
      String buffer = String(ow) + " (" + String(ow * 8) + ")";
        
      ret["data"].to<JsonObject>();
      ret["data"]["show1Wire"] = buffer;
      ret["response"]["status"] = 1;
      ret["response"]["text"] = "successful";
    }
    #endif

  } else {
    Config->logN(1, "WebSocket data received but not a valid ret string: %s -> %s", jsonStr.c_str(), error.c_str());
    ret["response"]["status"] = 0;
    ret["response"]["text"] = error.c_str();
  }
}

void MyWebServer::GetInitDataNavi(JsonDocument& json){
  json["data"].to<JsonObject>();
  json["data"]["hostname"] = Config->GetMqttRoot();
  json["data"]["releasename"] = Config->GetReleaseName();
  json["data"]["releasedate"] = __DATE__;
  json["data"]["releasetime"] = __TIME__;

  #ifdef USE_ONEWIRE
    if (VStruct->Get1WireCountDevices()==0) { 
      json["data"]["td_1wire_0"]["className"] = "hide"; 
      json["data"]["1wireconfig"]["className"] = "hide";
    }
  #else
    json["data"]["td_1wire_0"]["className"] = "hide";
    json["data"]["1wireconfig"]["className"] = "hide";
  #endif

  #ifndef USE_FLOWERCARE
    json["data"]["td_flowercare"]["className"] = "hide"; 
    json["data"]["flowercare"]["className"] = "hide";
  #endif

  #ifndef USE_FLOWCONTROL
    json["data"]["td_flowcontrol"]["className"] = "hide";
    json["data"]["flowcontrol"]["className"] = "hide";
  #endif

  #ifndef USE_DOIF
    json["data"]["td_doif"]["className"] = "hide";
    json["data"]["doif"]["className"] = "hide";
  #endif

  json["response"].to<JsonObject>();
  json["response"]["status"] = 1;
  json["response"]["text"] = "successful";
}

void MyWebServer::GetInitDataStatus(JsonDocument& json) {
  json["data"].to<JsonObject>();
  json["data"]["ipaddress"] = mqtt->GetIPAddress().toString();
  json["data"]["wifiname"] = (Config->GetUseETH()?"LAN":WiFi.SSID());
  json["data"]["macaddress"] = WiFi.macAddress();
  json["data"]["mqtt_status"] = (mqtt->GetConnectStatusMqtt()?"Connected":"Not Connected");
  json["data"]["uptime"] = uptime_formatter::getUptime();
  json["data"]["freeheapmem"] = ESP.getFreeHeap();
  json["data"]["ValvesCount"] = VStruct->CountActiveThreads();
  json["data"]["fragmentation"] = Config->getFragmentation();
  
  #ifdef USE_I2C
    json["data"]["showI2C"] = I2Cdetect->i2cGetAddresses();
  #else
    json["data"]["tr_i2c"]["className"] = "hide";
  #endif

  #ifdef USE_ONEWIRE
    if (Config->Enabled1Wire()) {
      json["data"]["show1Wire"] = VStruct->Get1WireCountDevices()*8;
    } else { 
      json["data"]["tr_1wire"]["className"] = "hide";
    }
  #else
    json["data"]["tr_1wire"]["className"] = "hide";
  #endif

  if (LevelSensor->GetType() != NONE && LevelSensor->GetType() != EXTERN) { 
    json["data"]["SensorRawValue"] = LevelSensor->GetRaw();
  } else {
    json["data"]["tr_sensRaw"]["className"] = "hide";
  }

  if (LevelSensor->GetType() != NONE) {
    json["data"]["SensorLevel"] = LevelSensor->GetLvl();
  } else {
    json["data"]["tr_sensLvl"]["className"] = "hide";
  }

  #ifdef ESP32
    String rssi = (String)(Config->GetUseETH()?ETH.linkSpeed():WiFi.RSSI());
    if (Config->GetUseETH()) rssi.concat(" Mbps");  
    json["data"]["rssi"] = rssi;
  #else
    json["data"]["rssi"] = WiFi.RSSI();
  #endif

  if (Config->GetUseETH()) {
    json["data"]["tr_bssid"]["className"] = "hide";
  } else {
    json["data"]["bssid"] = (Config->GetUseETH()?"wired LAN":WiFi.BSSIDstr());
  }

  json["response"].to<JsonObject>();
  json["response"]["status"] = 1;
  json["response"]["text"] = "successful";
}

#ifdef USE_DOIF
void MyWebServer::DoIfOnMqttMessage(String& topic, String& msg) {
  doif->onMqttMessage(VStruct, topic, msg);
}
#endif

#ifdef USE_FLOWERCARE
void MyWebServer::flowerCareGetValuesCallback(JsonDocument& json, uint32_t wsclient_id) {
  // sending over WebSocket, has to reformat the json
  JsonDocument wsjson;
  wsjson["data-id"][String(json["address"].as<String>()) + "_temp"] = json["temperature"];
  wsjson["data-id"][String(json["address"].as<String>()) + "_moist"] = json["moisture"];
  wsjson["data-id"][String(json["address"].as<String>()) + "_bright"] = json["brightness"];
  wsjson["data-id"][String(json["address"].as<String>()) + "_fert"] = json["fertility"];
  wsjson["data-id"][String(json["address"].as<String>()) + "_liveupd"] = millis()-2000;  //updatetime 2sec ago
  
  if (json["battery"]) {
    wsjson["data-id"][String(json["address"].as<String>()) + "_bat"] = json["battery"];
    wsjson["data-id"][String(json["address"].as<String>()) + "_fw"] = json["firmwareVersion"];
    wsjson["data-id"][String(json["address"].as<String>()) + "_batupd"] = millis()-2000;  // updatetime 2sec ago
  } 

  wsjson["js"]["esp_uptime"] = millis();
  wsjson["cmd"]["callbackFn"] = "onBleUpdate_Callback";
  wsjson["cmd"]["highlight"] = "true";

  this->ws->text(wsclient_id, wsjson.as<String>());
}

void MyWebServer::flowerCareOnScanEndCallback() {
  Config->logN(3, "FlowerCare scan ended");
  JsonDocument json;
  flowerCare->GetInitData(json);

  json["response"]["status"] = 1;
  json["response"]["text"] = "scan ended";
  
  this->ws->textAll(json.as<String>());
}
#endif

#ifdef USE_FLOWCONTROL
void MyWebServer::flowControlGetValuesCallback(JsonDocument& json, uint32_t wsclient_id) {
  // sending over WebSocket, has to reformat the json
  JsonDocument wsjson;
  JsonArray rows = json.as<JsonArray>();
  for (JsonObject elem : rows) {
    wsjson["data-id"][String(elem["name"].as<String>()) + "_l/min"] = String(elem["l/min"].as<float>(), 2);
    wsjson["data-id"][String(elem["name"].as<String>()) + "_total"] = String(elem["total"].as<float>(), 2);
  }
  wsjson["cmd"]["highlight"] = "true";
  this->ws->text(wsclient_id, wsjson.as<String>());
}
#endif

void MyWebServer::LevelSensorGetValuesCallback(JsonDocument& json, uint32_t wsclient_id) {
  // sending over WebSocket, has to reformat the json
  JsonDocument wsjson;
  JsonArray rows = json.as<JsonArray>();
  for (JsonObject elem : rows) {
    wsjson["data-id"][String(elem["name"].as<String>()) + "_val"] = String(elem["moisture"].as<String>() + "%");
    wsjson["data-id"][String(elem["name"].as<String>()) + "_rawval"] = String(elem["raw"].as<String>());
  }
  wsjson["cmd"]["highlight"] = "true";
  this->ws->text(wsclient_id, wsjson.as<String>());
}

void MyWebServer::logGetValuesCallback(const char* logline, JsonDocument& json, uint32_t wsclient_id) {
  json["logline"] = logline;
  this->ws->text(wsclient_id, json.as<String>());
}
