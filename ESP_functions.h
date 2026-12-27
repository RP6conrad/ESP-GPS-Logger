//Additional boardmanager !!
//https://espressif.github.io/arduino-esp32/package_esp32_index.json

#ifndef ESP_FUNCTIONS
#define ESP_FUNCTIONS

#include <esp_wifi.h>    //esp_wifi_set_inactive_time: beacon-geduld
#include <esp_system.h>  //esp_reset_reason
#include <esp_ota_ops.h> //crash rollback : switch back to the other app slot
#include <Preferences.h>  //crash rollback : flag in NVS
#include "driver/adc.h"
#include "esp_adc_cal.h" //read efuse calibration
#include "definitions.h"
#include <DNSServer.h>
String IP_adress="0.0.0.0";
#ifdef AUTO_UPLOAD_SPEEDSURF
const char SW_version[16]="V 7.2i";//Hier staat de software versie voor partitie 2MB !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
#else
const char SW_version[16]="V 6.2i";//Hier staat de software versie voor partitie 1.2MB!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
#endif
//Crash rollback : the Arduino core has no bootloader rollback, so crashes are counted in RTC memory.
//RTC_NOINIT survives a panic, watchdog or brownout reset, not a power off.
#define CRASH_MAGIC 0xC0A5B10C
#define CRASH_LIMIT 3           //crashes in a row before we go back to the other app slot
#define CRASH_HEALTHY_MS 30000  //running this long without a crash = healthy
typedef struct { uint32_t magic; uint8_t crash_count; } crash_info_t;
RTC_NOINIT_ATTR crash_info_t crash_info;  //the address differs per build, so this counter is only valid inside one build
//"rolled back" flag in NVS, so it also survives into the other firmware (a different build has its RTC variable elsewhere)
bool crash_rolled_back_get() { Preferences p; p.begin("crashrb", false); bool v = p.getBool("rb", false); p.end(); return v; }
void crash_rolled_back_set(bool v) { Preferences p; p.begin("crashrb", false); p.putBool("rb", v); p.end(); }

void crash_rollback_check() {  //call at the start of setup(), after Serial.begin
  esp_reset_reason_t rr = esp_reset_reason();
  if (crash_info.magic != CRASH_MAGIC || rr == ESP_RST_POWERON) {  //power on, or RTC memory not valid (other build)
    crash_info.magic = CRASH_MAGIC; crash_info.crash_count = 0;
    if (rr == ESP_RST_POWERON) return;
  }
  //ESP_RST_WDT (RTC watchdog) is also what the power button gives while USB is connected, so it must not count as a crash
  if (rr != ESP_RST_PANIC && rr != ESP_RST_INT_WDT && rr != ESP_RST_TASK_WDT && rr != ESP_RST_BROWNOUT) return;  //SW reset, WDT, deep sleep : counter unchanged
  crash_info.crash_count++;
  Serial.printf("Crash rollback : crash %u of %u (reset reason %d)\n", crash_info.crash_count, CRASH_LIMIT, rr);
  if (crash_info.crash_count < CRASH_LIMIT) return;
  crash_info.crash_count = 0;
  if (crash_rolled_back_get()) {  //the other firmware crashed too, do not switch back and forth
    Serial.println("Crash rollback : already rolled back once, staying on this firmware");
    crash_rolled_back_set(false);
    return;
  }
  const esp_partition_t* other = esp_ota_get_next_update_partition(NULL);  //the other app slot
  const esp_partition_t* running = esp_ota_get_running_partition();
  uint8_t first_byte = 0;
  if (other && running && other->address != running->address && esp_partition_read(other, 0, &first_byte, 1) == ESP_OK && first_byte == 0xE9
      && esp_ota_set_boot_partition(other) == ESP_OK) {
    crash_rolled_back_set(true);
    Serial.printf("Crash rollback : too many crashes, back to the firmware in slot %s\n", other->label);
    delay(100);
    esp_restart();
  }
  Serial.println("Crash rollback : no valid other firmware slot, nothing to go back to");
}

void crash_rollback_loop() {  //call from loop() : after 30 s without a crash the counter is cleared
  static bool healthy = false;
  if (healthy || millis() < CRASH_HEALTHY_MS) return;
  healthy = true;
  if (crash_info.crash_count || crash_rolled_back_get()) Serial.println("Crash rollback : running healthy, counter cleared");
  crash_info.crash_count = 0;
  if (crash_rolled_back_get()) crash_rolled_back_set(false);  //only write NVS when needed
}
#if defined(_GxGDEH0213B73_H_) 
const char E_paper_version[16]="E-paper 213B73";
#endif
#if defined(_GxDEPG0213BN_H_) 
const char E_paper_version[16]="E-paper 213BN";
#endif
#if defined(_GxGDEM0213B74_H_) 
const char E_paper_version[16]="E-paper 213B74";
#endif
#if defined(_GxDEPG0266BN_H_) 
const char E_paper_version[16]="E-paper 266BN";
#endif

char Ublox_type[20]="Ublox unknown...";
char TimeZone[64] ="GMT0";
int sdTrouble=0;
bool sdOK = false;
bool button = false;
bool LITTLEFS_OK;
bool reed = false;
bool deep_sleep = false;
bool Wifi_on=true;
bool SoftAP_connection = false;
volatile unsigned long apLeftAt = 0;  //millis() when a station left the soft AP, 0 = nobody left (see AP_GRACE_MS)
bool GPS_Signal_OK = false;
//bool long_push = false;
bool Field_choice = false;
//bool reset_boot = false;
int NTP_time_set = 0;
int Gps_time_set = 0;
bool Shut_down_Save_session = false;
bool trouble_screen = false;
//extern bool downloading_file;
extern bool ap_mode;
int GPS_OK = 0;
int analog_bat;
int first_fix_GPS,run_count,old_run_count,stat_count,GPS_delay;
int start_logging_millis;
int wifi_search=10;//was 10
int ftpStatus=0;
//int time_out_nav_pvt=TIME_OUT_NAV_PVT;
int last_gps_msg=0;
int nav_pvt_message=0;
int old_message=0;
int nav_sat_message=0;
int next_gpy_full_frame=0;
int msgType;
int GPIO12_screen=0;//keuze welk scherm
int low_bat_count;
int gps_speed;
int S10_previous_run;
float alfa_window;
float analog_mean=2000;
float Mean_heading,heading_SD;
//int wdt_task0,wdt_task1;
//int max_count_wdt_task0;
int freeSpace;
char apiKey[MAX_API_KEY_LENGTH] = ""; // Wordt nu dynamisch gevuld vanuit Preferences
String apiKeyShort = "" ;
const char* uploadUrl = "https://speedsurf.app/api/device/upload";
// Globale variabelen en handles voor de RTOS upload-taak
volatile bool ipGekregen = false; // Wordt true zodra we écht een IP-adres hebben
volatile bool isUploading = false;         // Geeft aan of er een actieve upload bezig is
volatile size_t uploadBytes = 0;           // Bytes van de lopende upload die aan TCP zijn overhandigd (taskOne logt ze mee)
volatile bool uploadWachtrij = false;      // Er staat nog een $.gpy klaar: Wi-Fi niet opgeven bij een korte onderbreking
bool apiKeyValid = true;                   // Wordt false bij een 401 of 403 fout
bool auto_upload_time_out = false;
bool upload_OK = false;                     //wordt true indien upload geslaagd is
bool upload_file_rejected = false;          // Wordt true bij een 400, 413 of 422: de server keurt het bestand af
TaskHandle_t UploadTaskHandle = NULL;      // De handle waarmee we de taak kunnen beheren of deleten
SemaphoreHandle_t fileSystemMutex = NULL;  // Alleen de upload-taak neemt deze (scan + upload); de logger schrijft zonder, de FAT-laag van ESP-IDF vergrendelt zelf per bestandsoperatie

