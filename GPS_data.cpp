#include "GPS_data.h"
#include "Ublox.h"
#include "Definitions.h"
#include <driver/uart.h>
#include <soc/uart_reg.h> // Vereist in V1.06 voor directe registertoegang

#define DISPLAY_RESET_SPEED 4000  //reset speed in mm/sek for last run display
// Deze buffers (samen 52 KB) staan in IRAM in plaats van in gewoon RAM.
// IRAM mag alleen per 32 bit gelezen/geschreven worden (vandaar uint32_t
// voor _gSpeed, floats zijn al 32 bit), maar wordt verder nergens gebruikt.
// Zo blijft er ~34 KB gewoon RAM over, nodig voor de HTTPS-upload (mbedTLS).
// Lukt IRAM niet, dan gewoon RAM: werkt hetzelfde, alleen zonder de winst.
#include "esp_heap_caps.h"
uint32_t* _gSpeed = nullptr;
float* _lat = nullptr;
float* _long = nullptr;
static void* gpsBuffer(size_t bytes, const char* naam) {
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_32BIT | MALLOC_CAP_EXEC);  // IRAM
  bool iram = p != nullptr;
  if (!p) p = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
  if (!p) abort();
  volatile uint32_t* w = (volatile uint32_t*)p;   // geen memset: die schrijft ook per byte
  for (size_t i = 0; i < bytes / 4; i++) w[i] = 0;
  Serial.printf("[GPS] buffer %s %u B in %s\n", naam, (unsigned)bytes, iram ? "IRAM" : "RAM");
  return p;
}
void initGpsBuffers() {
  if (_gSpeed) return;
  _gSpeed = (uint32_t*)gpsBuffer(BUFFER_SIZE * sizeof(uint32_t), "gSpeed");
  _lat = (float*)gpsBuffer(BUFFER_ALFA * sizeof(float), "lat");
  _long = (float*)gpsBuffer(BUFFER_ALFA * sizeof(float), "long");
}
float alfa_exit;//test voor functie afstand punt tot lijn !!
uint16_t _secSpeed[BUFFER_SIZE];
int index_GPS=-1;//bij eerste doorgang op 0 beginnen !!
int index_sec=-1;//bij eerste doorgang op 0 beginnen !!
int alfa_counter;

Point p1,p2,p3,p4;

//Deze functie gaat telkens 3 variabelen van de GPS in een globale buffer steken : doppler snelheid, lat en long.
//Er is gekozen voor een globale buffer omdat deze data ook beschikbaar moeten zijn in andere classes (GPS_speed() en GPS_time).
//Ook de laatste bufferpositie wordt opgeslagen in een globale variable, index_GPS

void GPS_data::push_data(float latitude,float longitude,uint32_t gSpeed) {//gspeed in mm/s !!!
    static int dynamic_state=0;
    if((S2.avg_s>24000)&(config.dynamic_model==1)&(dynamic_state==0)){  //omschakelen naar dynamic_model "portable", only works with speed<25 m/s !!!
          dynamic_state=1;                   //test with 5 m/s, this is 18 km/h
          Serial.print("Set ublox UBX_PORTABLE ");
          Model_info(0);
          if((config.ublox_type==M8_9600BD)|(config.ublox_type==M8_38400BD)){
            for(int i = 0; i < sizeof(UBX_PORTABLE); i++) {                        
                Serial2.write( pgm_read_byte(UBX_PORTABLE+i) );
                }
          }     
          else{ 
          for(int i = 0; i < sizeof(UBX_M10_PORTABLE); i++) {                        
                Serial2.write( pgm_read_byte(UBX_M10_PORTABLE+i) );
                }     
          }    
      }
    if((S2.avg_s<20000)&(config.dynamic_model==1)&(dynamic_state==1)){  //omschakelen naar dynamic_model "portable", only works with speed<25 m/s !!!
              dynamic_state=0;               //test with 4.5 m/s, this is 16.2 km/h
              Serial.print("Set ublox UBX_SEA ");
              Model_info(1);
              if((config.ublox_type==M8_9600BD)|(config.ublox_type==M8_38400BD)){
              for(int i = 0; i < sizeof(UBX_SEA); i++) {                        
                  Serial2.write( pgm_read_byte(UBX_SEA+i) );
                  }
               }
              else{
              for(int i = 0; i < sizeof(UBX_M10_SEA); i++) {                        
                  Serial2.write( pgm_read_byte(UBX_M10_SEA+i) );
                  } 
              }
          }      
    index_GPS++;//altijd index ophogen na update alle instanties  
  _gSpeed[index_GPS%BUFFER_SIZE]=(uint16_t)gSpeed;//altijd gSpeed opslaan in array bereik !
  _lat[index_GPS%BUFFER_ALFA]=latitude;
  _long[index_GPS%BUFFER_ALFA]=longitude;
   //alleen afstand optellen als ontvangst goed is, opgelet af en toe sAcc<2  !!!****************************************************
  #define LONG_RUN_MIN_MM_S 514 //1 knot in mm/s 
  if((ubxMessage.navPvt.numSV>=FILTER_MIN_SATS)&((ubxMessage.navPvt.sAcc/1000.0f)<FILTER_MAX_sACC)&(gSpeed>LONG_RUN_MIN_MM_S)){
        delta_dist=gSpeed/config.sample_rate;//snelheid omrekenen naar afstand !!!
        total_distance=total_distance+delta_dist;
        run_distance=run_distance+delta_dist;
        alfa_distance=alfa_distance+delta_dist;
        }  
  //Opslaan groundSpeed in seconden tact !!**********************************************************************************
  static int avg_gSpeed;//in mm/s
  int gSpeed_filtered;
  gSpeed_filtered=gSpeed;
  if(gSpeed<=LONG_RUN_MIN_MM_S){gSpeed_filtered=0;}
  avg_gSpeed=avg_gSpeed+gSpeed_filtered;//in seconden tact opslaan voor 30 min / 60 min gemiddelde snelheid
  if(index_GPS%config.sample_rate==0){    //modulus van index%sample rate
    index_sec++;//ook index_sec mag pas geupdated worden na update instantie
    _secSpeed[index_sec%BUFFER_SIZE]=avg_gSpeed/config.sample_rate;//anders overflow want _secSpeed[] is maar tot 65535 !!!!
    avg_gSpeed=0;
  }
 }
