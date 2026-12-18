#include "baseconfig.h"

BaseConfig::BaseConfig(fs::LittleFSFS& configFS) :
  configFS(configFS), 
  mqtt_server ("test.mosquitto.org"),
  mqtt_port(1883),
  mqtt_root("PumpControl"),
  mqtt_basepath(""),
  mqtt_UseRandomClientID(true),
  keepalive(0),
  debuglevel(3),
  pin_sda(DEFAULT_I2C_SDA_PIN),
  pin_scl(DEFAULT_I2C_SCL_PIN),
  pin_1wire(0),
  enable_oled(false),
  oled_type(0),
  oled_flipvertically(false), // false=0°, true=180°
  enable_1wire(false),
  i2caddress_oled(60), //0x3C;
  enable_3wege(false),
  ventil3wege_port(0),
  max_parallel(0),
  useETH(0),
  serial_rx(DEFAULT_SERIAL_RX_PIN),
  serial_tx(DEFAULT_SERIAL_TX_PIN),
  max_threads(0)
  {  
    this->disabledGPIO.setOffset(200); // offset for GPIO numbers
    LoadJsonConfig();
}

void BaseConfig::LoadJsonConfig() {
  // Clear any existing disabled GPIOs completely
  this->disabledGPIO.deleteAll(GpioIdentifier::BASECONFIG);

  // reset certain values because null values in config are allowed
  this->mqtt_basepath = "";
  
  if (configFS.exists("/baseconfig.json")) {
    //file exists, reading and loading
    this->logN(3, "reading baseconfig.json file");
    File configFile = configFS.open("/baseconfig.json", "r");
    if (configFile) {
      this->logN(3, "baseconfig.json is now open");
      ReadBufferingStream stream{configFile, 64};
      stream.find("\"data\":[");
      do {

        JsonDocument elem;
        DeserializationError error = deserializeJson(elem, stream); 
        if (error) {
          this->logN(1, "Failed to parse baseconfig.json data: %s, load default config", error.c_str()); 
        } else {
          // Print the result
          this->logN(5, "parsing partial JSON of baseconfig.json ok"); 
          this->log(5, elem);
          
          if (elem["SelectConnectivity"]){ this->useETH = (elem["SelectConnectivity"].as<String>()=="eth"?1:0); }
          if (elem["SelectLAN"])        { this->LANBoard = elem["SelectLAN"].as<String>(); }  
          if (elem["mqttroot"])         { this->mqtt_root = elem["mqttroot"].as<String>();}
          if (elem["mqttserver"])       { this->mqtt_server = elem["mqttserver"].as<String>();}
          if (elem["mqttport"])         { this->mqtt_port = elem["mqttport"].as<int>();}
          if (elem["mqttuser"])         { this->mqtt_username = elem["mqttuser"].as<String>();}
          if (elem["mqttpass"])         { this->mqtt_password = elem["mqttpass"].as<String>();}
          if (elem["mqttbasepath"])     { this->mqtt_basepath = elem["mqttbasepath"].as<String>();} 
          if (elem["UseRandomClientID"]){ if (elem["UseRandomClientID"].as<String>() == "none") { this->mqtt_UseRandomClientID=false;} else {this->mqtt_UseRandomClientID=true;}}
          if (elem["keepalive"])        { if (elem["keepalive"].as<int>() == 0) { this->keepalive = 0;} else { this->keepalive = _max(elem["keepalive"].as<int>(), 10);}}
          if (elem["debuglevel"])       { this->debuglevel = _max(elem["debuglevel"].as<int>(), 0);}
          if (elem["pinsda"])           { this->pin_sda = (elem["pinsda"].as<int>()) - 200;}
          if (elem["pinscl"])           { this->pin_scl = (elem["pinscl"].as<int>()) - 200;}
          if (elem["pin1wire"])         { this->pin_1wire = (elem["pin1wire"].as<int>()) - 200;}
          if (elem["sel_oled"])         { if (strcmp(elem["sel_oled"], "none")==0) { this->enable_oled=false;} else {this->enable_oled=true;}}
          if (elem["sel_1wire"])        { if (strcmp(elem["sel_1wire"], "none")==0) { this->enable_1wire=false;} else {this->enable_1wire=true;}}
          if (elem["sel_3wege"])        { if (strcmp(elem["sel_3wege"], "none")==0) { this->enable_3wege=false;} else {this->enable_3wege=true;}}
          if (elem["i2coled"])          { this->i2caddress_oled = strtoul(elem["i2coled"], NULL, 16);} // hex convert to dec    
          if (elem["oled_type"])        { this->oled_type = elem["oled_type"].as<int>();} 
          if (elem["oled_flipvertically"]) { this->oled_flipvertically = (elem["oled_flipvertically"].as<String>() == "true"); }
          if (elem["ventil3wege_port"]) { this->ventil3wege_port = elem["ventil3wege_port"].as<int>();}
          if (elem["serial_rx"])        { this->serial_rx = (elem["serial_rx"].as<int>()) - 200;}
          if (elem["serial_tx"])        { this->serial_tx = (elem["serial_tx"].as<int>()) - 200;}
          if (elem["max_threads"])      { this->max_threads = (elem["max_threads"].as<int>()); }
          if (elem["wifibssid"])        { this->setWifiBSSID(elem["wifibssid"].as<String>()); }
        }
      } while (stream.findUntil(",","]"));
    } else {
      this->logN(1, "cannot open existing baseconfig.json config File, load default BaseConfig"); // -> constructor
    }
  } else {
    this->logN(1, "baseconfig.json config File not exists, load default BaseConfig");
  }

  // Data Cleaning
  this->mqtt_root.trim();
  this->mqtt_server.trim();
  this->mqtt_username.trim();
  this->mqtt_password.trim();
  this->mqtt_basepath.trim();
  
  if(this->mqtt_basepath.endsWith("/")) {
    //needed without trailing slash
    this->mqtt_basepath = this->mqtt_basepath.substring(0, this->mqtt_basepath.length()-1); 
  }

  // add disabled GPIOs with speaking identifiers
  this->disabledGPIO.addValue(this->pin_sda, GpioIdentifier::BASECONFIG);
  this->disabledGPIO.addValue(this->pin_scl, GpioIdentifier::BASECONFIG);
  if (this->pin_1wire>0 && this->enable_1wire) { this->disabledGPIO.addValue(this->pin_1wire, GpioIdentifier::BASECONFIG); }
  this->disabledGPIO.addValue(this->serial_rx, GpioIdentifier::BASECONFIG);
  this->disabledGPIO.addValue(this->serial_tx, GpioIdentifier::BASECONFIG);
  if (this->enable_3wege && this->ventil3wege_port>0) { this->disabledGPIO.addValue(this->ventil3wege_port, GpioIdentifier::BASECONFIG); }
    
}