String actual_ssid="_ssid_";
 /* variables to hold instances of tasks*/
TaskHandle_t t1 = NULL;
TaskHandle_t t2 = NULL;
byte mac[6];  //unique mac adress of esp32
IPAddress local_IP(192,168,4,1);
IPAddress gateway(192,168,1,1);
IPAddress subnet(255,255,255,0);

RTC_DATA_ATTR float calibration_speed=3.6;
RTC_DATA_ATTR int offset = 0;
RTC_DATA_ATTR float RTC_distance;
RTC_DATA_ATTR float RTC_avg_10s;
RTC_DATA_ATTR float RTC_max_2s;
RTC_DATA_ATTR float RTC_max_1s;
RTC_DATA_ATTR float RTC_30m;
RTC_DATA_ATTR float RTC_1h;
RTC_DATA_ATTR float RTC_alp;
RTC_DATA_ATTR float RTC_avg_alp;
RTC_DATA_ATTR float RTC_mile;
RTC_DATA_ATTR float RTC_avg_10s_knots;
RTC_DATA_ATTR float RTC_max_2s_knots;
RTC_DATA_ATTR float RTC_alp_knots;
RTC_DATA_ATTR float RTC_1h_knots;
RTC_DATA_ATTR float RTC_mile_knots;
RTC_DATA_ATTR float RTC_100m;
RTC_DATA_ATTR float RTC_250m;
RTC_DATA_ATTR float RTC_500m;
//Simon
RTC_DATA_ATTR short RTC_year;
RTC_DATA_ATTR short RTC_month;
RTC_DATA_ATTR short RTC_day;
RTC_DATA_ATTR short RTC_hour;
RTC_DATA_ATTR short RTC_min;


RTC_DATA_ATTR float RTC_R1_10s;
RTC_DATA_ATTR float RTC_R2_10s;
RTC_DATA_ATTR float RTC_R3_10s;
RTC_DATA_ATTR float RTC_R4_10s;
RTC_DATA_ATTR float RTC_R5_10s;
RTC_DATA_ATTR char RTC_Sleep_txt[32]="Your ID";
RTC_DATA_ATTR int RTC_Board_Logo;
RTC_DATA_ATTR int RTC_Sail_Logo;
RTC_DATA_ATTR int RTC_SLEEP_screen=0;
RTC_DATA_ATTR int RTC_OFF_screen=0;
RTC_DATA_ATTR int RTC_counter=0;
RTC_DATA_ATTR int RTC_screen_orientation;
//Simon
RTC_DATA_ATTR float RTC_calibration_bat=1.75;//bij ontwaken uit deepsleep niet noodzakelijk config file lezen
RTC_DATA_ATTR float RTC_voltage_bat=3.6;
RTC_DATA_ATTR float RTC_old_voltage_bat=3.6;
RTC_DATA_ATTR float RTC_minimum_voltage_bat=MINIMUM_VOLTAGE;
RTC_DATA_ATTR int RTC_bat_choice = 0;
RTC_DATA_ATTR int RTC_highest_read = STARTVALUE_HIGHEST_READ;
RTC_DATA_ATTR int T5_version = 0;
RTC_DATA_ATTR int Awake_count = 0;
RTC_DATA_ATTR uint8_t Logo1[288];
RTC_DATA_ATTR uint8_t Logo2[288];
RTC_DATA_ATTR bool Logo1_geladen = false;
RTC_DATA_ATTR bool Logo2_geladen = false;

class Button_push{
            public:
            Button_push(int GPIO_pin,int push_time,int long_pulse_time,int max_count, bool default_state);//constructor
            void begin(int GPIO_pin,bool default_state);//call in setup for init gpio
            boolean Button_pushed(void);//return true if button is pushed longer then push_time
            boolean long_pulse;
            int button_count;
            private:
            boolean button_status, old_button_status,return_value,Default_state;
            int Input_pin;
            int push_millis; 
            int time_out_millis; 
            int millis_10s;
            int max_pulse_time; 
            int max_button_count;        
};
FtpServer ftpSrv;  
GPS_data Ublox; // create an object storing GPS_data !
GPS_SAT_info Ublox_Sat;//create an object storing GPS_SAT info !
GPS_speed M100(100);
GPS_speed M250(250);
GPS_speed M500(500);
GPS_speed M1852(1852);
GPS_time S1(1);
GPS_time S2(2);
//GPS_time s2(2);
GPS_time S10(10);
//GPS_time s10(10);//for  stats GPIO_12 screens, reset possible !!
GPS_time S1800(1800);
GPS_time S3600(3600);
Alfa_speed A250(50);
Alfa_speed A500(50);
//Alfa_speed a500(50);//for  Alfa stats GPIO_12 screens, reset possible !!
//Button_push Short_push12 (12,50,15,1,1); //GPIO12 pull up, 100ms push time, 15s long_pulse, count 1, STAT screen 4&5
//Button_push Long_push12 (12,2000,10,4,1); //GPIO12 pull up, 2000ms push time, 10s long_pulse, count 4, reset STAT screen 4&5
Button_push Short_push39 (GO_TO_SLEEP_GPIO,10,10,9,1);//was 39 GO_TO_SLEEP_GPIO
Button_push Long_push39 (GO_TO_SLEEP_GPIO,1700,10,9,1);//was 39 GO_TO_SLEEP_GPIO
Button_push Short_push19 (GO_TO_SLEEP_PULLDOWN,10,10,9,0);//
Button_push Long_push19 (GO_TO_SLEEP_PULLDOWN,1700,10,9,0);//


#if defined(_GxDEPG0266BN_H_) //only for screen BN266, Rolzz... !!!
GxIO_Class io(SPI, /*CS=5*/ ELINK_SS, /*DC=*/ 19, /*RST=*/4);
GxEPD_Class display(io, /*RST=*/4, /*BUSY=*/34);
#else
GxIO_Class io(SPI, /*CS=5*/ ELINK_SS, /*DC=*/ ELINK_DC, /*RST=*/ ELINK_RESET);
GxEPD_Class display(io, /*RST=*/ ELINK_RESET, /*BUSY=*/ ELINK_BUSY);
#endif

