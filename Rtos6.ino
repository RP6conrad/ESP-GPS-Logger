#include <SD_MMC.h>
#include <sd_defines.h>
#include <sd_diskio.h>
#include <WiFi.h>
#include <WiFiAP.h>
#include <WiFiClient.h>
#include <WiFiGeneric.h>
#include <WiFiServer.h>
#include <WiFiSTA.h>
#include <WiFiType.h>
#include "FS.h"
#include "SPI.h"
#include "sys/time.h"
#include "Arduino.h"
#include "Ublox.h"
#include "E_paper.h"
#include "SD_card.h"
#include "GPS_data.h"
#include "ESP32FtpServerJH.h"
#include "OTA_server.h" 
#include <esp_task_wdt.h>
#include "freertos/task.h"//added V3
#include <driver/rtc_io.h>
#include <driver/gpio.h>
#include <lwip/apps/sntp.h>
#include <esp32-hal.h>
#include <time.h>
#include "Definitions.h"
#include <LittleFS.h>
#include "track_speed.h"
#include "ESP_functions.h"
#include <Preferences.h>


const char* ssid = config.ssid; //WiFi SSID
const char* password = config.password; //WiFi Password
const char* ssid2 = config.ssid2; //WiFi SSID
const char* password2 = config.password2; //WiFi Password
const char* soft_ap_ssid = "ESP32AP"; //accespoint ssid
const char* soft_ap_password = "password"; //accespoint password
const char* netwerkNaam = "esp32"; 
int Wifi_rssi = 0;
//#define MAX_API_KEY_LENGTH 60
//char apiKey[MAX_API_KEY_LENGTH] = ""; // Globale char-array voor je HTTPS-key
Preferences preferences;
bool ap_mode=false;
bool sleep_mode=false;
//bool isUploading=false;
//extern bool reset_boot; 
// Globale variabelen voor het traject en de metingen
Line_2D startLijn;
Line_2D finishLijn;
GPS_point poort1;
GPS_point poort2;
LijnMetingState startState;
LijnMetingState finishState;
Doppler_track result_track_speed;
// Variabelen om de status van de run bij te houden
uint32_t exacteGpsTijdStart = 0;  // Gewogen iTOW start (ms)
uint32_t exacteGpsTijdFinish = 0; // Gewogen iTOW finish (ms)
bool runIsBezig = false;
// Afstand tussen de poorten (wordt eenmalig berekend in setup)
double trajectAfstandMeters = 0.0;
double gemiddeldeSnelheid_mmps;
double doppler_track_speed;
double projected_doppler_track_speed;
double track_speed[10];
double doppler_speed[10];
double projected_doppler_speed[10];
uint8_t track_hour[10];
uint8_t track_minute[10];
double track_time;
LijnPassageResultaat startRes;
LijnPassageResultaat finishRes;
extern RTC_DATA_ATTR int T5_version;
int wait_for_msgType = MT_NAV_DOP; //default, we wait for NAV_DOP  