void BaseConfig::setWifiBSSID(String bssid_str) {
  // expect format "00:11:22:33:44:55"
  // Parse MAC address string format "00:11:22:33:44:55"
  uint8_t mac[6];
  if (sscanf(bssid_str.c_str(), "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx", 
         &mac[0], &mac[1], &mac[2], &mac[3], &mac[4], &mac[5]) == 6) {
    for (int i = 0; i < 6; i++) {
      this->wifibssid[i] = mac[i];
    }
  } else {
    this->logN(1, "Invalid BSSID format: %s, expected format: 00:11:22:33:44:55", bssid_str.c_str());
  }
}

bool BaseConfig::isWifiBssidSet() {
  for (int i = 0; i < 6; i++) {
    if (this->wifibssid[i] != 0) {
      return true; // At least one byte is non-zero, BSSID is set
    }
  }
  return false; // All bytes are zero, BSSID is not set
}

const String BaseConfig::GetReleaseName() {
  return String(Release) + "(@" + String(GIT_BRANCH) + ")"; 
}

/* https://cpp4arduino.com/2018/11/06/what-is-heap-fragmentation.html*/
size_t BaseConfig::getFragmentation() {
  return 100 - ESP_GetMaxFreeAvailableBlock() * 100 / ESP.getFreeHeap();
}