SPIClass sdSPI(VSPI);//was VSPI

const char *filename = "/config.txt";
const char *filename_backup = "/config_backup.txt"; 

void go_to_sleep(uint64_t sleep_time,bool refresh_screen);
void Update_bat(void);
void taskOne( void * parameter );
void taskTwo( void * parameter);  
void GPSTC_info(char* GPSTC_post );

  /*
Method to print the reason by which ESP32 has been awaken from sleep
*/
void print_wakeup_reason(){
  int sleeping_time= TIME_TO_SLEEP;                                                
  analog_mean = analogRead(PIN_BAT);
  for(int i=0;i<50;i++){Update_bat();}  
  analog_bat = analog_mean;
  RTC_voltage_bat=analog_mean*RTC_calibration_bat/1000;
  Serial.print("Battery voltage = ");
  Serial.println(RTC_voltage_bat);
  esp_sleep_wakeup_cause_t wakeup_reason;
  wakeup_reason = esp_sleep_get_wakeup_cause();

  switch(wakeup_reason)
  {  
    case ESP_SLEEP_WAKEUP_EXT0 : Serial.println("Wakeup caused by external signal using RTC_IO");
                                 Awake_count=0;
                                 pinMode(HOLD_PIN, OUTPUT);
                                 digitalWrite(HOLD_PIN,HIGH);
                                 //reset_boot=false; 
                                 pinMode(GO_TO_SLEEP_GPIO,INPUT_PULLUP);
                                 while(millis()<200){ //minimal puls length = 200 ms !!!
                                    if (digitalRead(GO_TO_SLEEP_GPIO)==1){
                                      go_to_sleep(TIME_TO_SLEEP,0);
                                      break;
                                      }
                                    }
                                 rtc_gpio_deinit(WAKE_UP_GPIO_NUM);//was 39   
                                 reed=1;   
                                // esp_sleep_disableRTC_minimum_voltage_batESP_SLEEP_WAKEUP_ALL);
                                pinMode(12, OUTPUT);
                                digitalWrite(12, HIGH);//for power to the E-paper (V2.4)
                                delay(100);
                                 if(RTC_voltage_bat<RTC_minimum_voltage_bat){   
                                      Boot_screen();
                                      sleeping_time=40000;//sleep much longer
                                      go_to_sleep(sleeping_time,1); //was 4000
                                    }
                                 Boot_screen();
                                 break;
    case ESP_SLEEP_WAKEUP_EXT1 : Serial.println("Wakeup caused by external signal EXT1"); 
                                 break;
    case ESP_SLEEP_WAKEUP_TIMER : Serial.printf("Wakeup caused by timer, count %d\n",Awake_count); 
                                  Awake_count++;    
                                  if(abs(RTC_voltage_bat-RTC_old_voltage_bat)>MINIMUM_VOLTAGE_CHANGE){
                                  //if(Awake_count%3==0)  {
                                    pinMode(12, OUTPUT);//necessary for screen refresh if V2.4 !!!
                                    digitalWrite(12, HIGH);
                                    delay(50);
                                    Sleep_screen(RTC_SLEEP_screen);
                                    display.powerDown();
                                    delay(5000);//give the screen some time to go to sleep !!!
                                    RTC_old_voltage_bat=RTC_voltage_bat;
                                    }
                                  if(RTC_voltage_bat<RTC_minimum_voltage_bat){
                                      pinMode(12, OUTPUT);//necessary for screen refresh if V2.4 !!!
                                      digitalWrite(12, HIGH);
                                      delay(50);
                                      Boot_screen();
                                      display.powerDown();
                                      delay(5000);  //give the screen some time to go to sleep
                                      pinMode(GO_TO_SLEEP_GPIO,INPUT_PULLUP);
                                      esp_sleep_enable_ext0_wakeup(WAKE_UP_GPIO_NUM,0);
                                      esp_deep_sleep_start();//sleep forever.....
                                    }
                                  go_to_sleep(sleeping_time,0); //was 4000
                                  break;
     case ESP_SLEEP_WAKEUP_ULP: Serial.println("Wakeup caused by ulp");
                                  break;
    // gewekt door de ULP (I_WAKE)                                                             
    case ESP_SLEEP_WAKEUP_TOUCHPAD : Serial.println("Wakeup caused by touchpad"); 
                                     break;
    default : Serial.printf("Wakeup was not caused by deep sleep: %d\n",wakeup_reason);
              pinMode(HOLD_PIN, OUTPUT);
              digitalWrite(HOLD_PIN,HIGH);
              break;
    }
}
void print_reset_reason(int reason)
{
  switch ( reason)
  {
    /*
    case 1 : Serial.println ("POWERON_RESET"); break;          //<1,  Vbat power on reset
    case 3 : Serial.println ("SW_RESET");break;               //<3,  Software reset digital core
    case 4 : Serial.println ("OWDT_RESET");break;             //<4,  Legacy watch dog reset digital core
    case 5 : Serial.println ("DEEPSLEEP_RESET");break;        //<5,  Deep Sleep reset digital core
    case 6 : Serial.println ("SDIO_RESET");break;             //<6,  Reset by SLC module, reset digital core
    case 7 : Serial.println ("TG0WDT_SYS_RESET");break;       //<7,  Timer Group0 Watch dog reset digital core
    case 8 : Serial.println ("TG1WDT_SYS_RESET");break;       //<8,  Timer Group1 Watch dog reset digital core
    case 9 : Serial.println ("RTCWDT_SYS_RESET");break;       //<9,  RTC Watch dog Reset digital core
    case 10 : Serial.println ("INTRUSION_RESET");break;       //<10, Instrusion tested to reset CPU
    case 11 : Serial.println ("TGWDT_CPU_RESET");break;       //<11, Time Group reset CPU
    case 12 : Serial.println ("SW_CPU_RESET");break;          //<12, Software reset CPU
    case 13 : Serial.println ("RTCWDT_CPU_RESET");break;      //<13, RTC Watch dog Reset CPU
    case 14 : Serial.println ("EXT_CPU_RESET");break;         //<14, for APP CPU, reseted by PRO CPU
    case 15 : Serial.println ("RTCWDT_BROWN_OUT_RESET");break;//<15, Reset when the vdd voltage is not stable 
    case 16 : Serial.println ("RTCWDT_RTC_RESET");break;      //<16, RTC Watch dog reset digital core and rtc module
    */
     case 5 : Serial.println ("DEEPSLEEP_RESET");break;        //<5,  Deep Sleep reset digital core
    case 12 : Serial.println ("SW_CPU_RESET");break;          /**<12, Software reset CPU*/        
    default : Serial.println ("NO_MEAN, always back to sleep after bootscreen()!!!");//reset_boot=true; 
  }
}
void go_to_sleep(uint64_t sleep_time,bool refresh_screen){
  deep_sleep=true;
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  Ublox_off();
  Serial.println("Setup ESP32 to sleep for every " + String((int)sleep_time) + " Seconds");
  Serial.println("Going to sleep now");
  Serial.flush();
  //if(reset_boot==false) delay(3000);//time needed for showing go to sleep screen
  pinMode(11, OUTPUT);
  digitalWrite(11, HIGH);//flash in deepsleep, CS stays HIGH!!
 
  pinMode(13, OUTPUT);
  digitalWrite(13, HIGH);
  pinMode(2, OUTPUT);
  digitalWrite(2, HIGH);

  if(refresh_screen==1){
    Sleep_screen(RTC_SLEEP_screen);
    delay(1000);
    Sleep_screen(RTC_SLEEP_screen);//sometimes bad sleepscreen with V2.4
    delay(1000);
    display.powerDown();
    delay(5000);//give the E-paper some time to go to sleep.....
    }
  if(T5_version==T5_VERSION_V2_4) {   //only for T5 V2.4 board !!
  // De kaart ontkoppelen en bronnen vrijgeven
  SD_MMC.end(); 
  // 1. SD-lijnen laag en vasthouden, nodig voor sleep current 0.03 mA
  const gpio_num_t sd_pins[] = {GPIO_NUM_2, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_15};
  for (auto p : sd_pins) {
    rtc_gpio_init(p);
    rtc_gpio_set_direction(p, RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_pullup_dis(p);
    rtc_gpio_pulldown_dis(p);
    rtc_gpio_set_level(p, 0);
    rtc_gpio_hold_en(p);
    }
  }  
  digitalWrite(HOLD_PIN,LOW);  
  pinMode(GO_TO_SLEEP_GPIO,INPUT_PULLUP);
  esp_sleep_enable_timer_wakeup( uS_TO_S_FACTOR*sleep_time);
  esp_sleep_enable_ext0_wakeup(WAKE_UP_GPIO_NUM,0);//can't be combined with ulp_wakeup() !!!
  Serial.printf("ESP was awake for %d ms\n",millis());
  digitalWrite(12, LOW);   
  esp_deep_sleep(uS_TO_S_FACTOR*sleep_time);
}

void Shut_down(void){
        Ublox_off();
        GPS_Signal_OK=false;
        GPS_delay=0;
        if(Time_Set_OK){    //Only safe to RTC memory if new GPS data is available !!
            Time_Set_OK=false;
            RTC_distance=Ublox.total_distance/1000000;
            RTC_max_1s= S1.display_speed[9]*calibration_speed;
            RTC_max_2s= S2.display_speed[9]*calibration_speed;
            RTC_avg_10s=S10.avg_5runs*calibration_speed;
            RTC_alp=A500.display_max_speed*calibration_speed;
            RTC_avg_alp=A500.alfa_average*calibration_speed;
            RTC_30m=S1800.display_max_speed*calibration_speed;
            RTC_1h=S3600.display_max_speed*calibration_speed; 
            RTC_100m=M100.display_speed[9]*calibration_speed;
            RTC_250m=M250.display_speed[9]*calibration_speed;
            RTC_500m=M500.display_speed[9]*calibration_speed;
            RTC_mile=M1852.display_speed[9]*calibration_speed;
            
            RTC_max_2s_knots= S2.avg_speed[9]*1.9438/1000;
            RTC_avg_10s_knots=S10.avg_5runs*1.9438/1000;
            RTC_1h_knots=S3600.display_max_speed*1.9438/1000;               
            RTC_mile_knots=M1852.display_speed[9]*1.9438/1000;
            RTC_alp_knots=A500.display_max_speed*1.9438/1000;
            
            RTC_R1_10s=S10.display_speed[9]*calibration_speed;
            RTC_R2_10s=S10.display_speed[8]*calibration_speed;
            RTC_R3_10s=S10.display_speed[7]*calibration_speed;
            RTC_R4_10s=S10.display_speed[6]*calibration_speed;
            RTC_R5_10s=S10.display_speed[5]*calibration_speed;

            RTC_year=(tmstruct.tm_year+1900);//local time is corrected with timezone in close_files() !!
            RTC_month=(tmstruct.tm_mon+1);
            RTC_day=(tmstruct.tm_mday);
            RTC_hour=(tmstruct.tm_hour);
            RTC_min=(tmstruct.tm_min);

            char gpstc_post[2000]="";
            GPSTC_info(gpstc_post);
            if(config.logTXT){
              Session_info(Ublox);
              Session_results_S(S2);
              Session_results_S(S10);
              Session_results_S(S1800);
              Session_results_S(S3600);
              Session_results_M(M100);
              Session_results_M(M500);
              Session_results_M(M1852);
              Session_results_Alfa(A250,M250);
              Session_results_Alfa(A500,M500);
              Session_results_track();
              Session_gpstc(gpstc_post);
              }
            //delay(3000);// go to sleep screen need some time...
            Close_files();  
            delay(100);
            } 
          Logo1_geladen = false;
          bool laadBitmap(const char* pad, uint8_t* buf, size_t len);
          if (!Logo1_geladen) {                 // alleen na koude start of reset
                bool ok1 = laadBitmap("/Logo1.bin", Logo1, sizeof(Logo1));
                Logo1_geladen = ok1;                       
                }
          Logo2_geladen = false;    
          if (!Logo2_geladen) {                 // alleen na koude start of reset
                bool ok2 = laadBitmap("/Logo2.bin", Logo2, sizeof(Logo2));
                Logo2_geladen = ok2;                       
                } 
        go_to_sleep(TIME_TO_SLEEP,1);//got to sleep after 5 s, this to prevent booting when GPIO39 is still low !     
}
void GPSTC_info(char *GPSTC_post) {
  char tekst[160] ="<html><hr><h2>GPS Team Challenge Category Results:</h2>\r";
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<h3>Date: %d-%d-%d</h3>\r",RTC_year,RTC_month,RTC_day);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<table cellpadding=\"10\" style=\"text-align: right;\"><tr style=\"text-align: center;\"><th>Category</th><th>Speed (kn)</th><th>Speed (km/h)</th></tr>\r");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>2 sec</td><td><b>%.3f  </b></td><td>%.3f</td></tr>\r",RTC_max_2s_knots,RTC_max_2s);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>5*10 sec</td><td><b>%.3f  </b></td><td>%.3f</td></tr>\r",RTC_avg_10s_knots,RTC_avg_10s);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>1 hour</td><td><b>%.3f  </b></td><td>%.3f</td></tr>\r",RTC_1h_knots,RTC_1h);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>alfa500</td><td><b>%.3f  </b></td><td>%.3f</td></tr>\r",RTC_alp_knots,RTC_alp);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>1852 m</td><td><b>%.3f  </b></td><td>%.3f</td></tr>\r",RTC_mile_knots,RTC_mile);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<tr><td>Distance</td><td><b>%.3f  </b></td><td>km</td></tr>\r",RTC_distance);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<form method=\"POST\" action=\"https://gpsteamchallenge.com.au/sailor_session/post\"><input type=\"hidden\" name=\"load_from_post\" value=\"true\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"date\" value=\"%d-%02d-%02d\">",RTC_year,RTC_month,RTC_day);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"2_sec_peak\" value=\"%.3f\">",RTC_max_2s_knots);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"2_sec_peak_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"5x10\" value=\"%.3f\">",RTC_avg_10s_knots);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"5x10_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"1_hour\" value=\"%.3f\">",RTC_1h_knots);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"1_hour_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"alpha_500\" value=\"%.3f\">",RTC_alp_knots);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"alpha_500_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"nautical_mile\" value=\"%.3f\">",RTC_mile_knots);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"nautical_mile_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"distance\" value=\"%.3f\">",RTC_distance);
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"hidden\" name=\"distane_calc_method\" value=\"D\">");
  strcat(GPSTC_post, tekst);
  sprintf(tekst,"<input type=\"submit\" name=\"Submit\" value=\"Submit this session to the GPS Team Challenge website\"></form>\r</html>");
  strcat(GPSTC_post, tekst);
}
void Update_bat(void){
    analog_bat = analogRead(PIN_BAT);
    analog_mean=analog_bat*0.02+analog_mean*0.98;
    RTC_voltage_bat=analog_mean*RTC_calibration_bat/1000;
}
void printLocalTime(){
  struct tm timeinfo;
  if(!getLocalTime(&timeinfo)){
    Serial.println("Failed to obtain time");
    return;
  }
  Serial.print("NTP Time = ");
  Serial.println(&timeinfo, "%A, %B %d %Y %H:%M:%S");
}  