//constructor for GPS_data
GPS_data::GPS_data() {
  index_GPS=0; 
}
//constructor for SAT_info
GPS_SAT_info::GPS_SAT_info() {
  index_SAT_info=0; 
}
//function to extract info out of NAV_SAT, and push it to array
//For every NAV_SAT frame, the Mean CNO, the Max cno, the Min cno and the nr of sats in the nav solution are stored
//Then, the means are calculated out of the last NAV_SAT_BUFFER frames (now 16 frames, @5Hz, this 0.5Hz NAV_SAT ca 32 s)
void GPS_SAT_info::push_SAT_info(struct NAV_SAT nav_sat){
  //#define NAV_SAT_BUFFER 10
  mean_cno=0;min_cno=0xFF;max_cno=0;nr_sats=0;
  for(int i=0;i<nav_sat.numSvs;i++){      //only evaluate nr of Sats that is in NAV_SAT
    if(nav_sat.sat[i].X4&0x8){       //only evaluate nr of Sats who are in nav solution, bit3 from X4
      mean_cno=mean_cno+nav_sat.sat[i].cno;
      if(nav_sat.sat[i].cno<min_cno) min_cno=nav_sat.sat[i].cno;
      if(nav_sat.sat[i].cno>max_cno) max_cno=nav_sat.sat[i].cno;
      nr_sats++;
      }
    }
  if(nr_sats){ //protection divide int/0 !!
    mean_cno=mean_cno/nr_sats;
    sat_info.Mean_cno[index_SAT_info%NAV_SAT_BUFFER]=mean_cno;
    sat_info.Max_cno[index_SAT_info%NAV_SAT_BUFFER]=max_cno;
    sat_info.Min_cno[index_SAT_info%NAV_SAT_BUFFER]=min_cno;
    sat_info.numSV[index_SAT_info%NAV_SAT_BUFFER]=nr_sats;
    mean_cno=0;min_cno=0;max_cno=0;nr_sats=0;
    if(index_SAT_info>NAV_SAT_BUFFER){
      for(int i=0;i<NAV_SAT_BUFFER;i++){
        mean_cno=mean_cno+sat_info.Mean_cno[(index_SAT_info-NAV_SAT_BUFFER+i)%NAV_SAT_BUFFER];
        max_cno=max_cno+sat_info.Max_cno[(index_SAT_info-NAV_SAT_BUFFER+i)%NAV_SAT_BUFFER];
        min_cno=min_cno+sat_info.Min_cno[(index_SAT_info-NAV_SAT_BUFFER+i)%NAV_SAT_BUFFER];
        nr_sats=nr_sats+sat_info.numSV[(index_SAT_info-NAV_SAT_BUFFER+i)%NAV_SAT_BUFFER]; 
      }
    mean_cno=mean_cno/NAV_SAT_BUFFER;  
    max_cno=max_cno/NAV_SAT_BUFFER;  
    min_cno=min_cno/NAV_SAT_BUFFER;  
    nr_sats=nr_sats/NAV_SAT_BUFFER;
    sat_info.Mean_mean_cno=mean_cno;
    sat_info.Mean_max_cno=max_cno;
    sat_info.Mean_min_cno=min_cno;
    sat_info.Mean_numSV=nr_sats;
    } 
    index_SAT_info++; 
}


};
void sort_display(double a[],int size){
  for(int i=0; i<(size-1); i++) {
        for(int o=0; o<(size-(i+1)); o++) {
                if(a[o] > a[o+1]) {
                    double t = a[o];
                    a[o] = a[o+1];
                    a[o+1] = t;
                    }
        }
  }     
}
void sort_run(double a[], uint8_t hour[], uint8_t minute[],uint8_t seconde[],uint8_t mean_cno[],uint8_t max_cno[],uint8_t min_cno[],uint8_t nrSats[],int runs[], int size) {
    for(int i=0; i<(size-1); i++) {
        for(int o=0; o<(size-(i+1)); o++) {
                if(a[o] > a[o+1]) {
                    double t = a[o];int b=hour[o];int c=minute[o];int d=seconde[o];int e=runs[o];int f=mean_cno[o];int g=max_cno[o];int h=min_cno[o];int j=nrSats[o];
                    a[o] = a[o+1];hour[o] = hour[o+1];minute[o] = minute[o+1];seconde[o]=seconde[o+1];runs[o]=runs[o+1];mean_cno[o]=mean_cno[o+1];max_cno[o]=max_cno[o+1];min_cno[o]=min_cno[o+1];nrSats[o]=nrSats[o+1];
                    a[o+1] = t; hour[o+1] = b; minute[o+1] = c;seconde[o+1]=d;runs[o+1]=e;mean_cno[o+1]=f;max_cno[o+1]=g;min_cno[o+1]=h;nrSats[o+1]=j;
                }
        }
    }
}
void sort_run_alfa(double a[], int dis[],int message[],uint8_t hour[], uint8_t minute[],uint8_t seconde[],int runs[], int samples[],int size) {
    for(int i=0; i<(size-1); i++) {
        for(int o=0; o<(size-(i+1)); o++) {
                if(a[o] > a[o+1]) {
                    double t = a[o];int v=dis[o];int x=message[o];int b=hour[o];int c=minute[o];int d=seconde[o];int e=runs[o];int f=samples[o];
                    a[o] = a[o+1];dis[o] = dis[o+1];message[o]=message[o+1];hour[o] = hour[o+1];minute[o] = minute[o+1];seconde[o]=seconde[o+1];runs[o]=runs[o+1];samples[o]=samples[o+1];
                    a[o+1] = t; dis[o+1] = v;message[o+1]=x;hour[o+1] = b; minute[o+1] = c;seconde[o+1]=d;runs[o+1]=e;samples[o+1]=f;
                }
        }
    }
}
GPS_Track:: GPS_Track(void){
  
}
void GPS_Track::Set_course(double lon_1,double lat_1,double lon_2,double lat_2,double lon_3,double lat_3,double lon_4,double lat_4,int distance){
  Point midpoint;
  midpoint.lat=(lat_1+lat_3)/2;
  midpoint.lon=(lon_1+lon_3)/2;
  float distance_midpoint=Dis_point_line(midpoint,p1,p2);
  if(distance_midpoint>0){
    lon1=lon_1;
    lat1=lat_1;
    lon2=lon_2;
    lat2=lat_2;
    }
  else{
    lon2=lon_1;
    lat2=lat_1;
    lon1=lon_2;
    lat1=lat_2; 
    }
  distance_midpoint=Dis_point_line(midpoint,p3,p4);  
  if(distance_midpoint<0){
    lon3=lon_3;
    lat3=lat_3;
    lon4=lon_4;
    lat4=lat_4;
    }
  else{
    lon4=lon_3;
    lat4=lat_3;
    lon3=lon_4;
    lat3=lat_4; 
    }
  theoretical_track_distance=distance;
  distance_p1p3=Dis_point_point(p1,p3);
  distance_p2p4=Dis_point_point(p2,p4);
}
float GPS_Track::Update_Track(void){
  Actual.lat=ubxMessage.navPvt.lat/10000000.0f;
  Actual.lon=ubxMessage.navPvt.lon/10000000.0f;
  //distance_startline= Dis_point_line(ubxMessage.navPvt.lon/10000000.0f,ubxMessage.navPvt.lat/10000000.0f,lon1,lat1,lon2,lat2);
  distance_startline= Dis_point_line(Actual,p1,p2);
  if((distance_startline>0)&(Old_distance_start<0)){//lijn gepasseerd in van + naar -
    getLocalTime(&tmstruct, 0);
    //Start_lon=ubxMessage.navPvt.lon/10000000.0f;
    //Start_lat=ubxMessage.navPvt.lat/10000000.0f;
    Start.lon=ubxMessage.navPvt.lon/10000000.0f;
    Start.lat=ubxMessage.navPvt.lat/10000000.0f;
    Start_iTOW_ms= ubxMessage.navPvt.iTOW;
    Run_started=true;
    }
    Old_distance_start=distance_startline;
  //distance_endline= Dis_point_line(ubxMessage.navPvt.lon/10000000.0f,ubxMessage.navPvt.lat/10000000.0f,lon3,lat3,lon4,lat4);
  distance_startline= Dis_point_line(Actual,p3,p4);
  if((distance_endline>0)&(Old_distance_end<0)&Run_started){//lijn gepasseerd in van + naar -
    getLocalTime(&tmstruct, 0);
    End.lon=ubxMessage.navPvt.lon/10000000.0f;// _lon[(index_GPS-1)%BUFFER_ALFA] = vorige positie
    End.lat=ubxMessage.navPvt.lat/10000000.0f; //_lat[(index_GPS-1)%BUFFER_ALFA] = vorige positie
    track_distance=Dis_point_point(Start,End);
    End_iTOW_ms= ubxMessage.navPvt.iTOW;
    Track_time_ms=End_iTOW_ms-Start_iTOW_ms;
    float track_dis=(float)theoretical_track_distance;
    Track_speed=track_dis*1000/Track_time_ms*config.cal_speed;
    time_hour[0]=tmstruct.tm_hour;
    time_min[0]=tmstruct.tm_min;
    time_sec[0]=tmstruct.tm_sec;
    avg_speed[0]=track_distance*1000/Track_time_ms;
    Run_started=false;
    sort_run(avg_speed,time_hour,time_min,time_sec,dummy,dummy,dummy,dummy,dummy_int,10);
        }
    Old_distance_end=distance_endline;  
    return distance_endline;
}
void  GPS_Track::perpendicular_line(Point p1, Point p2, Point through, double distance_m, Point *out1, Point *out2) {
    double lat_rad = through.lat * M_PI / 180.0;    // Omzetten naar radians
    // Omrekenfactoren van graden naar meters rond deze breedtegraad
    double meters_per_deg_lat = 111132.92 - 559.82 * cos(2 * lat_rad) + 1.175 * cos(4 * lat_rad);
    double meters_per_deg_lon = 111412.84 * cos(lat_rad) - 93.5 * cos(3 * lat_rad);
    // Richtingsvector van originele lijn in meters
    double dx = (p2.lon - p1.lon) * meters_per_deg_lon;
    double dy = (p2.lat - p1.lat) * meters_per_deg_lat;
    // Loodrechte vector (-dy, dx)
    double perp_dx = -dy;
    double perp_dy = dx;
    // Normaliseren
    double len = sqrt(perp_dx * perp_dx + perp_dy * perp_dy);
    perp_dx /= len;
    perp_dy /= len;
    // Punten op de loodrechte lijn in meters
    double x1_m = perp_dx * distance_m;
    double y1_m = perp_dy * distance_m;
    // Terugrekenen naar graden
    out1->lon = through.lon + (x1_m / meters_per_deg_lon);
    out1->lat = through.lat + (y1_m / meters_per_deg_lat);
    out2->lon = through.lon - (x1_m / meters_per_deg_lon);
    out2->lat = through.lat - (y1_m / meters_per_deg_lat);
}
/*Instantie om gemiddelde snelheid over een bepaalde afstand te bepalen, bij een nieuwe run opslaan hoogste snelheid van de vorige run*****************/
GPS_speed::GPS_speed(int afstand){
  m_set_distance=afstand;  
}
double GPS_speed::Update_distance(int actual_run){ 
  m_Set_Distance=m_set_distance*1000*config.sample_rate;//opgelet, m_set_distance moet nu in mm, dus *1000 + functie van sample_rate !! 
  m_distance=m_distance+_gSpeed[index_GPS%BUFFER_SIZE];//resolutie = 0.1 mm nu, 2,147,483,647 = 214748 m, dus maar 214 km !! 
  if((index_GPS-m_index)>=BUFFER_SIZE){     //controle buffer overflow
      m_distance=0;
      m_index=index_GPS;
      }
  if(m_distance>m_Set_Distance){          //buffer m_index van gewenste afstand bepalen
        while(m_distance>m_Set_Distance&&(index_GPS-m_index)<BUFFER_SIZE){    
              m_distance=m_distance-_gSpeed[m_index%BUFFER_SIZE];
              m_distance_alfa=m_distance;
              m_index++;
              }
        m_index--;    
        m_distance=m_distance+_gSpeed[m_index%BUFFER_SIZE];
        } 
  m_sample=index_GPS-m_index+1; //controle mogelijk van aantal samples
  //Protection divide by zero !!!
  if(index_GPS-m_index+1){
      m_speed=(double)m_distance/m_sample; //10 samples op 1s aan 10mm/s = 100/10 = 10 mm /s
  }
  if(index_GPS-m_index){
    m_speed_alfa=(double)m_distance_alfa/(index_GPS-m_index); 
    }   
  if(m_distance<m_Set_Distance) m_speed=0; //dit om foute snelheid te voorkomen indien afstand nog niet bereikt!!
  if(m_sample>=BUFFER_SIZE) m_speed=0; //dit om foute snelheid te voorkomen bij BUFFER_SIZE overflow !!
  if(m_speed==0) m_speed_alfa=0;
  if(m_max_speed<m_speed){
        m_max_speed=m_speed;
        getLocalTime(&tmstruct, 0);
        time_hour[0]=tmstruct.tm_hour;
        time_min[0]=tmstruct.tm_min;
        time_sec[0]=tmstruct.tm_sec;
        this_run[0]=actual_run;//om berekening te checken
        avg_speed[0]=m_max_speed; 
        m_Distance[0]=m_distance;
        nr_samples[0]=m_sample;
        message_nr[0]=nav_pvt_message;
        //Om de avg te actualiseren tijdens de run, gemiddelde berekenen gekopieerde array  !
        for(int i=0;i<10;i++){
          display_speed[i]=avg_speed[i];
          }
        sort_display(display_speed,10);
        }    
  if((actual_run!=old_run)&(this_run[0]==old_run)){              //opslaan hoogste snelheid van run + sorteren
      sort_run_alfa(avg_speed,m_Distance,message_nr,time_hour,time_min,time_sec,this_run,nr_samples,10);
      avg_speed[0]=0;
      m_max_speed=0;
      avg_5runs=0;
      for(int i=5;i<10;i++){
          avg_5runs=avg_5runs+avg_speed[i];
          }
      avg_5runs=avg_5runs/5;        
      }
  if((actual_run!=reset_display_last_run)&(_gSpeed[index_GPS%BUFFER_SIZE]>DISPLAY_RESET_SPEED)){//was m_speed, maar dit is average over totale afstand  > 18 km/h om display last run reset
      reset_display_last_run=actual_run;
      display_last_run=0;
      }
  else if(display_last_run<m_max_speed){
        display_last_run=m_max_speed;
        }     
  old_run=actual_run;
  return m_max_speed;
}