void setup() {
  Serial.begin(115200);
  initGpsBuffers();   // GPS buffers in IRAM: keeps normal RAM free
  crash_rollback_check();  //3 crashes in a row : back to the other firmware slot
  Serial.print("Actual CPU freq @ boot"); Serial.println (getCpuFrequencyMhz());
  initAdcCal() ;  //read adc calibration efuse reg
  print_wakeup_reason(); //Print the wakeup reason for ESP32, go back to sleep is timer is wake-up source !
 
  const gpio_num_t sd_pins[] = {GPIO_NUM_2, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_15};
  for (auto p : sd_pins) {
    rtc_gpio_hold_dis(p);   // hold loslaten
    rtc_gpio_deinit(p);     // terug naar normale digitale GPIO-functie
  }
  pinMode(2, INPUT_PULLUP);//for SD_MMC mode....
  pinMode(13, INPUT_PULLUP);//DAT3 high: SD-NAND stays in SD mode after a reset via EN
  pinMode(15, INPUT_PULLUP);//CMD
  delay(100);
 // Serial.print("Search SD with GPIO12 low");
  if (T5_version ==T5_VERSION_UNKNOWN) {
    Serial.println("Test SD with GPIO12 low !");
    pinMode(12, OUTPUT);
    digitalWrite(12,LOW);
    delay(50);
    if (SD_MMC.begin("/sdcard", true)) {T5_version = T5_VERSION_V2_3;
    Serial.println("Found SD with GPIO12 low, T5 Version 2.3 !!");
    }
  }  
  pinMode(12, OUTPUT);
  digitalWrite(12, HIGH);
  delay(50);
  if ((SD_MMC.begin("/sdcard", true))&(T5_version==T5_VERSION_UNKNOWN)) {
    T5_version = T5_VERSION_V2_4;
    Serial.println("Found SD with GPIO12 high, T5 Version 2.4 !!");
    }
  if(T5_version==T5_VERSION_UNKNOWN){
    Serial.println("SD not found with GPIO12 high, T5 Version unknown !"); 
   }
  // Start Preferences in read-only modus (false)
  preferences.begin("gps_config", false);
  // Lees de waarden uit. Als een waarde nog niet bestaat in de NVS (bijv. eerste start),
  // wordt automatisch de standaardwaarde (het 2e argument) geladen.
  config.ublox_type = preferences.getUChar("ublox_type", AUTO_DETECT); 
  Serial.print(F("Preferences ublox_type=")); 
  Serial.println(config.ublox_type);

  config.M10_high_nav = preferences.getUChar("M10_high_nav", NO_M10_GPS);
  if (config.M10_high_nav > 3) {
    config.M10_high_nav = 0;
    // Sla direct de gecorrigeerde waarde op
    preferences.putUChar("M10_high_nav", NO_M10_GPS);
  } 
  Serial.print(F("Preferences M10_high_nav=")); 
  Serial.println(config.M10_high_nav);
  // --- LEES DE API KEY UIT ---
  // We halen de string op. Als deze nog niet bestaat, laden we "sk_live_leeg"
  String geladenKey = preferences.getString("api_key", "sk_live_leeg");
  geladenKey.toCharArray(apiKey, MAX_API_KEY_LENGTH);
  // Geen sleutel ingevuld: dan ook geen uploadpogingen. De server weigert ze
  // toch, en elke poging kost een TLS-verbinding (veel RAM) om de 10 s.
  if (apiKey[0] == 0 || strcmp(apiKey, "sk_live_leeg") == 0) {
    apiKeyValid = false;
    Serial.println(F("[Upload] No API key set, auto upload off"));
  }
  // Voor de configpagina alleen de eerste 20 karakters, met puntjes
  apiKeyShort = kortApiKey(String(apiKey));
  Serial.print(F("Preferences API Key Short = "));
  Serial.println(apiKeyShort);
  // Sluit de preferences-namespace netjes af
  preferences.end();

  //print_reset_reason(rtc_get_reset_reason(0));//Find out the reset reason, if no SW-reset-> back to deep sleep !
  // Waarom de ESP opnieuw startte: een inzakkende voeding tijdens het zenden
  // geeft BROWNOUT (9), een gewone start POWERON (1), slaap DEEPSLEEP (8).
  { esp_reset_reason_t rr = esp_reset_reason();
    Serial.printf("Reset reason: %d%s\n", rr, rr == ESP_RST_BROWNOUT ? " (BROWNOUT)" : rr == ESP_RST_PANIC ? " (PANIC)" : rr == ESP_RST_TASK_WDT || rr == ESP_RST_INT_WDT || rr == ESP_RST_WDT ? " (WATCHDOG)" : ""); }
 // if(reset_boot==true) {setCpuFrequencyMhz(80);}
  
  Serial.println("setup Serial");
  Serial.println("Serial Txd is on pin: "+String(TX));
  Serial.println("Serial Rxd is on pin: "+String(RX));
 
  RTC_calibration_bat= FULLY_CHARGED_LIPO_VOLTAGE/RTC_highest_read;//???
  Serial.print("RTC_calibration_bat EEPROM = ");
  Serial.println(RTC_calibration_bat);
  Serial.println("Configuring WDT...");
  esp_task_wdt_init(WDT_TIMEOUT,true);
  esp_task_wdt_add(NULL); //add current thread to WDT watch
  analog_mean = analogRead(PIN_BAT);//fill FIR filter
  SPI.begin(SPI_CLK, SPI_MISO, SPI_MOSI, ELINK_SS); //SPI is used for SD-card and for E_paper display !
  //sdSPI.begin(SDCARD_CLK, SDCARD_MISO, SDCARD_MOSI, SDCARD_SS);//default 20 MHz gezet worden !
  struct timeval tv = { .tv_sec =  0, .tv_usec = 0 };
  settimeofday(&tv, NULL);

  if (!SD_MMC.begin("/sdcard", true)) {  
        sdOK = false;
        Serial.println("No SDCard found!");
        if (!LITTLEFS.begin(FORMAT_LITTLEFS_IF_FAILED)) {
          Serial.println("LITTLEFS Mount Failed");
          return;
        } 
    else {
      Serial.print("LITTLEFS Mounted with success. Total space= ");
      int total_bytes = LITTLEFS.totalBytes();
      int used_bytes = LITTLEFS.usedBytes();
      Serial.print(total_bytes);
      Serial.println(" bytes");
      Serial.print("Free space left= ");
      Serial.print(total_bytes-used_bytes);
      Serial.println(" bytes");
      LITTLEFS_OK = true;
      //Boot_screen();
      loadConfiguration(filename, filename_backup, config);  // load config file
      Serial.print(F("Print config file..."));
      if (sdOK|LITTLEFS_OK) printFile(filename); 
    }
  } 
  else {
        sdOK = true;Serial.println("SDCard found!");
        //int *real_freq=0;
        //sdmmc_host_get_real_freq(SDMMC_HOST_SLOT_1,*real_freq);
        uint64_t cardSize = SD_MMC.cardSize() / (1024 * 1024);
        uint64_t totalBytes=SD_MMC.totalBytes() / (1024 * 1024);
        uint64_t usedBytes=SD_MMC.usedBytes() / (1024 * 1024);
        freeSpace=totalBytes-usedBytes;
       // Serial.printf("SD Card Speed: %d MHz\n", real_freq/1000); 
        Serial.printf("SD Card Size: %lluMB\n", cardSize); 
        Serial.printf("SD Total bytes: %lluMB\n", totalBytes); 
        Serial.printf("SD Used bytes: %lluMB\n", usedBytes); 
        Serial.printf("SD free space: %lluMB\n", totalBytes-usedBytes); 
        testFileIO(SD_MMC, "/test.txt");
        Serial.println(F("Loading configuration..."));// Should load default config 
        loadConfiguration(filename, filename_backup, config); // load config file
        Serial.print(F("Print config file...")); 
        printFile(filename);           
  } 
  RTC_calibration_bat= config.cal_bat;
  Serial.print("RTC_calibration_bat = ");
  Serial.println(RTC_calibration_bat);
  //Short_push12.begin(12,1); //gpio12 now as output for screen V2.4
  Short_push19.begin(19,0);
  Short_push39.begin(39,1);
  // 1. Voer hier je Google Maps coördinaten in van jouw windsurf speed-strip
  poort1 = { config.p1_lat, config.p1_lon }; 
  poort2 = { config.p2_lat, config.p2_lon };
  // 2. Bereken de vaste afstand
  trajectAfstandMeters = berekenAfstandVincenty(poort1, poort2);
  // 3. Genereer automatisch de haakse start- en finishlijn op basis van de vaaras
  TrajectLijnen mijnTraject = genereerLoodrechteLijnen(poort1, poort2);
  startLijn  = mijnTraject.startLijn;
  finishLijn = mijnTraject.finishLijn;
  RTC_screen_orientation = config.screen_orientation;
  Boot_screen();

   if(RTC_voltage_bat<RTC_minimum_voltage_bat){
      RTC_OFF_screen=1;//Simon screen with info text !!!
      char tekst[32] = "";
      sprintf(tekst, "Shutdown low bat  @ %.1f V\n",RTC_minimum_voltage_bat);
      logERR(tekst);
      strcpy(RTC_Sleep_txt,"Shut down Low Bat !");
      Shut_down();
   }
  /*
  if(reset_boot==true){
      RTC_OFF_screen=1;//Simon screen with info text !!!
      char tekst[32] = "";
      sprintf(tekst, "Sleep after reset");
      logERR(tekst);
      strcpy(RTC_Sleep_txt,"Shutdown after reset!");
      Shut_down();
  }
  */
  setCpuFrequencyMhz(240);
  Update_screen(BOOT_SCREEN);
  Serial.print("Actual CPU freq before Wifi.begin(): "); Serial.println (getCpuFrequencyMhz());
  // Koppel de event handler
  WiFi.onEvent(OnWiFiEvent);
  WiFi.onEvent(OnWiFiDisconnectReason, SYSTEM_EVENT_STA_DISCONNECTED);
  WiFi.setHostname(netwerkNaam);
  WiFi.mode(WIFI_STA);
  zetWifiProtocol();
  WiFi.begin(ssid, password);
  Serial.print("T5 MAC adress: ");
  WiFi.macAddress(mac);
  actual_ssid=ssid;
 
  Serial.println("search SSID1");
  Search_for_wifi(); 
   if ((WiFi.status() != WL_CONNECTED)&(ap_mode==false)) {
    WiFi.disconnect();
    WiFi.begin(ssid2, password2);
    actual_ssid=ssid2;  
    wifi_search=10;
   }
  if(ap_mode==false) {
    Serial.println("search SSID2");
    Search_for_wifi();
    }

  if(ap_mode==true){
    WiFi.disconnect();
    WiFi.mode(WIFI_AP);
    WiFi.softAP(soft_ap_ssid,soft_ap_password);
    wifi_search=120;
    Serial.println("search AP");
    Search_for_wifi();
  }
  
  if((WiFi.status()== WL_CONNECTED)|SoftAP_connection){
      actual_ssid=WiFi.SSID();
      Serial.println("");
      Serial.print("Connected to ");
      Serial.println(actual_ssid);
      Serial.print("IP address: ");
      Serial.println(IP_adress);
      Serial.print("Actieve Hostname op ESP32: ");
      Serial.println(WiFi.getHostname()); 
      Wifi_on=true;
      ftpSrv.begin("esp32","esp32");    //username, password for ftp
      OTA_setup();  //start webserver for over the air update
      }
  else{
      detachInterrupt(GO_TO_SLEEP_GPIO);
      Serial.println("No Wifi connection !");
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      Wifi_on=false;
      SoftAP_connection=false;
      Update_screen(GPS_INIT_SCREEN); 
      GPS_OK = setupGPS();
      Update_screen(GPS_INIT_SCREEN);
      }
  delay(100); 
  //Create RTOS task, so logging and e-paper update are separated (update e-paper is blocking, 800 ms !!)
  //xTaskCreate(
  xTaskCreatePinnedToCore(  
                    taskOne,          /* Task function. */
                    "TaskOne",        /* String with name of task. */
                    10000,            /* Stack size in bytes. */
                    NULL,             /* Parameter passed as input of the task */
                    1,                /* Priority of the task, 2 has higher priority then 1 ! */
                    &t1,  //&t1,
                    1);            /* Task handle. */
 
 // xTaskCreate(
  xTaskCreatePinnedToCore( 
                    taskTwo,          /* Task function. */
                    "TaskTwo",        /* String with name of task. */
                    10000,            /* Stack size in bytes was 10000, but stack overflow on task 2 ?????? now 20000. */
                    NULL,             /* Parameter passed as input of the task */
                    1,                /* Priority of the task. */
                    &t2,//&t2,
                    0);            /* Task handle. */

  // 1. Maak de Mutex aan voor de upload-taak (scan en upload van de SD-kaart)
  fileSystemMutex = xSemaphoreCreateMutex();
#ifdef AUTO_UPLOAD_SPEEDSURF
  // 2. Start de upload-taak op KERN 0 if set in config
  if ((fileSystemMutex != NULL)&(config.auto_upload_speedsurf)&(Wifi_on)) {
    xTaskCreatePinnedToCore(
      uploadTask,             // De functie die hieronder is gedefinieerd
      "UploadTask",           // Naam van de taak (voor debugging)
      8192,                   // Stack size in bytes (ruim genoeg voor WiFiClientSecure)
      NULL,                   // Parameter die je eventueel meegeeft (niet nodig)
      1,                      // Prioriteit van de taak (laag, GPS heeft voorrang)
      &UploadTaskHandle,      // De globale handle
      0                       // <--- Kern 0 (Kern 1 draait je GPS-logger en Webserver)
    ); 
    Serial.println("Upload-manager succesvol gestart op Kern 0.");
  }
#endif   
}