// === ALLEEN 802.11b/g (testschakelaar WIFI_ALLEEN_BG in Definitions.h) ===
// Zet het station op b/g zodat het niet met 802.11n bundelt (AMPDU met
// block ack). Bedoeld om op de werkbank te vergelijken met n; standaard uit.
// Moet na WiFi.mode(WIFI_STA) en vóór WiFi.begin().
void zetWifiProtocol(void) {
#if defined(WIFI_ALLEEN_BG)
  esp_err_t r = esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G);
  uint8_t p = 0;
  esp_wifi_get_protocol(WIFI_IF_STA, &p);
  Serial.printf("[WiFi] Protocol b/g zonder n (0x%02x, %s)\n", p, r == ESP_OK ? "ok" : esp_err_to_name(r));
#endif
}

// === BEACON-GEDULD ===
// De Wi-Fi-driver van deze core (ESP-IDF 3.3) meldt de verbinding verbroken
// na 6 s zonder beacons van het accesspoint (reden 200, BEACON_TIMEOUT), ook
// als de eigen dataframes nog gewoon bevestigd worden. Via een telefoonhotspot
// zijn de beacons de zwakste schakel: de telefoon zendt zacht, en zodra de
// ESP zelf vol aan het zenden is (de upload), hoort hij ze niet meer. Bij
// Paco viel de hotspot daardoor 8 van de 8 keer weg, steeds 8,5 s na het
// begin van de upload (6 s + 2,5 s probes), terwijl thuis alles lukte.
// Nieuwere drivers (IDF 5) laten een station doorleven zolang zijn data
// aankomen; deze driver kan alleen meer geduld krijgen.
// Paco (20-10) en de werkbank thuis (22-10) lieten met 60 s zien dat de
// link bij zo'n stilstand echt dood is: in die minuut komt er geen byte
// bij, en de herkansing daarna lukt vaak meteen. Lang wachten kost dus
// alleen tijd; BEACON_GEDULD_S (Definitions.h) houdt korte haperingen
// heel en laat een dode link snel opnieuw beginnen. De waarde zit niet
// in flash en gaat verloren bij WiFi.mode(WIFI_OFF): daarom bij elke
// STA_CONNECTED opnieuw gezet (eerste verbinding, ssid2, reconnect).
void zetBeaconGeduld(void) {
  esp_err_t r = esp_wifi_set_inactive_time(WIFI_IF_STA, BEACON_GEDULD_S);
  uint16_t nu = 0;
  esp_wifi_get_inactive_time(WIFI_IF_STA, &nu);
  Serial.printf("[WiFi] Beacon-geduld %u s (%s)\n", nu, r == ESP_OK ? "ok" : esp_err_to_name(r));
}