/*Instantie om gemiddelde snelheid over een bepaald tijdvenster te bepalen*******************************************/
GPS_time::GPS_time(int tijdvenster){
  time_window=tijdvenster;
}
void GPS_time::Reset_stats(void){
  for (int i=0;i<10;i++){
    avg_speed[i]=0;
    display_speed[i]=0;
  }
  avg_5runs=0;
}
//30 min and 1 h only : a speed under 1 knot counts as 0 (no distance, the time still counts).
//A GPS standing still reads a few tenths of a knot of noise, never exactly 0; slogging still counts.
//The shorter windows (1s, 2s, 10s) keep every speed. Fixed, not a setting.

static int long_run_speed(int time_window, int speed_mm_s){
  if(time_window < 1800) return speed_mm_s;
  return (speed_mm_s < LONG_RUN_MIN_MM_S) ? 0 : speed_mm_s;
}
float GPS_time::Update_speed(int actual_run){
  if(time_window*config.sample_rate<BUFFER_SIZE){      //indien tijdvenster kleiner is dan de sample_rate*BUFFER, normale buffer gebruiken
        avg_s_sum=avg_s_sum+long_run_speed(time_window,_gSpeed[index_GPS%BUFFER_SIZE]); //altijd gSpeed optellen bij elke update
        if(index_GPS>=time_window*config.sample_rate){
            avg_s_sum=avg_s_sum-long_run_speed(time_window,_gSpeed[(index_GPS-(time_window*config.sample_rate))%BUFFER_SIZE]);//vanaf 10s bereikt, terug -10s aftrekken van som
            }
            avg_s=(double)avg_s_sum/time_window/config.sample_rate;
            if(s_max_speed<avg_s){
              s_max_speed=avg_s;
              speed_run[actual_run%NR_OF_BAR]=avg_s;
              getLocalTime(&tmstruct, 0);
              time_hour[0]=tmstruct.tm_hour;
              time_min[0]=tmstruct.tm_min;
              time_sec[0]=tmstruct.tm_sec;
              this_run[0]=actual_run;
              avg_speed[0]=s_max_speed; 
              Mean_cno[0]=Ublox_Sat.sat_info.Mean_mean_cno;
              Max_cno[0]=Ublox_Sat.sat_info.Mean_max_cno;
              Min_cno[0]=Ublox_Sat.sat_info.Mean_min_cno;
              Mean_numSat[0]=Ublox_Sat.sat_info.Mean_numSV;
              //Om de avg te actualiseren tijdens de run, gemiddelde berekenen gekopieerde array  !
              for(int i=0;i<10;i++){
                display_speed[i]=avg_speed[i];
              }
              //sort display_speed
              sort_display(display_speed,10);
              display_max_speed=display_speed[9];
              avg_5runs=0;
              for(int i=5;i<10;i++){
                avg_5runs=avg_5runs+display_speed[i];
              }
              avg_5runs=avg_5runs/5;
            }
            if((actual_run!=old_run)&(this_run[0]==old_run)){          //sorting only if new max during this run !!!
              sort_run(avg_speed,time_hour,time_min,time_sec,Mean_cno,Max_cno,Min_cno,Mean_numSat,this_run,10);
              if(s_max_speed>5000)speed_run_counter ++;//changes SW5.51 min speed bar graph = 5 m/s
              speed_run[actual_run%NR_OF_BAR]=avg_speed[0];    //SW 5.5
              avg_speed[0]=0;
              s_max_speed=0;
              avg_5runs=0;
              for(int i=5;i<10;i++){
                    avg_5runs=avg_5runs+avg_speed[i];
                    }
                avg_5runs=avg_5runs/5;
              }
            if((actual_run!=reset_display_last_run)&(_gSpeed[index_GPS%BUFFER_SIZE]> DISPLAY_RESET_SPEED )){ //was avg_s, maar dit is average over totale tijd
              reset_display_last_run=actual_run;
              display_last_run=0;
              }
            else if(display_last_run<s_max_speed){
                display_last_run=s_max_speed;
                }    
            old_run=actual_run;
            return s_max_speed;
  }
  else if(index_GPS%config.sample_rate==0){        //overschakelen naar seconden buffer, maar één update/seconde !!
            avg_s_sum=avg_s_sum+long_run_speed(time_window,(int)_secSpeed[index_sec%BUFFER_SIZE]); //_secSpeed[BUFFER_SIZE] en index_sec 
            if(index_sec>=time_window){
                avg_s_sum=avg_s_sum-long_run_speed(time_window,(int)_secSpeed[(index_sec-time_window)%BUFFER_SIZE]);//vanaf 10s bereikt, terug -10s aftrekken van som
                }
            avg_s=(double)avg_s_sum/time_window;//in de seconden array staat de gemiddelde van gspeed !!
            //Serial.print("avg_s ");Serial.println(avg_s);
            if(s_max_speed<avg_s){
                s_max_speed=avg_s;
                getLocalTime(&tmstruct, 0);
                time_hour[0]=tmstruct.tm_hour;
                time_min[0]=tmstruct.tm_min;
                time_sec[0]=tmstruct.tm_sec;
                this_run[0]=actual_run;
                avg_speed[0]=s_max_speed;   //s_max_speed niet resetten bij elke run !!!
                }
            if(s_max_speed>avg_speed[9])display_max_speed=s_max_speed;//update on the fly voor S1800 / S3600 
            else display_max_speed=avg_speed[9];
            if((actual_run!=old_run)&(this_run[0]==old_run)){   //sorting only if new max during this run !!!
                  sort_run(avg_speed,time_hour,time_min,time_sec,Mean_cno,Max_cno,Min_cno,Mean_numSat,this_run,10);
                  avg_speed[0]=0;
                  s_max_speed=0;
                  avg_5runs=0;
                  for(int i=5;i<10;i++){
                    avg_5runs=avg_5runs+avg_speed[i];
                    }
                  avg_5runs=avg_5runs/5;
                  }
            old_run=actual_run;
            return s_max_speed;
            } 
    //}
    return s_max_speed;//anders compiler waarschuwing control reaches end of non-void function [-Werror=return-type]
 }