void loop() { 
  vTaskDelay(1);         //dit moet normaal volstaan voor watchdog
  esp_task_wdt_reset();  //en dit... Al de rest opkuisen
  Update_bat();
  crash_rollback_loop();
  delay(100); 
}

void taskOne( void * parameter )
{
 esp_task_wdt_add(NULL);              // deze taak aanmelden

 while(true){ 
   vTaskDelay(1);         //dit moet normaal volstaan voor watchdog
   esp_task_wdt_reset();  //en dit... Al de rest opkuisen
   //while(true){delay(100);}//test watchdog
   // Tijdens een upload elke halve seconde: bytes bij TCP, RSSI en vrije heap.
   // De laatste regel vóór "disconnected" is de echte RSSI op dat moment (na
   // de drop geeft WiFi.RSSI() 0), en bytes die stilstaan terwijl de Wi-Fi
   // nog verbonden is, laten zien of de link al stil was vóór de drop.
   static unsigned long uploadLog = 0;
   if (isUploading && (millis() - uploadLog) >= 500) {
     uploadLog = millis();
     Serial.printf("[Upload] %u B, RSSI %d, heap %u\n", (unsigned)uploadBytes, WiFi.RSSI(), ESP.getFreeHeap());
   }
   #if defined (GPIO12_ACTIF)
   if (Short_push12.Button_pushed())GPIO12_screen++;//toggle screen
   if (GPIO12_screen>config.gpio12_count)GPIO12_screen=0;
   if (Long_push12.Button_pushed()){ s10.Reset_stats(); s2.Reset_stats();a500.Reset_stats();} //resetten stats   
   #endif
    if(Long_push39.Button_pushed()|Long_push19.Button_pushed()) {
      sleep_mode=true;
      Serial.println("task one delete");vTaskDelete(NULL);
      }//to prevent gps boot in task one....
    if(web_sleep_request&((millis()-web_sleep_millis)>WEB_SLEEP_DELAY)&(!isUploading|((millis()-web_sleep_millis)>WEB_SLEEP_MAX_WAIT))) {  //POST /sleep, same off path as a long push
      sleep_mode=true;
      Serial.println("sleep from web, task one delete");vTaskDelete(NULL);
      }
    static int actual_speed_field=0;  
    if (Short_push39.Button_pushed()|Short_push19.Button_pushed()){  
      if(config.Stat_screens_time==0)stat_count++;
      else actual_speed_field++;
      }
    if (actual_speed_field>config.speed_count) actual_speed_field=0;
    if (stat_count>config.screen_count)stat_count=0;
    config.field_actual=config.speed_screen[actual_speed_field];
    Field_choice=((Short_push39.long_pulse|Short_push19.long_pulse)&(config.Stat_screens_time!=0));//10s wachttijd voor menu field keuze....
   // SoftAP: once a phone has left, keep the AP and the web server up only while web
   // requests keep coming (an app pings every 15 s, a browser loads pages), so a phone
   // can come back without a magnet restart. A phone that joins again by itself
   // (ESP32AP saved in its settings) and asks nothing does not count: AP_GRACE_MS after
   // the phone left and AP_HTTP_WINDOW_MS after the last request, the AP ends as before.
   unsigned long apLeft = apLeftAt;  //read once, before millis(): the Wi-Fi event task writes it
   unsigned long apNow = millis();
   if(ap_mode&Wifi_on&SoftAP_connection&(apLeft!=0)&((apNow-apLeft)>AP_GRACE_MS)&((apNow-lastHttpMs)>AP_HTTP_WINDOW_MS)){
        Serial.println("No web request since a phone left the soft AP, Wi-Fi off");
        SoftAP_connection = false;
        apLeftAt = 0;
        }
   // Valt de Wi-Fi (station) weg, geef de verbinding dan eerst de tijd om terug
   // te komen in plaats van meteen naar de GPS-stand te gaan: een korte
   // onderbreking (drukte op de webserver, telefoonhotspot, zwak signaal) is
   // zo meestal binnen enkele seconden hersteld. Elke WIFI_OPNIEUW_MS een nieuwe
   // poging; met een upload in de wachtrij is het geduld WIFI_HERSTEL_MS,
   // anders WIFI_TERUG_MS.
   static unsigned long wifiWegSinds = 0, wifiPoging = 0;
   bool wifiHerstel = false;
   if((WiFi.status() != WL_CONNECTED)&(Wifi_on==true)&(SoftAP_connection==false)){
        const unsigned long geduld = uploadWachtrij ? WIFI_HERSTEL_MS : WIFI_TERUG_MS;
        if (wifiWegSinds == 0) {
          wifiWegSinds = wifiPoging = millis();
          Serial.printf("[WiFi] Verbinding weg, %lu s om terug te komen%s\n", geduld / 1000,
                        uploadWachtrij ? " (upload klaar)" : "");
          WiFi.reconnect();
        } else if (millis() - wifiPoging > WIFI_OPNIEUW_MS) {
          wifiPoging = millis();
          Serial.printf("[WiFi] Nieuwe poging na %lu s\n", (millis() - wifiWegSinds) / 1000);
          WiFi.reconnect();
        }
        wifiHerstel = (millis() - wifiWegSinds) < geduld;
        if (!wifiHerstel) Serial.println(uploadWachtrij ? "[WiFi] Niet teruggekomen, upload volgende keer"
                                                        : "[WiFi] Niet teruggekomen, naar GPS-stand");
        }
   else if (WiFi.status() == WL_CONNECTED) {
        if (wifiWegSinds) Serial.printf("[WiFi] Weer verbonden na %lu s\n", (millis() - wifiWegSinds) / 1000);
        wifiWegSinds = 0;
        }
   if (wifiHerstel) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }  //nog geen GPS: die start pas als de Wi-Fi echt uit gaat
   if((WiFi.status() != WL_CONNECTED)&(Wifi_on==true)&(SoftAP_connection==false)&!wifiHerstel){
        Serial.println("No Wifi connection !");
        server.close();
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        Wifi_on=false; 
        Delete_uploadTask();
        sntp_stop();//no messing around with time synchronization anymore, EPOCH time is set to 0 !!! 
        printLocalTime();
        NTP_time_set=false;
        if(!GPS_OK) {
          GPS_OK = setupGPS();
        }
       }
   if((WiFi.status() == WL_CONNECTED)|SoftAP_connection){
        ftpSrv.handleFTP();        //make sure in loop you call handleFTP()!! 
        // Geen dnsServer.processNextRequest() meer: de DNS-server wordt nergens
        // gestart, maar elke aanroep vroeg wel 1460 bytes (WiFiUDP::parsePacket).
        // Tijdens een HTTPS-upload is het geheugen krap; mislukte die vraag, dan
        // herstartte de logger (abort op core 1).
        server.handleClient();
        ftpStatus=ftpSrv.cmdStatus;//for e-paper
        // Init and get the time if WLAN, create "Archive" dir if not present
        if(WiFi.status() == WL_CONNECTED){
          Wifi_rssi = WiFi.RSSI();
          if(NTP_time_set==0){
            configTime(0,0,"pool.ntp.org");
            setenv("TZ",TimeZone,1);
            tzset();
            delay(500); //wait for getting NTP time
            printLocalTime();
            NTP_time_set=true;
            }
          if(!SD_MMC.exists("/Archive")&sdOK){
              SD_MMC.mkdir("/Archive");
              }
          }
          #if defined USE_AUTO_OTA_UPDATE
          if ((millis() - OTA_CHECK_INTERVAL) > _lastOTACheck) {
            _lastOTACheck = millis();
            checkFirmwareUpdates();
          }
          #endif
        #if defined (STATIC_DEBUG)
        msgType = processGPS(); //debug purposes
        static int testtime;
        if((millis()-testtime)>1000){
              testtime=millis();
              Set_GPS_Time(config.timezone);
              config.timezone++;
              }
        #endif
        }
   else {msgType = processGPS(); //only decoding if no Wifi connection
          //while (Serial2.available()) { Serial.print(char(Serial2.read()));}
          if((millis()-last_gps_msg)>TIME_OUT_NAV_PVT){trouble_screen=true;}//check for time out nav-pvt msg
          else {trouble_screen=false;}
          }
       
 if ((msgType == MT_NAV_COV)&(config.logUBX)) {wait_for_msgType = MT_NAV_COV;}//only if ubx nav cov is activ, we wait for nav cov !!
 if (msgType == wait_for_msgType){      //Logging after NAV_DOP, ublox sends first NAV_PVT, and then NAV_DOP. 
        if((ubxMessage.navPvt.numSV>=MIN_numSV_FIRST_FIX)&((ubxMessage.navPvt.sAcc/1000.0f)<MAX_Sacc_FIRST_FIX)&(ubxMessage.navPvt.valid>=7)&(GPS_Signal_OK==false)){
              GPS_Signal_OK=true;
              first_fix_GPS=millis()/1000;
              }
        if(GPS_Signal_OK==true){
              GPS_delay++;
              }
        if ((Time_Set_OK==false)&(GPS_Signal_OK==true)&(GPS_delay>(TIME_DELAY_FIRST_FIX*config.sample_rate))){//vertraging Time_Set_OK is nu 10 s!!
          static float avg_speed = 0.0f; // filter gem. snelheid laatste 10 metingen in mm/s 0.1 + 0.9
          avg_speed = (avg_speed * 0.9f) + ((float)ubxMessage.navPvt.gSpeed * 0.1f);
          if(avg_speed>(config.start_logging_speed*1000)){
            if(Set_GPS_Time(config.timezone)){            
                Time_Set_OK=true;
                Shut_down_Save_session=true;
                start_logging_millis=millis();
                Open_files();//only start logging if GPS signal is OK
                stat_count=0; //always start with first stat_screen !!
                }
          }      //    Alleen speed>0 indien snelheid groter is dan 1m/s + sACC<1 + sat<5 + speed>35 m/s !!!
        }
        if ((sdOK|LITTLEFS_OK)&(Time_Set_OK==true)&(nav_pvt_message>10)&(nav_pvt_message!=old_message)){
                  old_message=nav_pvt_message;
                  //last_gps_msg=millis();
                  gps_speed=ubxMessage.navPvt.gSpeed; //hier alles naar mm/s !!
                  static int last_flush_time=0;
                  if((millis()-last_flush_time)>60000){
                      Flush_files();
                      last_flush_time=millis();
                      }
                  if((ubxMessage.navPvt.numSV<=MIN_numSV_GPS_SPEED_OK)|((ubxMessage.navPvt.sAcc/1000.0f)>MAX_Sacc_GPS_SPEED_OK)|(ubxMessage.navPvt.gSpeed/1000.0f>MAX_GPS_SPEED_OK)){
                      gps_speed=0;
                      } 
                  Log_to_SD();//hier wordt ook geprint naar serial !!
                  Ublox.push_data(ubxMessage.navPvt.lat/10000000.0f,ubxMessage.navPvt.lon/10000000.0f,gps_speed);  
                  Lipo_status(); //save Lipo voltage to .txt for every hour 
                  // Vertaal binaire data naar leesbare double eenheden
                  double latNu = (double)ubxMessage.navPvt.lat / 10000000.0;
                  double lonNu = (double)ubxMessage.navPvt.lon / 10000000.0;
                  uint32_t iTOW_nu = ubxMessage.navPvt.iTOW;

                  // Voer de live data in de twee poortfuncties
                  startRes  = controleerLijnPassage(latNu, lonNu, iTOW_nu, startLijn, startState);
                  finishRes = controleerLijnPassage(latNu, lonNu, iTOW_nu, finishLijn, finishState);
                  //500 m track auto setting coordinates if still 0 in config !!
                  //Minimal run from 650 m, where average speed last 500 m exceed 5 m/s
                  if((config.p1_lat<0.1)&(M500.m_speed>5000.0)&(Ublox.alfa_distance/1000>650.0)){
                    Auto_set_track();
                    }
                  // --- DETECTIE EN BEREKENING --- 
                  // 1. Startlijn passage
                  if (startRes.isLijnGepasseerd && !runIsBezig) {
                        exacteGpsTijdStart = startRes.gewogen_iTOW;
                        runIsBezig = true;
                        Serial.println("\n[START] Startlijn overschreden! Timer loopt...");
                    }
                 if (runIsBezig){
                    track_time = (double)(iTOW_nu-exacteGpsTijdStart)/1000;
                  }
                  result_track_speed=doppler_speed_calculation(ubxMessage.navPvt.gSpeed,ubxMessage.navPvt.heading,startLijn.start_finishRad,ubxMessage.navPvt.iTOW,runIsBezig);
                  doppler_track_speed = result_track_speed.doppler_track_speed;
                  projected_doppler_track_speed = result_track_speed.doppler_projected_track_speed;
                  // 3. Finishlijn passage & Snelheidsberekening, minimaal 5 s run om glitch te vermijden
                  if (finishRes.isLijnGepasseerd && runIsBezig) {
                        exacteGpsTijdFinish = finishRes.gewogen_iTOW;
                        runIsBezig = false; // Run voltooid
                        // VAARTIJD BEREKENEN: het verschil in milliseconden omrekenen naar seconden
                        double vaartijd_Seconden = (double)(exacteGpsTijdFinish - exacteGpsTijdStart)/1000;
                        // GEMIDDELDE SNELHEID BEREKENEN (m/s)
                        gemiddeldeSnelheid_mmps = trajectAfstandMeters*1000 / vaartijd_Seconden; 
                        getLocalTime(&tmstruct, 0);
                        track_hour[0]=tmstruct.tm_hour; 
                        track_minute[0]=tmstruct.tm_min; 
                        track_speed[0]= gemiddeldeSnelheid_mmps;
                        doppler_speed[0]= doppler_track_speed;
                        projected_doppler_speed[0]= projected_doppler_track_speed;
                        
                        sort_track(track_speed,doppler_speed,projected_doppler_speed,10,track_hour,track_minute);
                        /*
                        Serial.println("\n=========================================");
                        Serial.println("       >>> RUN SUCCESVOL VOLTOOID <<<     ");
                        Serial.print(" Trajectafstand : "); Serial.print(trajectAfstandMeters, 2); Serial.println(" meter");
                        Serial.print(" Exacte Vaartijd: "); Serial.print(vaartijd_Seconden, 3); Serial.println(" seconden");
                        //Serial.print(" GEM. SNELHEID  : "); Serial.print(gemiddeldeSnelheidKmu, 3); Serial.println(" km/u");
                        Serial.println("=========================================\n");
                        */
                        // Reset de states handmatig voor een eventuele volgende run op de terugweg
                        startState.eersteFixIngevuld = false;
                        finishState.eersteFixIngevuld = false;
                        // Toggle finish en start lijn om track in 2 richtingen te meten
                       GPS_point dummy =  poort1;
                        poort1 = poort2;
                        poort2 = dummy;
                        // 2. Bereken de vaste afstand
                        trajectAfstandMeters = berekenAfstandVincenty(poort1, poort2);
                        // 3. Genereer automatisch de haakse start- en finishlijn op basis van de vaaras
                        TrajectLijnen mijnTraject = genereerLoodrechteLijnen(poort1, poort2);
                        startLijn  = mijnTraject.startLijn;
                        finishLijn = mijnTraject.finishLijn;
                        }

                  run_count=New_run_detection(ubxMessage.navPvt.heading/100000.0f,S2.avg_s); 
                  alfa_window=Alfa_indicator(M250,M100,ubxMessage.navPvt.heading/100000.0f);
                  if(run_count!=old_run_count)Ublox.run_distance=0;
                  old_run_count=run_count;        
                  M100.Update_distance(run_count);
                  M250.Update_distance(run_count);
                  M500.Update_distance(run_count);
                  M1852.Update_distance(run_count);
                  S1.Update_speed(run_count); 
                  S2.Update_speed(run_count); 
                  //s2.Update_speed(run_count);      
                  S10.Update_speed(run_count);
                  //s10.Update_speed(run_count);
                  S1800.Update_speed(run_count);
                  S3600.Update_speed(run_count);
                  A250.Update_Alfa(M250);
                  A500.Update_Alfa(M500);
                  //a500.Update_Alfa(M500);
                  //M_500.Update_Track();
                  if(S2.avg_s>4000) S10_previous_run=S10.s_max_speed;//only update to new run value if actual speed > 4 m/s
                  }     
      } 
     else if( msgType == MT_NAV_PVT )  { //order messages in ubx should be ascending !!!
          last_gps_msg=millis(); 
          if(Time_Set_OK==true){
                nav_pvt_message++;
                }
          }      
      else if( msgType == MT_NAV_SAT )  { 
          nav_sat_message++;
          Ublox_Sat.push_SAT_info(ubxMessage.navSat);
          #if defined(STATIC_DEBUG_SAT)
              Serial.print ("Mean cno= ");Serial.println (Ublox_Sat.sat_info.Mean_mean_cno);
              Serial.print ("Max cno= ");Serial.println (Ublox_Sat.sat_info.Mean_max_cno);
              Serial.print ("Min cno= ");Serial.println (Ublox_Sat.sat_info.Mean_min_cno);
              Serial.print ("Sats= ");Serial.println (Ublox_Sat.sat_info.Mean_numSV);
              Serial.print("numSV ");Serial.println(ubxMessage.navSat.numSvs);
              
              for(int i=0;i<ubxMessage.navSat.numSvs;i++){
                Serial.print("gnssID "); Serial.print(ubxMessage.navSat.sat[i].gnssId);
                Serial.print("svID "); Serial.print(ubxMessage.navSat.sat[i].svId);
                Serial.print(" cno "); Serial.print(ubxMessage.navSat.sat[i].cno);
                Serial.print(" X4 "); Serial.println(ubxMessage.navSat.sat[i].X4,BIN);
              }
              
          #endif
      }       
  }   
}
 