void OnWiFiEvent(WiFiEvent_t event){
  switch (event) {
    case SYSTEM_EVENT_STA_CONNECTED:
      Serial.println("ESP32 Connected to SSID Station mode");
      WiFi.mode(WIFI_MODE_STA);//switch off softAP
      Serial.println("ESP32 Soft AP switched off");
      zetBeaconGeduld();
      break;
    case SYSTEM_EVENT_STA_DISCONNECTED:         //test
      Serial.println("ESP32 disconnected to WIFI");
      ipGekregen = false;
      //SoftAP_connection=false;
      break;
    case SYSTEM_EVENT_STA_GOT_IP://  @this event no IP !!!         ARDUINO__EVENT_STA_CONNECTED:
      Serial.println("ESP32 Connected to WiFi Network");
      IP_adress =  WiFi.localIP().toString();
      ipGekregen = true;
      break;
    case SYSTEM_EVENT_AP_START:
      WiFi.softAPConfig(local_IP, gateway, subnet);  
      Serial.println("ESP32 soft AP started");
      break;
    case SYSTEM_EVENT_AP_STACONNECTED:
      Serial.println("Station connected to ESP32 soft AP");
      IP_adress =  WiFi.softAPIP().toString();
      SoftAP_connection=true;
      //apLeftAt is NOT cleared here: a phone with ESP32AP saved joins again by itself,
      //and that alone must not keep the AP up. Only an app that asks something does.
      break;
    case SYSTEM_EVENT_AP_STADISCONNECTED:
      Serial.println("Station disconnected from ESP32 soft AP");
      //SoftAP_connection stays true: taskOne switches the Wi-Fi off once no web request
      //came for a while (AP_GRACE_MS, AP_HTTP_WINDOW_MS). The station count of core 1.0.6
      //can keep a station that is gone, so it is not used.
      { unsigned long t = millis(); apLeftAt = t ? t : 1; }  //0 means nobody left; never a value ahead of millis()
      break;
    default: break;
  }
}
// === REDEN VAN EEN WI-FI-ONDERBREKING ===
// ESP-IDF geeft bij elke onderbreking een redencode mee. Zonder die code is
// niet te zien of de telefoon de ESP afmeldt (8, 3) of de ESP de telefoon
// kwijtraakt (200). De core logt hem zelf alleen bij Core Debug Level Warning.
const char* wifiReasonNaam(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_AUTH_EXPIRE:            return "AUTH_EXPIRE";
    case WIFI_REASON_AUTH_LEAVE:             return "AUTH_LEAVE";
    case WIFI_REASON_ASSOC_EXPIRE:           return "ASSOC_EXPIRE";
    case WIFI_REASON_ASSOC_LEAVE:            return "ASSOC_LEAVE";
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: return "4WAY_HANDSHAKE_TIMEOUT";
    case WIFI_REASON_BEACON_TIMEOUT:         return "BEACON_TIMEOUT";
    case WIFI_REASON_NO_AP_FOUND:            return "NO_AP_FOUND";
    case WIFI_REASON_AUTH_FAIL:              return "AUTH_FAIL";
    case WIFI_REASON_ASSOC_FAIL:             return "ASSOC_FAIL";
    case WIFI_REASON_HANDSHAKE_TIMEOUT:      return "HANDSHAKE_TIMEOUT";
    case WIFI_REASON_CONNECTION_FAIL:        return "CONNECTION_FAIL";
    default:                                 return "zie esp_wifi_types.h";
  }
}
void OnWiFiDisconnectReason(system_event_t *event) {
  uint8_t reason = event->event_info.disconnected.reason;
  Serial.print("[WiFi] Verbinding verbroken, reden ");
  Serial.print(reason);
  Serial.print(" - ");
  Serial.println(wifiReasonNaam(reason));
}