Alfa_speed::Alfa_speed(int alfa_radius){
    alfa_circle_square=alfa_radius*alfa_radius;//to avoid sqrt calculation !!
}
/*
 * Opgelet, hier moet de afgelegde afstand kleiner zijn dan 500 m! daarom extra variable in GPS_speed voorzien, m_speed_alfa !!!
 */
float Alfa_speed::Update_Alfa(GPS_speed M){
  //nu de absolute afstfloat Alfa_speed::Alfa_update(GPS_speed M)and berekenen tussen het beginpunt en het eindpunt van de 250m afstand, indien < 50m is dit een alfa !!!
  //opgelet, dit wordt berekend in meter, daarom alfa_circle ook in m !!
  //was (M.m_index-1), moet (M.m_index+1)
  straight_dist_square= (pow((_lat[index_GPS%BUFFER_ALFA]-_lat[(M.m_index+1)%BUFFER_ALFA]),2)+pow(cos(DEG2RAD*_lat[index_GPS%BUFFER_ALFA])*(_long[index_GPS%BUFFER_ALFA]-_long[(M.m_index+1)%BUFFER_ALFA]),2))*111195*111195;//was 111120
  if(straight_dist_square<alfa_circle_square){
    alfa_speed=M.m_speed_alfa;
    if(M.m_sample>=BUFFER_ALFA) alfa_speed=0;//overflow vermijden bij lage snelheden
    if(alfa_speed>alfa_speed_max){
          alfa_speed_max=alfa_speed;
          real_distance[0]=(int)straight_dist_square;
          getLocalTime(&tmstruct, 0);
          time_hour[0]=tmstruct.tm_hour;
          time_min[0]=tmstruct.tm_min;
          time_sec[0]=tmstruct.tm_sec;
          this_run[0]=alfa_counter;//was alfa_count
          avg_speed[0]=alfa_speed_max; 
          message_nr[0]=nav_pvt_message;
          alfa_distance[0]=M.m_distance_alfa/config.sample_rate;
          }
    }
  //if((alfa_speed_max>0.0f)&(straight_dist_square>(alfa_circle_square*1.4))){//alfa max gaat pas op 0 indien 500 m na de gijp, rechte afstand na de gijp
  if(run_count!=old_run_count){ 
      sort_run_alfa(avg_speed,real_distance,message_nr,time_hour,time_min,time_sec,alfa_distance,this_run,10);
      alfa_average=(avg_speed[9]+avg_speed[8]+avg_speed[7]+avg_speed[6]+avg_speed[5])/5;
      char tekst[20]="";char message[255]=""; 
      strcat(message, " alfa_speed "); 
      dtostrf(M.m_set_distance, 3, 0, tekst);
      strcat(message, "m "); 
      dtostrf(alfa_speed_max*calibration_speed, 2, 2, tekst);
      strcat(message,tekst); 
      strcat(message,"\n");    
      alfa_speed=0;alfa_speed_max=0;
      }
  old_run_count=run_count;    
  if(alfa_speed_max>avg_speed[9]) display_max_speed=alfa_speed_max;//update on the fly, dat klopt hier niet !!!
  else display_max_speed=avg_speed[9];           
  return alfa_speed_max; 
}
void Alfa_speed::Reset_stats(void){
  for (int i=0;i<10;i++){
    avg_speed[i]=0;
  }
}
int New_run_detection(float actual_heading, float S2_speed){
   /*Berekening van de gemiddelde heading over de laatste 10s************************************************************************/
   #define SPEED_DETECTION_MIN 4000       //min average speed over 2s for new run detection (mm/s)
   #define STANDSTILL_DETECTION_MAX 1000  //max average speed over 2s voor stand still detection (mm/s)
   #define MEAN_HEADING_TIME 15           //tijd in s voor berekening gemiddelde heading
   #define STRAIGHT_COURSE_MAX_DEV 10     //max hoek afwijking voor rechtdoor herkenning (graden)
   #define JIBE_COURSE_DEVIATION_MIN 50   //min hoek afwijking voor dettectie jibe (graden)

   static float old_heading,delta_heading,heading;
   static uint32_t delay_counter;
   static int run_counter;
   static bool velocity_0 = false;
   static bool velocity_5 = false;
   int speed_detection_min=SPEED_DETECTION_MIN;//minimum snelheid 4m/s (14 km/h)voor snelheid display
   int standstill_detection_max=STANDSTILL_DETECTION_MAX;//maximum snelheid 1 m/s (3.6 km/h) voor stilstand herkenning, was 1.5 m/s change SW5.51
   //float headAcc=ubxMessage.navPvt.headingAcc/100000.0f;  //heading Accuracy wordt niet gebruikt ???  
   //actual_heading=ubxMessage.navPvt.heading/100000.0f;
   if((actual_heading-old_heading)>300.0f) delta_heading=delta_heading-360.0f;
   if((actual_heading-old_heading)<-300.0f) delta_heading=delta_heading+360.0f;
   old_heading=actual_heading;
   heading=actual_heading+delta_heading;
   /*detectie heading change over 15s is more then 40°, nieuwe run wordt gestart !!***************************************************************************/
   int mean_heading_time=MEAN_HEADING_TIME;//tijd in s voor berekening gemiddelde heading
   int straight_course_max=STRAIGHT_COURSE_MAX_DEV;//max hoek afwijking voor rechtdoor herkenning
   int course_deviation_min=JIBE_COURSE_DEVIATION_MIN;//min hoek afwijking om gijp te detecteren, was 40
   int time_delay_new_run=TIME_DELAY_NEW_RUN;//vertraging om nieuwe run te starten, sw 4.59
   heading_SD=heading;
   Mean_heading=Mean_heading*(mean_heading_time*config.sample_rate-1)/(mean_heading_time*config.sample_rate)+heading/(mean_heading_time*config.sample_rate);
   /*detection stand still, more then 2s with velocity<1m/s**************************************************************************************************/
   if(S2_speed>speed_detection_min)velocity_5=1;    //snelheid was hoger dan 4m/s        
   if((S2_speed<standstill_detection_max)&(velocity_5==1))velocity_0=1;//snelheid is kleiner dan 1m/s
   //else velocity_0=0;
   /*Nieuwe run gedetecteerd omwille stilstand **********************************************************************************************************************/
   if((velocity_0==1)&(S2_speed>speed_detection_min)){
     velocity_5=0;
     velocity_0=0;
     delay_counter=(time_delay_new_run-1)*config.sample_rate;//delay only 1 s after standstill + speed> min speed !!
    }
   /*Nieuwe run gedetecteerd omwille heading change*****************************************************************************************************************/
   static bool straight_course;
   //if(abs(Mean_heading-heading)<straight_course_max){straight_course=true;}//stabiele koers terug bereikt
   if((abs(Mean_heading-heading)<straight_course_max)&(S2_speed>speed_detection_min)){straight_course=true;}//stabiele koers terug bereikt, added min_speed SW5.51
   if(((abs(Mean_heading-heading)>course_deviation_min)&(straight_course==true))){      
      straight_course=false;
      delay_counter=0;
      alfa_counter++;//jibe detection for alfa_indicator ....
      }
   delay_counter++;   
   if(delay_counter==(time_delay_new_run*config.sample_rate)) run_counter++;   
   return run_counter;   
}