void taskTwo( void * parameter)
{
  esp_task_wdt_add(NULL);              // deze taak aanmelden

  while(true){ 
    vTaskDelay(1);
    esp_task_wdt_reset();
    //while(true){delay(100);}//test watchdog
    //wdt_task1=millis();
    if(config.Stat_screens_time!=0)stat_count++;//alleen auto switch stat screen als time>0 !!
    if (stat_count>config.screen_count)stat_count=0;//screen_count = 2
    Update_bat();
    if(RTC_voltage_bat<RTC_minimum_voltage_bat) low_bat_count++;
    else low_bat_count=0;
    if(sleep_mode==true){
        Ublox_off();
        Off_screen(RTC_OFF_screen);
        Serial.println("RTC_OFF_screen");
        delay(2000);
        Shut_down();
        esp_task_wdt_delete(NULL); //verwijder de watdchdog van deze taak
        vTaskDelete(NULL);//to avoid that screen get new updates !!!!
    }
    else if(low_bat_count>10){
        sleep_mode=true;
        char tekst[32] = "";
        sprintf(tekst, "Shutdown low bat  @ %.1f V\n",RTC_minimum_voltage_bat);
        logERR(tekst);
        Off_screen(2);//off screen with "shutdown low bat"
        delay(2000);
        Shut_down();
        vTaskDelete(NULL);//to avoid that screen get new updates !!!!
    }
    else if(millis()<2000)Update_screen(BOOT_SCREEN);
    else if(trouble_screen) Update_screen(TROUBLE);
    else if(GPS_Signal_OK==false) Update_screen(WIFI_ON);
    else if(Time_Set_OK==false) Update_screen(WIFI_ON);
    #if defined (GPIO12_ACTIF)
    else if(Short_push12.long_pulse){Update_screen(config.gpio12_screen[GPIO12_screen]);}//heeft voorrang, na drukken GPIO_pin 12, 10 STAT4 scherm !!!
    #endif
    
    else if((gps_speed/1000.0f<config.stat_speed)&(Field_choice==false)){
          Update_screen(config.stat_screen[stat_count]);
          }
    else {
          Update_screen(SPEED);
          if(config.Stat_screens_time!=0)stat_count=0;
          }
  }
}