/*Eenmaal flankdetectie indien GPIO langer dan push_time gedrukt
* Ook variabele die dan long_pulse_time hoog blijft
* Ook variabele die optelt tot maw elke keer push
*/
Button_push::Button_push(int GPIO_pin, int push_time, int long_pulse_time, int max_count,bool default_state) {
  //gpio_num_t pin_nr=GPIO_pin;
 // if(default_state==1){pinMode(GPIO_pin, INPUT_PULLUP);gpio_pullup_en((gpio_num_t)GPIO_pin);}
 // if(default_state==0){pinMode(GPIO_pin, INPUT_PULLDOWN);gpio_pulldown_en((gpio_num_t)GPIO_pin);}
  Input_pin = GPIO_pin;
  Default_state = default_state;
  time_out_millis = push_time;
  max_pulse_time = long_pulse_time;
  max_button_count = max_count;
}
void Button_push::begin(int GPIO_pin,bool default_state){
  if(default_state==1){pinMode(GPIO_pin, INPUT_PULLUP);}
  if(default_state==0){pinMode(GPIO_pin, INPUT_PULLDOWN);}
  }
boolean Button_push::Button_pushed(void) {
  return_value = false;
  button_status = digitalRead(Input_pin);
  if (digitalRead(Input_pin) == Default_state) push_millis = millis();
  if (((millis() - push_millis) > time_out_millis) & (old_button_status == 0)) {
    button_count++;
    if (button_count > max_button_count) button_count = 0;
    old_button_status = 1;
    millis_10s = millis();
    //Serial.print ("Class button_count ");Serial.print(button_count);
    return_value = true;
  } else return_value = false;
  if ((millis() - millis_10s) < (1000 * max_pulse_time)) long_pulse = true;
  else long_pulse = false;
  if (digitalRead(Input_pin) == Default_state) old_button_status = 0;
  return return_value;
}
void Search_for_wifi(void) {
  while ((WiFi.status() != WL_CONNECTED)&(SoftAP_connection==false)){  
    if(Short_push39.Button_pushed()|Short_push19.Button_pushed()){ap_mode=true;esp_task_wdt_reset();break;}
    Update_bat();        
    if(ap_mode==false)Update_screen(WIFI_STATION);
    else Update_screen(WIFI_SOFT_AP);
    Serial.print(".");
    delay(500);
    wifi_search--;
    if(wifi_search<=0){
      IP_adress = "0.0.0.0";
      break;
      }
    }
} 
// Prototypes (Forward declarations) zodat setup() weet dat ze bestaan
void uploadTask(void * pvParameters);
void probeerUpload(const char* filepath);
void gemarkeerdAlsVerzonden(const char* filepath);
void gemarkeerdAlsAfgekeurd(const char* filepath);
bool isUploadBestand(const String& naam);
#include <WiFiClientSecure.h>
void uploadTask(void * pvParameters) {
  //esp_task_wdt_add(NULL);              // deze taak aanmelden bij de wtd, maar bij wissen moet ook de wtd gewisd worden.....
   // Een vlag om bij te houden of we in de vorige loop al stabiel verbonden waren
  bool wasConnected = false; 
  for(;;) {
    // Alleen scannen als er Wi-Fi verbinding is, de API-sleutel geldig is en er een IP-adres is
    esp_task_wdt_reset();               // voeden, binnen 120 s
    vTaskDelay(1);
    // Alleen scannen als er Wi-Fi verbinding is, de API-sleutel geldig is én de GPS NIET logt
    if (WiFi.status() == WL_CONNECTED && apiKeyValid&& ipGekregen) {
       // FIX: Als we net pas verbonden zijn, wacht dan 5 seconden tot de IP-stack 100% stabiel is
      if (!wasConnected) {
        Serial.println("[Upload] Wi-Fi net verbonden. Wacht 5 seconden op stabiele IP/DHCP...");
        vTaskDelay(pdMS_TO_TICKS(5000));
        wasConnected = true; // Zet op true zodat we de volgende loop direct doorgaan
        continue;            // Spring direct naar de volgende loop-iteratie om de status opnieuw te checken
      }
      // Vraag toegang tot de SD-kaart via de Mutex
      if (xSemaphoreTake(fileSystemMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        
        File root = SD_MMC.open("/");
        bool gevonden = false;
        if (root) {
          File file = root.openNextFile();
          
          while (file) {
            String filename = String(file.name());
            
            if (isUploadBestand(filename)) {
              gevonden = true;
              uploadWachtrij = apiKeyValid;  // al vóór de upload: valt de Wi-Fi tijdens deze upload weg, dan herstellen
              String fullPath = filename;
              Serial.println("[Upload Task] Gevonden bestand voor HTTPS upload: ");
              Serial.println(fullPath);
              
              file.close(); // Sluit handlers direct vóór de upload start
              root.close();
              
              // Start de HTTPS multipart upload procedure. Zolang de upload
              // loopt geen Wi-Fi-energiebesparing (modem sleep): met sommige
              // telefoonhotspots valt de verbinding anders weg tijdens het
              // versturen. Daarna weer aan, de standaard in station-modus.
              WiFi.setSleep(false);
              probeerUpload(fullPath.c_str());
              WiFi.setSleep(true);
              
              break; // Verbreek de lus om de SD-kaart direct vrij te geven
            }
            file = root.openNextFile();
          }
          if (root) root.close();
        }
        // Na een geslaagde upload is het bestand hernoemd: de volgende scan vindt
        // dan niets meer en de wachtrij is leeg. Mislukt, dan blijft hij staan.
        uploadWachtrij = gevonden && apiKeyValid;
        
        // Geef de SD-kaart weer vrij
        xSemaphoreGive(fileSystemMutex);
      }
    }
    
    // Scan elke 10 seconden naar afgeronde bestanden wanneer verbonden met Wi-Fi
    vTaskDelay(pdMS_TO_TICKS(10000)); 
  }
}
// === VEILIGE MULTIPART HTTPS UPLOAD (POORT 443) ===
void probeerUpload(const char* filepath) {
  File file = SD_MMC.open(filepath, FILE_READ);
  if (!file) return;

  // === SET UPLOAD MERKER OP TRUE ===
  isUploading = true;
  uploadBytes = 0;
  auto_upload_time_out = false;
  upload_OK = false;
  upload_file_rejected = false;
  size_t fileSize = file.size();
  
  WiFiClientSecure client; // Gebruik van de beveiligde TLS client
  client.setInsecure();    // Slaat root-certificaatcontrole over (voorkomt crashes door RAM-gebrek)

  Serial.printf("[Upload] Heap %u, grootste blok %u, stack vrij %u\n",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap(), uxTaskGetStackHighWaterMark(NULL));
  Serial.println("[Upload] Verbinden met speedsurf.app via HTTPS... "); 
  // Maak verbinding met speedsurf.app op de beveiligde HTTPS-poort (443)
  if (!client.connect("speedsurf.app", 443)) {
    Serial.println("Mislukt!");
    file.close();
    isUploading = false;
    auto_upload_time_out = true;  // ook op het scherm: geen verbinding met de server, volgende scan opnieuw
    Serial.println("[RAM Check] Vrije Heap op dit moment: ");
    Serial.println(ESP.getFreeHeap());
    return;
  }
  Serial.println("Verbonden!");
  Serial.printf("[Upload] Laagste vrije heap tot nu toe %u\n", ESP.getMinFreeHeap());

  // Bouw unieke multipart boundary op
  String boundary = "--------------------------ESP32Boundary" + String(millis());
  
  // Formatteer de multipart metadata headers
  String bodyHeader = "--" + boundary + "\r\n";
  bodyHeader += "Content-Disposition: form-data; name=\"file\"; filename=\"" + String(filepath) + "\"\r\n";
  bodyHeader += "Content-Type: application/octet-stream\r\n\r\n";
  String bodyFooter = "\r\n--" + boundary + "--\r\n";
  
  // Bereken exact de totale lengte van de payload (header + bestand + footer)
  size_t totalLength = bodyHeader.length() + fileSize + bodyFooter.length();

  // HTTPS POST-headers handmatig verzenden naar het officiële endpoint
  client.print("POST /api/device/upload HTTP/1.1\r\n");
  client.print("Host: speedsurf.app\r\n");
  client.print("Authorization: Bearer " + String(apiKey) + "\r\n"); // De key gaat nu 100% versleuteld over de lijn!
  client.print("Content-Type: multipart/form-data; boundary=" + boundary + "\r\n");
  client.print("Content-Length: " + String(totalLength) + "\r\n");
  client.print("Connection: close\r\n\r\n");

  // 1. Schrijf de start van de multipart body
  // Elke write wordt gecontroleerd: Content-Length belooft het hele bestand,
  // dus een write die vastloopt (bv. een hotspot die grote pakketten laat vallen)
  // laat de server anders eindeloos wachten op bytes die nooit komen.
  size_t bytesSent = client.print(bodyHeader);
  bool writeOk = (bytesSent == bodyHeader.length());
  uploadBytes = bytesSent;

  // 2. Stream het bestand in brokken van 1024 bytes
  uint8_t buffer[1024];
  while (writeOk && file.available()) {
    size_t bytesRead = file.read(buffer, sizeof(buffer));
    size_t bytesWritten = client.write(buffer, bytesRead);
    bytesSent += bytesWritten;
    uploadBytes = bytesSent;
    if (bytesWritten != bytesRead) writeOk = false;
    vTaskDelay(pdMS_TO_TICKS(2)); // Voorkomt dat de Watchdog Timer (WDT) ingrijpt op Kern 0
  }
  file.close();

  // 3. Schrijf de afsluiting van de body
  if (writeOk) {
    size_t footerWritten = client.print(bodyFooter);
    bytesSent += footerWritten;
    if (footerWritten != bodyFooter.length()) writeOk = false;
  }

  if (!writeOk) {
    // Breek af en laat zien hoe ver het kwam: blijft dit steeds op een paar KB
    // steken, dan ligt het aan het netwerk (MTU), niet aan de server.
    // Waarom de write faalde: -80 (0x50) is een TCP-reset van de andere kant,
    // gezien via telefoonhotspots terwijl de Wi-Fi zelf verbonden bleef.
    char tlsFout[100] = "";
    int tlsCode = client.lastError(tlsFout, sizeof(tlsFout));
    Serial.printf("[Upload] Write faalde: fout %d (%s), Wi-Fi status %d, RSSI %d\n",
                  tlsCode, tlsCode < 0 ? tlsFout : "socket", WiFi.status(), WiFi.RSSI());
    client.stop();
    auto_upload_time_out = true;
    Serial.print("[Upload] Verzenden vastgelopen na ");
    Serial.print(bytesSent);
    Serial.print(" van ");
    Serial.print(totalLength);
    Serial.println(" bytes. Bestand blijft behouden voor een volgende poging.");
    isUploading = false;
    return;
  }
  client.flush();

  // 4. Response statuscode uitlezen
  int httpResponseCode = 0;
  unsigned long timeout = millis();

  // Wacht maximaal 90 seconden op het antwoord van de server: speedsurf.app
  // berekent en bewaart de sessie (metrics, spot, wind, getij) voordat het
  // antwoordt, en dat duurt bij een lange sessie tot ongeveer een minuut.
  // Met 10 s ging de ESP te vroeg uit van een time-out en stuurde het bestand
  // een tweede keer.
  while (client.connected() && millis() - timeout < 90000) {
    if (client.available()) {
      String line = client.readStringUntil('\n');
      
      // Zoek naar de HTTP-statusregel (bijv: "HTTP/1.1 200 OK")
      if (line.startsWith("HTTP/1.")) {
        int spaceIndex = line.indexOf(' ');
        if (spaceIndex != -1) {
          httpResponseCode = line.substring(spaceIndex + 1, spaceIndex + 4).toInt();
        }
        break; 
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10)); 
  }

  // Sluit de netwerkverbinding netjes af
  client.stop();

  // --- AFHANDELING EN CONTROLE STATUS CODES ---
  if (httpResponseCode >= 200 && httpResponseCode < 300) {
    Serial.println("[Upload] Geslaagd! HTTPS code: ");
    Serial.println(httpResponseCode);
    upload_OK = true;
    // Hernoem het bestand van $.gpy naar .gpy zodat het gemarkeerd staat
    gemarkeerdAlsVerzonden(filepath);
  } 
  else if (httpResponseCode == 401 || httpResponseCode == 403) {
    apiKeyValid = false;
    Serial.println("[Upload] Kritieke fout");
    Serial.println(httpResponseCode);
    Serial.println("API-sleutel is ongeldig. Uploads permanent gestopt!");
    // Hier kun je jouw E-paper foutscherm aanroepen
  }
  else if (httpResponseCode == 400 || httpResponseCode == 413 || httpResponseCode == 422) {
    // De server heeft het hele bestand gezien en keurt het af: geen sessie erin
    // (422), te groot (413) of geen geldig bestand (400). Een volgende poging
    // geeft hetzelfde antwoord, dus het bestand krijgt een merkteken en de scan
    // gaat door met de rest. Zonder dat ging hetzelfde bestand elke 10 seconden
    // opnieuw, en blokkeerde het vooraan in de map alle andere bestanden.
    upload_file_rejected = true;
    Serial.println("[Upload] Bestand afgekeurd door de server, code: ");
    Serial.println(httpResponseCode);
    gemarkeerdAlsAfgekeurd(filepath);
  }
  else {
    auto_upload_time_out = true;
    Serial.println("[Upload] Serverfout of timeout (");
    Serial.println(httpResponseCode);
    Serial.println("Bestand blijft behouden voor een volgende poging.");
  }
  
  // === SET MERKER WEER OP FALSE (ALTIJD AAN HET EINDE) ===
  isUploading = false; 
}
// === UPLOAD-BESTANDSNAMEN: drie bouwstenen ===
// Een kort bestandsnaam (8.3) kan op de kaart in andere hoofdletters staan
// dan hij geschreven is: een via FTP gezet "KTEST1$.gpy" heet daarna
// "KTEST1$.Gpy" (werkbank 22-10). De scan zocht letterlijk "$.gpy" en sloeg
// zo'n bestand voor altijd over; daarom kijkt alles hier zonder hoofdletters.

// Staat dit bestand klaar voor upload (eindigt op GPY_WACHTRIJ, hoofdletters
// maken niet uit)?
bool isUploadBestand(const String& naam) {
  String klein = naam;
  klein.toLowerCase();
  return klein.endsWith(GPY_WACHTRIJ);
}

// Dezelfde naam met een andere uitgang: "/x$.gpy" -> "/x" + nieuweUitgang.
String metUitgang(const String& pad, const char* nieuweUitgang) {
  return pad.substring(0, pad.length() - strlen(GPY_WACHTRIJ)) + nieuweUitgang;
}

// Hernoem op de kaart; een oud bestand met de nieuwe naam gaat eerst weg.
void hernoemOpKaart(const char* oud, const String& nieuw, const char* wat) {
  if (SD_MMC.exists(nieuw.c_str())) SD_MMC.remove(nieuw.c_str());
  if (SD_MMC.rename(oud, nieuw.c_str())) {
    Serial.printf("[Upload] %s hernoemd naar: \n", wat);
    Serial.println(nieuw);
  } else {
    Serial.printf("[Upload] Fout: kon %s niet hernoemen.\n", wat);
  }
}

// === VERZONDEN: '$.gpy' -> '.gpy' ===
void gemarkeerdAlsVerzonden(const char* filepath) {
  String oudPad = String(filepath);
  String nieuwPad = isUploadBestand(oudPad) ? metUitgang(oudPad, GPY_VERZONDEN) : oudPad + "v";
  hernoemOpKaart(filepath, nieuwPad, "Verzonden bestand");
}

// === AFGEKEURD DOOR DE SERVER: '$.gpy' -> '!.gpy' ===
// Het bestand blijft op de kaart en in de bestandslijst, maar wordt niet meer
// aangeboden. Het '!' is een keuze; elk teken dat niet '$' is doet het werk.
void gemarkeerdAlsAfgekeurd(const char* filepath) {
  String oudPad = String(filepath);
  if (!isUploadBestand(oudPad)) return;
  hernoemOpKaart(filepath, metUitgang(oudPad, GPY_AFGEKEURD), "Afgekeurd bestand");
}
// === VERWIJDERDelete_upload DE TAAK PERMANENT VAN KERN 0 BIJ START LOGGEN ===
void Delete_uploadTask(void) {
  if (UploadTaskHandle != NULL) {
    TaskHandle_t taakOmTeVerwijderen = UploadTaskHandle;
    UploadTaskHandle = NULL; 
    vTaskDelete(taakOmTeVerwijderen);
    isUploading = false; 
    Serial.println("[GPS Task] Upload-manager PERMANENT VERWIJDERD. RAM is vrijgegeven.");
  }
}

DNSServer dnsServer;
const byte DNS_PORT = 53;

void handle204() {
  server.sendHeader("Cache-Control", "no-cache, no-store");
  server.send(204, "text/plain", "");   // 204 No Content, geen body
}

void setupCaptureHandlers() {
  // Android
  server.on("/generate_204", HTTP_GET, handle204);
  server.on("/gen_204",      HTTP_GET, handle204);
  // dnsServer: alle namen naar het AP-adres
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
}

static esp_adc_cal_characteristics_t adc_chars;

void initAdcCal() {
  adc1_config_width(ADC_WIDTH_BIT_12);
  adc1_config_channel_atten(ADC1_CHANNEL_7, ADC_ATTEN_DB_11); //GPIO35
  esp_adc_cal_value_t type = esp_adc_cal_characterize(
      ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12,
      1100,            // default Vref in mV, alleen gebruikt als er geen eFuse-data is
      &adc_chars);

  // Optioneel: kijken welke kalibratiebron gebruikt wordt
  if (type == ESP_ADC_CAL_VAL_EFUSE_TP)        Serial.println("Kalibratie: two-point (eFuse)");
  else if (type == ESP_ADC_CAL_VAL_EFUSE_VREF) Serial.println("Kalibratie: Vref (eFuse)");
  else                                         Serial.println("Kalibratie: default Vref (minder nauwkeurig)");
}
void Lipo_status(){
  static int lastHour; 
  if (getLocalTime(&tmstruct, 0)) {          // false als de tijd nog niet gezet is
    if (tmstruct.tm_hour != lastHour) {      // nieuw uur begonnen, schrijf actuele lipo spanning naar SD
        lastHour = tmstruct.tm_hour;
        char tekst[64] = "";
        sprintf(tekst, "Lipo Voltage : %f V @ %d:%d h\n", (RTC_voltage_bat),lastHour,tmstruct.tm_min);
        logERR(tekst);
        }
  } 
 
}
bool laadBitmap(const char* pad, uint8_t* buf, size_t len) {
  File f = SD_MMC.open(pad, FILE_READ);
  if (!f) return false;
  size_t n = f.read(buf, len);
  f.close();
  return n == len;
}

#endif