/*hier wordt de actuele "alfa afstand" berekend aan de hand van 2 punten voor de gijp : P1 = 250m en P2 = 100m voor de gijp
*Deze punten bepalen een imaginaire lijn, de loodrechte afstand tot de actuele positie moet kleiner zijn dan 50 m/s
*als het punt P1 gepasseerd wordt
*/
double delta_heading;
double ref_heading;
float Alfa_indicator(GPS_speed M250,GPS_speed M100,float actual_heading){
  static Point P1,P2; //These 2 points determinate the reference line for the Alfa !!!
  Point P,P_heading;
  float alfa_afstand;
  static int old_alfa_counter;
  if(alfa_counter!=old_alfa_counter){
    Ublox.alfa_distance=0;//afstand afgelegd sinds jibe detectie      10*100.000/10.000=100 samples ?
    P1.lat=_lat[M250.m_index%BUFFER_ALFA];//dit is het punt op -250 m van de actuele positie
    P1.lon=_long[M250.m_index%BUFFER_ALFA];
    P2.lat=_lat[M100.m_index%BUFFER_ALFA];//dit is het punt op -100 m van de actuele positie (snelheid extrapolatie van -250m)
    P2.lon=_long[M100.m_index%BUFFER_ALFA]; 
    }
  old_alfa_counter=alfa_counter;  
  P.lat=_lat[index_GPS%BUFFER_ALFA];//actuele positie lat
  P.lon=_long[index_GPS%BUFFER_ALFA];//actuele positie long
  P_heading.lat= _lat[(index_GPS-2*config.sample_rate)%BUFFER_ALFA];//-2s  positie lat         //cos(ubxMessage.navPvt.heading*PI/180.0f/100000.0f)*111120+P_lat;//was eerst sin,extra punt berekenen heading, berekenen met afstand/lengte graad !!
  P_heading.lon=_long[(index_GPS-2*config.sample_rate)%BUFFER_ALFA];//-2s  positie long//sin(ubxMessage.navPvt.heading*PI/180.0f/100000.0f)*111120*cos(DEG2RAD*P_lat)+P_long;//berekenen met afstand/lengte graad!!
  alfa_exit= Dis_point_line(P1,P,P_heading);//
  alfa_afstand=Dis_point_line(P,P1,P2);
  return alfa_afstand;  //actuele loodrechte afstand tov de lijn P2-P1, mag max 50m zijn voor een geldige alfa !!
}