bool BaseConfig::addWifiBssid(JsonDocument& json, bool ScanForWifi) {
  char bssid_hex[18];
  sprintf(bssid_hex, "%02X:%02X:%02X:%02X:%02X:%02X",
          this->wifibssid[0], this->wifibssid[1], this->wifibssid[2],
          this->wifibssid[3], this->wifibssid[4], this->wifibssid[5]);
  
  json["data"]["bssid_rows"].to<JsonArray>();
  json["data"]["bssid_rows"][0]["bssid_row"].to<JsonObject>();
  json["data"]["bssid_rows"][0]["bssid_row"]["value"] = "00:00:00:00:00:00";
  if (!this->isWifiBssidSet()) json["data"]["bssid_rows"][0]["bssid_row"]["selected"] = "selected";
  json["data"]["bssid_rows"][0]["bssid_row"]["text"] = "not set";
  
  if (this->isWifiBssidSet() && !ScanForWifi) {
    json["data"]["bssid_rows"][1]["bssid_row"].to<JsonObject>();
    json["data"]["bssid_rows"][1]["bssid_row"]["value"] = String(bssid_hex);
    json["data"]["bssid_rows"][1]["bssid_row"]["selected"] = "selected";
    json["data"]["bssid_rows"][1]["bssid_row"]["text"] = String(bssid_hex);
  }

  if (ScanForWifi) {
    Config->logN(5, "Scanning for WiFi networks...");
    WiFi.scanDelete(); // delete previous scan results to free memory
    int16_t n = WiFi.scanNetworks(false, false, false, 300, 0, WiFi.SSID().c_str()); // start scan only for current connected SSID to speed up the scan
        
    
    for (int i = 0; i < n; i++) {
      char scan_bssid_hex[18];
      sprintf(scan_bssid_hex, "%02X:%02X:%02X:%02X:%02X:%02X",
              WiFi.BSSID(i)[0], WiFi.BSSID(i)[1], WiFi.BSSID(i)[2],
              WiFi.BSSID(i)[3], WiFi.BSSID(i)[4], WiFi.BSSID(i)[5]);
      json["data"]["bssid_rows"][i + 1]["bssid_row"].to<JsonObject>();
      json["data"]["bssid_rows"][i + 1]["bssid_row"]["value"] = String(scan_bssid_hex);
      json["data"]["bssid_rows"][i + 1]["bssid_row"]["text"] = String(scan_bssid_hex) + " (" + WiFi.RSSI(i) + ")";
      if (strcmp(scan_bssid_hex, bssid_hex) == 0) {
        json["data"]["bssid_rows"][i + 1]["bssid_row"]["selected"] = "selected";
      }
      Config->logN(4, "Found WiFi network: %s, BSSID: %s, RSSI: %d\n", WiFi.SSID(i).c_str(), scan_bssid_hex, WiFi.RSSI(i));
    }
    if (n == 0) return false; else return true;
    WiFi.scanDelete(); // delete scan results after use to free memory
  } else { return true; }
}