/**
 * Bereken de afstand in meters en bepaal de zijde van punt P ten opzichte van lijn AB.
 * Dit is de versie van chatgpt, hier komt ook een teken uit aan welke zijde het punt zich bevindt !
 * @param lambda1 lengtegraad van punt A (longitude)
 * @param phi1 breedtegraad van punt A  (latitude)
 * @param lambda2 lengtegraad van punt B
 * @param phi2 breedtegraad van punt B
 * @param lambda0 lengtegraad van punt P
 * @param phi0 breedtegraad van punt P
 * @param zijde pointer naar string pointer om de zijde te retourneren ("links", "rechts" of "op de lijn")
 * @return afstand in meters
 */
double Dis_point_line(Point P_0,Point L_1, Point L_2) 
  {
    #define DEGREE_TO_METER_LONG 111320.0
    #define DEGREE_TO_METER_LAT 110540.0
    // Gemiddelde breedtegraad voor cosinuscorrectie
    //double phi_m = (phi1 + phi2 + phi0) / 3.0;
    double phi_m = (L_1.lon + L_2.lon + P_0.lon) / 3.0;
    double phi_m_rad = phi_m * M_PI / 180.0;
    // Referentiepunt (bijvoorbeeld punt A)
    double lambda_ref = L_1.lat;  //lambda1;
    double phi_ref = L_1.lon ;  //phi1;
    // Omrekenen naar lokale vlakke coördinaten (in meters)
    double x1 = (L_1.lat - lambda_ref) * cos(phi_m_rad) * DEGREE_TO_METER_LONG;
    double y1 = (L_1.lon - phi_ref) * DEGREE_TO_METER_LAT;
    double x2 = (L_2.lat - lambda_ref) * cos(phi_m_rad) * DEGREE_TO_METER_LONG;
    double y2 = (L_2.lon - phi_ref) * DEGREE_TO_METER_LAT;
    double x0 = (P_0.lat - lambda_ref) * cos(phi_m_rad) * DEGREE_TO_METER_LONG;
    double y0 = (P_0.lon - phi_ref) * DEGREE_TO_METER_LAT;
    // Coëfficiënten van de lijn
    double A = y1 - y2;
    double B = x2 - x1;
    double C = x1 * y2 - x2 * y1;
    // Zijdedetectie
    double waarde = A * x0 + B * y0 + C;
    // Afstand in meters
    double afstand = fabs(waarde) / sqrt(A * A + B * B);
    if(waarde<0)afstand = -afstand;
    return afstand;
}