void BaseConfig::GetInitData(JsonDocument& json) {
  std::ostringstream i2caddress_oled_hex;
  i2caddress_oled_hex << std::hex << std::uppercase << std::setw(2) << std::setfill('0') << (int)this->i2caddress_oled;

  json["data"].to<JsonObject>();
  
  if (this->GetUseETH()) {
    json["data"]["tr_bssid"]["className"] = "hide";
  } else {
    this->addWifiBssid(json);
  }
  
  json["data"]["mqttroot"]    = this->mqtt_root;
  json["data"]["mqttserver"]  = this->mqtt_server;
  json["data"]["mqttport"]    = this->mqtt_port;
  json["data"]["mqttuser"]    = this->mqtt_username;
  json["data"]["mqttpass"]    = this->mqtt_password;
  json["data"]["mqttbasepath"]= this->mqtt_basepath;
  json["data"]["debuglevel"]  = this->debuglevel;
  json["data"]["sel_URCID1"]  = ((this->mqtt_UseRandomClientID)?0:1);
  json["data"]["sel_URCID2"]  = ((this->mqtt_UseRandomClientID)?1:0);
  json["data"]["keepalive"] = this->keepalive;
  json["data"]["GpioPin_serial_rx"] = this->serial_rx + 200;
  json["data"]["GpioPin_serial_tx"] = this->serial_tx + 200;
  
  #ifdef ESP32
    json["data"]["sel_wifi"] = ((this->useETH)?0:1);
    json["data"]["sel_eth"]  = ((this->useETH)?1:0);
  #else
    json["data"]["tr_LAN"]["className"] = "hide";
    json["data"]["SelectLAN"]["className"] = "hide";
  #endif

  #ifdef USE_I2C
    json["data"]["GpioPin_0"] = this->pin_sda + 200;
    json["data"]["GpioPin_1"] = this->pin_scl + 200;
  #else 
    json["data"]["tr_sda"]["className"] = "hide";
    json["data"]["tr_scl"]["className"] = "hide";
  #endif

  #ifdef USE_ONEWIRE
    json["data"]["sel_ow1"] = ((this->enable_1wire)?0:1);
    json["data"]["sel_ow2"] = ((this->enable_1wire)?1:0);
    json["data"]["GpioPin_3"] = this->pin_1wire + 200;
  #else
    json["data"]["tr_owSelect"]["className"] = "hide";
    json["data"]["onewire_0"]["className"] = "hide";
  #endif

  #ifdef USE_OLED
    json["data"]["sel_oled1"] = ((this->enable_oled)?0:1);
    json["data"]["sel_oled2"] = ((this->enable_oled)?1:0);
    json["data"]["i2caddress_oled"] = i2caddress_oled_hex.str();
    json["data"]["oled_rotation"] = this->oled_flipvertically?"true":"false";

    json["data"]["oled_rows"].to<JsonArray>();
    json["data"]["oled_rows"][0]["oled_row"].to<JsonObject>();
    json["data"]["oled_rows"][0]["oled_row"]["value"] = 0;
    json["data"]["oled_rows"][0]["oled_row"]["selected"] = (this->oled_type==0?"selected":"");
    json["data"]["oled_rows"][0]["oled_row"]["text"] = "OLED SSD1306";

    json["data"]["oled_rows"][1]["oled_row"].to<JsonObject>();
    json["data"]["oled_rows"][1]["oled_row"]["value"] = 1;
    json["data"]["oled_rows"][1]["oled_row"]["selected"] = (this->oled_type==1?"selected":"");
    json["data"]["oled_rows"][1]["oled_row"]["text"] = "OLED SH1106";
  #else
    json["data"]["tr_oledSelect"]["className"] = "hide";
    json["data"]["oled_0"]["className"] = "hide";
    json["data"]["oled_1"]["className"] = "hide";
    json["data"]["oled_2"]["className"] = "hide";
  #endif

  json["data"]["sel_3wege_0"] = ((this->enable_3wege)?0:1);
  json["data"]["sel_3wege_1"] = ((this->enable_3wege)?1:0);
  json["data"]["ConfiguredPort_0"] = this->ventil3wege_port;
  json["data"]["max_threads"] = this->max_threads;
  
  json["response"].to<JsonObject>();
  json["response"]["status"] = 1;
  json["response"]["text"] = "successful";
}

void BaseConfig::logN(const int loglevel, const char* format, ...) {
  if (this->GetDebugLevel() < loglevel) return;
  
  va_list args;
  va_start(args, format);
  char buffer[256];
  vsnprintf(buffer, sizeof(buffer), format, args);
  Serial.printf("[Log %d] ", loglevel);
  Serial.println(buffer);
  
  if (this->onLogValuesCallback) {
      this->onLogValuesCallback(buffer);
  }

  va_end(args);
}

void BaseConfig::log(const int loglevel, const char* format, ...) {
  if (this->GetDebugLevel() < loglevel) return;
  
  va_list args;
  va_start(args, format);
  char buffer[256];
  vsnprintf(buffer, sizeof(buffer), format, args);
  
  Serial.printf("[Log %d] ", loglevel);
  Serial.print(buffer);

  if (this->onLogValuesCallback) {
      this->onLogValuesCallback(buffer);
  }

  va_end(args);
}

void BaseConfig::log(const int loglevel, const JsonDocument& json) {
  if (this->GetDebugLevel() < loglevel) return;
  
  Serial.printf("[Log %d] ", loglevel);
  serializeJsonPretty(json, Serial);
  Serial.println();

  if (this->onLogValuesCallback) {
      this->onLogValuesCallback(json.as<String>().c_str());
  }
}

void BaseConfig::onLogValues(std::function<void(const char*)> callback) {
    this->onLogValuesCallback = callback;
}