double Dis_point_point(Point P1, Point P2){ 
    // Converteer breedtegraad naar radialen voor de correctie van de lengtegraad
    double phi_rad = (P1.lat + P2.lat) / 2.0 * M_PI / 180.0;
    // Correctiefactor voor lengtegraad (cosinus van gemiddelde breedtegraad)
    double meter_per_degree_long = DEGREE_TO_METER_LONG * cos(phi_rad);
    // Verschillen in graden
    double d_lambda = P2.lon - P1.lon;
    double d_phi = P2.lat - P1.lat;
    // Omrekenen naar meters
    double dx = d_lambda * meter_per_degree_long;
    double dy = d_phi * DEGREE_TO_METER_LAT;
    // Pythagoras
    double afstand = sqrt(dx * dx + dy * dy);
    return afstand;
}
void perpendicular_line(Point p1, Point p2, Point through, double distance_m, Point *out1, Point *out2) { 
    double lat_rad = through.lat * M_PI / 180.0;	// Omzetten naar radians    
    // Omrekenfactoren van graden naar meters rond deze breedtegraad
    double meters_per_deg_lat = 111132.92 - 559.82 * cos(2 * lat_rad) + 1.175 * cos(4 * lat_rad);
    double meters_per_deg_lon = 111412.84 * cos(lat_rad) - 93.5 * cos(3 * lat_rad);
    // Richtingsvector van originele lijn in meters
    double dx = (p2.lon - p1.lon) * meters_per_deg_lon;
    double dy = (p2.lat - p1.lat) * meters_per_deg_lat;
    // Loodrechte vector (-dy, dx)
    double perp_dx = -dy;
    double perp_dy = dx;
    // Normaliseren
    double len = sqrt(perp_dx * perp_dx + perp_dy * perp_dy);
    perp_dx /= len;
    perp_dy /= len;
    // Punten op de loodrechte lijn in meters
    double x1_m = perp_dx * distance_m;
    double y1_m = perp_dy * distance_m;
    // Terugrekenen naar graden
    out1->lon = through.lon + (x1_m / meters_per_deg_lon);
    out1->lat = through.lat + (y1_m / meters_per_deg_lat);
    out2->lon = through.lon - (x1_m / meters_per_deg_lon);
    out2->lat = through.lat - (y1_m / meters_per_deg_lat);
}
int setupGPS(void) {
  int Cpu_freq = getCpuFrequencyMhz();
  Serial.print("CPU freq 240 ?= "); Serial.println(Cpu_freq);
  //if((config.sample_rate>5)&(config.logUBX)) Cpu_freq = 80;
  setCpuFrequencyMhz(config.cpu_freq);
  config.cpu_freq = getCpuFrequencyMhz();
  int Xtal_freq = getXtalFrequencyMhz();
  Serial.print("CPU freq  ?= "); Serial.println(config.cpu_freq);
  Serial.print("XTAL freq  ?= "); Serial.println(Xtal_freq);
  Ublox_on();//beitian bn220 power supply over output 25,26,27
  Serial2.setRxBufferSize(2048); // increasing buffer size ?
  Serial2.begin(9600, SERIAL_8N1, RXD2, TXD2); //default connection to ublox over serial2
   if((config.ublox_type==M8_115200BD)|(config.ublox_type==M9_115200BD)|(config.ublox_type==M10_115200BD)){
    Serial2.begin(115200, SERIAL_8N1, RXD2, TXD2); //connection to ublox over serial2  
    }
  if((config.ublox_type==M8_38400BD)|(config.ublox_type==M9_38400BD)|  (config.ublox_type==M10_38400BD)){
    Serial2.begin(38400, SERIAL_8N1, RXD2, TXD2); //connection to ublox over serial2   
  }  
  Serial.println("Serial2 Txd is on pin: "+String(TXD2));
  Serial.println("Serial2 Rxd is on pin: "+String(RXD2));
  for(int i=0;i<425;i++){//Startup string van ublox to serial, ca 424 char !!
     while (Serial2.available()) {
              Serial.print(char(Serial2.read()));
              }
     delay(2);   //was delay (1)
     }
  if(config.ublox_type==0xFF) {
    Auto_detect_ublox();//only test for ublox type and baudrate if unknown in configuration
    if(config.ublox_type!=UBLOX_TYPE_UNKNOWN){
      preferences.begin("gps_config", false);
      preferences.putUChar("ublox_type", config.ublox_type); 
      preferences.end();
      }
    else{
       Serial.println("Can't detect type and or baudrate of ublox....");
      }  
    } 
  if((config.ublox_type==M8_9600BD)|(config.ublox_type==M8_38400BD)|(config.ublox_type==M8_115200BD)){
     Serial.println("Set ublox bdrate 38.4 + UBX_OUT ");     
     for(int i = 0; i < sizeof(UBLOX_UBX_BD38400); i++) {                        
        Serial2.write( pgm_read_byte(UBLOX_UBX_BD38400+i) );
        }
      delay(100) ; 
      Serial2.begin(38400, SERIAL_8N1, RXD2, TXD2); 
  }      
  if((config.ublox_type==M8_9600BD)|(config.ublox_type==M8_38400BD)|(config.ublox_type==M8_115200BD)){
    Init_ublox(); //switch to ubx protocol
    }
  if((config.ublox_type==M9_9600BD)|(config.ublox_type==M9_38400BD)|(config.ublox_type==M9_115200BD)|(config.ublox_type==M10_9600BD)|(config.ublox_type==M10_38400BD)|(config.ublox_type==M10_115200BD)){
    Init_ubloxM10(); //switch to ubx protocol, same for M9/M10
    }
  // 1. Na ublox init : Stel de hardware FIFO-drempelwaarde in op 63 bytes
  UART2.conf1.rxfifo_full_thrhd = 63;  //nav pvt = 100, nav dop = 26, dus totaal 126 bytes
  // 2. Schakel de timeout-functionaliteit in op hardwareniveau (niet nodig, init is al gebeurd !!)
  UART2.conf1.rx_tout_en = 1;   //was 1, maar dit triggert elke x ms de ISR
  // 3. Configureer de interrupts zonder punt-notatie (volgorde van de struct)
  // We maken de struct leeg en vullen de variabelen handmatig één voor één in.
  uart_intr_config_t uart_intr;  
  uart_intr.intr_enable_mask = (UART_RXFIFO_FULL_INT_ENA_M);// | UART_RXFIFO_TOUT_INT_ENA_M); //geen time out !!
  uart_intr.rxfifo_full_thresh = 63;
  uart_intr.rx_timeout_thresh = 50; // Trigger na 50 bytes stilte,  1 byte duurt 10*50/38400 s = 13 ms
  uart_intr.txfifo_empty_intr_thresh = 50;
  // Breng de configuratie over naar UART2
  uart_intr_config(UART_NUM_2, &uart_intr);  
  Serial.print("SW Ublox=");
  Serial.println(ubxMessage.monVER.swVersion);
  Serial.print ("HW Ublox=");
  Serial.println (ubxMessage.monVER.hwVersion);
  Serial.print ("Extensions Ublox= ");
  for(int i=0;i<6;i++){
    Serial.print (ubxMessage.monVER.ext[i].extension);
    Serial.print (", ");
    }
  Serial.println();  
  Serial.println (ubxMessage.monGNSS.default_Gnss);
  Serial.println (ubxMessage.monGNSS.enabled_Gnss);
  if((config.ublox_type==M8_9600BD)|(config.ublox_type==M8_38400BD)|(config.ublox_type==M8_115200BD)){
      Set_rate_ublox(config.sample_rate);//after reading config file !! 
  } 
  if((config.ublox_type==M9_9600BD)|(config.ublox_type==M9_38400BD)|(config.ublox_type==M9_115200BD)|(config.ublox_type==M10_9600BD)|(config.ublox_type==M10_38400BD)|(config.ublox_type==M10_115200BD)){
      Set_rate_ubloxM10(config.sample_rate);//after reading config file !! 
  } 
  return 1;
}
