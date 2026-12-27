/*
For OTA without internet access, see : 
https://github.com/italocjs/ESP32_OTA_APMODE/blob/main/Main.cpp
*/
//#include <SD_MMC.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <LITTLEFS.h>
#include "Definitions.h"
#include "OTA_html.h"
#include <Preferences.h>
#include "esp_ota_ops.h"
//#include "ESP_functions.h"
bool downloading_file = false;
const char* host = "esp32";
extern const char E_paper_version[16];
extern RTC_DATA_ATTR float RTC_calibration_bat;
extern RTC_DATA_ATTR int RTC_highest_read;
extern Preferences preferences;
extern char apiKey[MAX_API_KEY_LENGTH] ;
WebServer server(80);

//SD Card webinterface download section
String webpage = "";  //String to save the html code
String loginIndex = "";
void append_page_header() {
  webpage = html_header;
}

//Saves repeating many lines of code for HTML page footers
void append_page_footer() {
  webpage += F("</body></html>");
}

//SendHTML_Header
void SendHTML_Header() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Expires", "-1");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");  //Empty content inhibits Content-length header so we have to close the socket ourselves.
  append_page_header();
  server.sendContent(webpage);
  webpage = "";
}

//SendHTML_Content
void SendHTML_Content() {
  server.sendContent(webpage);
  webpage = "";
}

//SendHTML_Stop
void SendHTML_Stop() {
  server.sendContent("");
  server.client().stop();  //Stop is needed because no content length was sent
}

//ReportSDNotPresent
void ReportSDNotPresent() {
  SendHTML_Header();
  webpage += F("<h3>No SD Card present</h3>");
  webpage += F("<a href='/'>[Back]</a><br><br>");
  append_page_footer();
  SendHTML_Content();
  SendHTML_Stop();
}

//ReportFileNotPresent
void ReportFileNotPresent(String target) {
  SendHTML_Header();
  webpage += F("<h3>File does not exist</h3>");
  webpage += F("<a href='/");
  webpage += target + "'>[Back]</a><br><br>";
  append_page_footer();
  SendHTML_Content();
  SendHTML_Stop();
}

//File size conversion kb-> MB / GB
String file_size(int kbytes) {
  String fsize = "";
  //if (kbytes < 1024) fsize = String(kbytes) + " B";
  if (kbytes < 1024) fsize = String(kbytes) + " KB";
  else if (kbytes < (1024 * 1024)) fsize = String(kbytes /1024.0, 2) + " MB";
  else fsize = String(kbytes / 1024.0 / 1024.0, 2) + " GB";
  return fsize;
}
String logtime_left(int log_minutes){
  String logtime="";
  if (log_minutes<600) logtime= String(log_minutes)+ " Minutes";
  else logtime = String(log_minutes/60)+ " Hours";
  return logtime;
}
//changes JH 19/11/2022, added for formatting timestamp file
String Print_time(time_t timestamp) {
  char buff[30];
  tm *tm_local=localtime(&timestamp);
  if((tm_local->tm_isdst==1)&(sdOK))timestamp=timestamp-3600;//correction for littlefs bug if dst is active and sdOK
  strftime(buff, 30, "%Y-%m-%d  %H:%M:%S", localtime(&timestamp));//was localtime
  return buff;
}

volatile uint32_t lastHttpMs = 0;  //last request from an app or a browser, for the soft AP grace
/*Download a file from the SD, it is called in void SD_dir()
void SD_file_download(String filename) {
  if (sdOK | LITTLEFS_OK) {
    File download;
    if (sdOK) download = SD_MMC.open("/" + filename);
    if (LITTLEFS_OK) download = LITTLEFS.open("/" + filename);
    if (download) {
      downloading_file = true;
      if (sdOK|LITTLEFS_OK) filename.remove(0, 1);  //remove 1 character starting at index 0, this is /, after downloading -> _filename....
      server.sendHeader("Content-Disposition", "attachment; filename=" + filename);
      server.sendHeader("Connection", "close");
      server.streamFile(download, "application/octet-stream");
      download.close();
    } else {
      ReportFileNotPresent("download");
      downloading_file = false;
    }
  } else {
    ReportSDNotPresent();
  }
}
*/
//Aangepaste versie van Claude met sommige optimeringen
void SD_file_download(String filename) {
  if (sdOK || LITTLEFS_OK) {
    File download;
    if (sdOK) download = SD_MMC.open("/" + filename);
    if (LITTLEFS_OK) download = LITTLEFS.open("/" + filename);
    if (download) {
      downloading_file = true;
      filename.remove(0, 1);   // je bestaande logica
      server.sendHeader("Content-Disposition", "attachment; filename=\"" + filename + "\"");
      server.sendHeader("Connection", "close");

      uint32_t t0 = millis();
      size_t total = download.size();
      size_t sent = server.streamFile(download, "application/octet-stream");
      lastHttpMs = millis();  //a long download counts as being here, for the soft AP grace
      Serial.printf("Download %s: %u van %u bytes, %lu ms, clients=%d\n",
                    filename.c_str(), (unsigned)sent, (unsigned)total,
                    (unsigned long)(millis() - t0), WiFi.softAPgetStationNum());
      download.close();
      downloading_file = false;       // altijd terugzetten
    } else {
      ReportFileNotPresent("download");
      downloading_file = false;
    }
  } else {
    ReportSDNotPresent();
  }
}
//Prints the directory, it is called in void SD_dir()
void printDirectory(const char* dirname, uint8_t levels) {
  File root;
  if (sdOK) root = SD_MMC.open(dirname);
  if (LITTLEFS_OK) root = LITTLEFS.open(dirname);
  if (!root) {
    return;
  }
  if (!root.isDirectory()) {
    return;
  }
  File file = root.openNextFile();
  int i = 0;
  while (file) {
    //Skip hidden / system files from macOS and Windows (._name, .Trashes, .Spotlight-V100,
    //System Volume Information...), they are not log files (issue #13).
    String fname = String(file.name());
    String base = fname.substring(fname.lastIndexOf('/') + 1);
    if (base.startsWith(".") || base == "System Volume Information") {
      file = root.openNextFile();
      continue;
    }
    time_t now;
    time(&now);
    if (webpage.length() > 1000) {
      SendHTML_Content();
    }
    if (file.isDirectory()) {
      if (levels == 1) {
        if (String(file.name()) == "/Archive") {
          webpage += "<tr>\n<td>" + String(file.isDirectory() ? "Dir" : "File") + "</td><td></td><td></td><td></td><td></td></tr>";
          printDirectory(file.name(), levels);  //was levels-1
        }
      }
    } else if ((config.archive_days > 0) & (levels == 2) & (file.getLastWrite() < (now - config.archive_days * 24 * 3600)) & (file.getLastWrite() > EPOCH_2022)) {  //older then xx days but younger then 2021, copy to archive, but not config.txt !!
      //buffer was 40 bytes : with file_date_time = name_date_time_MAC the name is longer -> stack overflow
      char buffer[96];
      snprintf(buffer, sizeof(buffer), "/Archive%s", file.name());  //only rename if not Archive listing !!!
      if ((String(file.name()) != "config.txt") & (String(file.name()) != "/config.txt") & (String(file.name()) != "/config_backup.txt") & (String(file.name()) != "config_backup.txt")) {
        if (sdOK|LITTLEFS_OK) SD_MMC.rename(file.name(), buffer);
      }
    } else {
      String filename = String(file.name());
      if (sdOK|LITTLEFS_OK) filename.remove(0, 1);  //remove 1 character starting at index 0
      webpage += "<tr><td width='20%'>" + filename + "</td>";
      int bytes = file.size();
      String fsize = "";
      time_t file_date = file.getLastWrite();  //changes JH 19/11/2022
      String fd = Print_time(file_date);       //Winscp MLSD expect UTC time !!!
      //if (bytes < 1024)                     fsize = String(bytes)+" B";
      //else if(bytes < (1024 * 1024))        fsize = String(bytes/1024.0,3)+" KB";
      //else if(bytes < (1024 * 1024 * 1024)) fsize = String(bytes/1024.0/1024.0,3)+" MB";
      //else                                  fsize = String(bytes/1024.0/1024.0/1024.0,3)+" GB";
      fsize = String(bytes / 1024.0 / 1024.0, 3) + " MB";  //fsize always in MB !!!
      webpage += "<td>" + fsize + "</td>";
      webpage += "<td>" + fd + "</td>";  //
      webpage += "<td>";
      webpage += F("<form action='/' method='post'>");
      webpage += F("<button type='submit' class='button' name='download'");
      webpage += F("' value='");
      webpage += "download_" + String(file.name());
      webpage += F("'>Download</button>");
      webpage += F("</form>");
      webpage += "</td>";
      webpage += "<td>";
      if ((String(file.name()) != "config.txt") & (String(file.name()) != "/config.txt") & (String(file.name()) != "/config_backup.txt") & (String(file.name()) != "config_backup.txt")) {
        webpage += F("<form action='/' method='post'>");
        webpage += F("<button type='submit' name='delete' class='button_del' onclick='return confirmdelete();'");
        webpage += F("' value='");
        webpage += "delete_" + String(file.name());
        webpage += F("'>Delete</button>");
        webpage += F("</form>");
      }
      webpage += "</td>\n";
      webpage += "</tr>";
    }
    file = root.openNextFile();
    i++;
  }
  file.close();
}

//Delete a file from the SD, it is called in void SD_dir()
void SD_file_delete(String filename) {
  if (sdOK | LITTLEFS_OK) {
    //SendHTML_Header();
    File dataFile;
    if (sdOK) dataFile = SD_MMC.open("/" + filename, FILE_READ);               //Now read data from SD Card
    if (LITTLEFS_OK) dataFile = LITTLEFS.open("/" + filename, FILE_READ);  //Now read data from SD Card
    if (dataFile) {
      if (sdOK) {
        if (SD_MMC.remove("/" + filename)) {
          Serial.println(F("SD File deleted successfully"));
        }  //toegevoegd
      }
      if (LITTLEFS_OK) {
        dataFile.close();
        if (LITTLEFS.remove("/" + filename)) {
          Serial.println(F("LITTLEFS File deleted successfully"));
        }
      }

    }  //toegevoegd
  }    //toegevoegd
       /*
        webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
        webpage += "<tr><th>File '"+filename+"' has been erased</th></tr></table></div>"; 
        webpage += F("<a href='/'>[Back]</a><br><br>");
      }
      else
      { 
        webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
        webpage += F("<tr><th>File was not deleted - error</th></tr></table></div>");
        webpage += F("<a href='/'>[Back]</a><br><br>");
      }
    } else ReportFileNotPresent("delete");
    append_page_footer(); 
    SendHTML_Content();
    SendHTML_Stop();
  } else ReportSDNotPresent();
*/
}

/*********  FUNCTIONS  **********/
void SD_dir(int archive);
void SD_directory(void) {
  SD_dir(0);
}
void SD_archive_list(void) {
  SD_dir(1);
}
void SD_archive_file(void) {
  SD_dir(2);
}
void GPSTC_info(char* GPSTC_post );
void GPSTC_Upload(void){
  lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
  char gpstc_post[2000]="";
  GPSTC_info(gpstc_post);
  server.sendContent(gpstc_post);
}
//POST /sleep : turn the logger off from an app, after the files are fetched (GET /sleep answers 405: the app's capability check).
//Only a flag here, taskOne turns the logger off WEB_SLEEP_DELAY ms later through the normal off path
//(same as a long push), so this answer still reaches the client first. A GET never turns it off.
volatile bool web_sleep_request = false;
uint32_t web_sleep_millis = 0;
void Web_sleep(void) {
  server.sendHeader("Connection", "close");
  server.send(200, "text/plain", "Going to sleep");
  server.client().stop();
  web_sleep_millis = millis();
  web_sleep_request = true;
  Serial.println("Sleep requested from web");
}
//Initial page of the server web, list directory and give you the chance of deleting and uploading
void SD_dir(int archive) {
  lastHttpMs = millis();
  if (sdOK | LITTLEFS_OK) {
    //Action acording to post, dowload or delete, by MC 2022
    if (server.args() > 0)  //Arguments were received, ignored if there are not arguments
    {
      Serial.println(server.arg(0));

      String Order = server.arg(0);
      Serial.println(Order);

      if (Order.indexOf("download_") >= 0) {
        Order.remove(0, 9);
        SD_file_download(Order);
        Serial.println(Order);
      }

      if ((server.arg(0)).indexOf("delete_") >= 0) {
        Order.remove(0, 7);
        SD_file_delete(Order);
        Serial.println(Order);
      }
    }
    File root;
    if (sdOK) root = SD_MMC.open("/");
    if (LITTLEFS_OK) root = LITTLEFS.open("/");
    /*
    uint64_t free_kbytes=0;
    if(LITTLEFS_OK) free_kbytes = (LITTLEFS.totalBytes() - LITTLEFS.usedBytes())/1024;
    if(sdOK) {
        uint64_t totalBytes=SD_MMC.totalBytes();
        uint64_t usedBytes=SD_MMC.usedBytes();
        free_kbytes=(totalBytes-usedBytes)/1024;
        }   
    int data_rate = (config.logGPY*24+config.logUBX*100+config.logSBP*32)*config.sample_rate+config.logGPX*230;
    int logtime_left_sec = free_kbytes/data_rate*1024;
    int logtime_left_min = logtime_left_sec/60; 
    */  
    float bat_perc = 100 * (1 - (VOLTAGE_100 - RTC_voltage_bat) / (VOLTAGE_100 - VOLTAGE_0));
    if (bat_perc>100)bat_perc=100;
     if (bat_perc<0)bat_perc=0;
    String font_color_start = "<FONT COLOR=\"RED\">";
    String font_color_end ="</FONT>"; 
    String voltage_percent;
    String free_space = "Free storage space = " + file_size(Free_space()) + ". Logspace left: "+logtime_left(Logtime_left(Free_space()));
    if(Logtime_left(Free_space())<200)free_space= "<h3>"+ font_color_start+free_space+font_color_end + "</h3>";
    String voltage_lipo = "&emsp;Bat voltage = " + String(RTC_voltage_bat, 2) + " Volt";
    String firmware = "Firmware "+ String(SW_version);
    String gps_warning = "<h3>"+ font_color_start+"Sample-rate too high for the actual gnss setting, possible lost points in the log file !!"+font_color_end + "</h3>";
    String CPU_freq =  "<h3>"+ font_color_start+"For 5 or 10 Hz sample_rate, CPU freq of 80 MHz is sufficient. For 20 Hz, CPU freq of 240 MHz gives the maximal performance."+font_color_end + "</h3>";
    String Data_rate_high = "<h3>"+ font_color_start+"Max 2 file types set to ON, otherwise data rate too high and lost points possible !!"+font_color_end + "</h3>";
    String Shutdown_low = "<h3>"+ font_color_start+"Shutdown voltage in config lower then 3.1V, power down when lipo goes low !!"+font_color_end + "</h3>";
    /*
    .gpy = ca 24 byte/datapoint
    .ubx = 100 byte/datapoint
    .gpx = 230 byte/sekonde
    .sbp = 32 bytes/datapoint
  Datarate/sek = (sum)*data_rate+ .gpx
  Free_space/datarate/60 = minutes Logspace left
*/
    
    
    bool GPS_warning=false;
    bool CPU_freq_warning = false;
    bool Shutdown_warning = false;
    bool Data_rate_overload = false;
    if(bat_perc<VOLTAGE_LOW) voltage_percent = "&emsp;"+font_color_start+"Bat = " + String(bat_perc,0)+" % &emsp;"+font_color_end;
    else voltage_percent = "&emsp;Bat % = " + String(bat_perc,0)+" % &emsp;";
    if ((config.ublox_type == M10_9600BD) | (config.ublox_type == M10_38400BD) | (config.ublox_type == M10_115200BD)|(config.ublox_type == AUTO_DETECT)) {  //limit sample rate for 3/4 GNSS M10, prevent lost points
      if (((config.gnss == 3) & (config.sample_rate> 10)) | ((config.gnss== 4) & (config.sample_rate > 8)) | ((config.gnss== 5) & (config.sample_rate > 4))) {GPS_warning=true;}
       }
    if(config.M10_high_nav) {GPS_warning=false;} 
    if((config.sample_rate==20)&!(config.cpu_freq<160))CPU_freq_warning=true;
    if(config.shutdown_voltage<3.1) Shutdown_warning=true;
    if (root) {
      root.rewindDirectory();
      SendHTML_Header();
      webpage += F("<table id='esplogger'>");
      webpage += "<h3>" + free_space + voltage_lipo + voltage_percent + firmware + "</h3>";
      if(GPS_warning) webpage += gps_warning;
      if(CPU_freq_warning) webpage += CPU_freq;
      if(Data_rate_overload)webpage += Data_rate_high;
      if(Shutdown_warning)webpage += Shutdown_low;
      webpage += F("<tr><th>Name</th><th>Size</th><th>Timestamp</th><th>Download</th><th>Delete</th></tr>");
      printDirectory("/", archive);
      webpage += F("\n</table>");
      SendHTML_Content();
      root.close();
    } else {
      SendHTML_Header();
      webpage += F("<h3>No Files Found</h3>");
    }
    append_page_footer();
    SendHTML_Content();
    SendHTML_Stop();  //Stop is needed because no content length was sent
  } else ReportSDNotPresent();
}

//ReportCouldNotCreateFile
void ReportCouldNotCreateFile(String target) {
  SendHTML_Header();
  webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
  webpage += F("<tr><th>Could Not Create Uploaded File (write-protected?)</th></tr></table></div>");
  webpage += F("<a href='/");
  webpage += target + "'>[Back]</a><br><br>";
  append_page_footer();
  SendHTML_Content();
  SendHTML_Stop();
}
//Upload a file to the SD
void File_Upload() {
  lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
  append_page_header();
  webpage += F("<FORM action='/fupload' method='post' enctype='multipart/form-data'>");
  webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
  webpage += F("<tr><th>select File to Upload</th><th>Action</th></tr>");
  webpage += F("<tr><td><input type='file' name='fupload' id = 'fupload' value=''></td><td>");
  webpage += F("<button class='button' type='submit'>Upload File</button></td></tr>");
  webpage += F("</table></div></FORM>");
  webpage += F("<a href='/'>[Back]</a><br><br>");
  append_page_footer();
  server.send(200, "text/html", webpage);
}

//Handles the file upload a file to the SD
File UploadFile;
//Upload a new file to the Filing system
void handleFileUpload() {
  HTTPUpload& uploadfile = server.upload();
  lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
  if (uploadfile.status == UPLOAD_FILE_START) {
    String filename = uploadfile.filename;
    if (!filename.startsWith("/")) filename = "/" + filename;
    Serial.print("Upload File Name: ");
    Serial.println(filename);
    if (sdOK) {
      SD_MMC.remove(filename);                         //Remove a previous version, otherwise data is appended the file again
      UploadFile = SD_MMC.open(filename, FILE_WRITE);  //Open the file for writing in SD (create it, if doesn't exist)
    }
    if (LITTLEFS_OK) {
      LITTLEFS.remove(filename);                         //Remove a previous version, otherwise data is appended the file again
      UploadFile = LITTLEFS.open(filename, FILE_WRITE);  //Open the file for writing in SD (create it, if doesn't exist)
    }
    filename = String();
  } else if (uploadfile.status == UPLOAD_FILE_WRITE) {
    if (UploadFile) UploadFile.write(uploadfile.buf, uploadfile.currentSize);  // Write the received bytes to the file
  } else if (uploadfile.status == UPLOAD_FILE_END) {
    if (UploadFile)  //If the file was successfully created
    {
      UploadFile.close();  //Close the file again
      Serial.print("Upload Size: ");
      Serial.println(uploadfile.totalSize);
      webpage = "";
      append_page_header();
      webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
      webpage += F("<tr><th>File was successfully uploaded</th></tr>");
      webpage += F("<tr><th>Uploaded File Name: ");
      webpage += uploadfile.filename + "</th></tr>";
      webpage += F("<tr><th>File Size: ");
      webpage += file_size(uploadfile.totalSize/1024) + "</th></tr></table></div>";
      webpage += F("<a href='/'>[Back]</a><br><br>");
      append_page_footer();
      server.send(200, "text/html", webpage);   
    } else {
      ReportCouldNotCreateFile("upload");
    }
  }
}

//Config Part - allow to change the config on txt by webinterface
void Config_TXT() {
  lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
  append_page_header();
  webpage += html_config_header;
  html_config(webpage);
  webpage += html_config_footer;
  append_page_footer();
  server.send(200, "text/html", webpage);
}

//Result page of the config upload, also used for all error cases (the browser always gets an answer)
void sendConfigResult(const String& message) {
  SendHTML_Header();
  webpage += F("<div style='overflow-x:auto;'><table id='esplogger'>");
  webpage += "<tr><th>" + message + "</th></tr></table></div>";
  webpage += F("<a href='/config'>[Back]</a><br><br>");
  append_page_footer();
  SendHTML_Content();
  SendHTML_Stop();
}

//Returns a form field as raw JSON number text (for serialized()), or the fallback if the field
//is empty or not a plain decimal number. serialized() writes the text 1:1 into the json, so an
//empty field would give "cal_bat": , = invalid json -> config_fail @ boot -> wlan settings lost !
//A comma as decimal separator ("3,6") is accepted and converted to a point.
String jsonNumber(const String& name, const char* fallback) {
  String v = server.arg(name);
  v.trim();
  v.replace(',', '.');
  if (v.length() == 0 || v.length() > 12) return fallback;
  bool digit = false, point = false;
  int decimals = 0;
  for (unsigned int i = 0; i < v.length(); i++) {
    char c = v[i];
    if (c >= '0' && c <= '9') {
      digit = true;
      if (point) decimals++;
    } else if (c == '.' && !point) point = true;
    else if (c == '-' && i == 0) continue;
    else return fallback;
  }
  if (!digit) return fallback;
  if (decimals > 6) decimals = 6;
  //Re-format, so "1." / ".5" / "01" (not valid json) become "1" / "0.5" / "1",
  //but the number of decimals stays as typed : "1.9438" stays "1.9438", "3.60" stays "3.60".
  return String(v.toDouble(), (unsigned int)decimals);
}

void handleConfigUpload() {
  lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
  if (!(sdOK | LITTLEFS_OK)) {
    ReportSDNotPresent();
    return;
  }
  //Only accept a complete form. A request without the form fields (old browser tab, history,
  //typing the url) would otherwise write a config.txt with only empty / zero values.
  if (!server.hasArg("ssid") || !server.hasArg("sample_rate") || !server.hasArg("UBXfile")) {
    sendConfigResult(F("Incomplete form, config.txt was NOT changed"));
    return;
  }
  {  //own scope : the 2 KB json document is freed before the answer page is built
    StaticJsonDocument<2048> doc;
    // Set the values in the document
    //Serial.println("calspeed:"+server.arg("cal_speed"));
    //gnss 4 = GPS + GALILEO + BEIDOU_B1C
    //gnss x = GPS + GLONASS + BEIDOU   (impossible for the M10 ???)
    //gnss 3 = GPS + GLONASS + GALILEO
    //gnss 2 = GPS + GLONASS (default M8 ROM 2)
    //gnss 1 = GPS + GALILEO (not working for M8)
    //gnss 0 = GPS + BEIDOU
    String cal_bat = jsonNumber("cal_bat", "1.75");
    doc["cal_bat"] = serialized(cal_bat);
    config.cal_bat = cal_bat.toFloat();
    doc["cal_speed"] = serialized(jsonNumber("cal_speed", "3.6"));
    doc["sample_rate"] = server.arg("sample_rate").toInt();
    doc["gnss"] = server.arg("gnss").toInt();
    doc["max_Svs"] = server.arg("max_Svs").toInt();
    doc["M10_full_power"] = server.arg("M10_full_power").toInt();
    doc["M10_min_elevation"] = server.arg("M10_min_elevation").toInt();
    doc["speed_screen"] = server.arg("speed_screen");
    doc["speed_large_font"] = server.arg("speed_large_font").toInt();
    doc["bar_length"] = server.arg("bar_length").toInt();
    doc["stat_screen"] = server.arg("stat_screen");
    doc["Stat_screens_time"] = server.arg("Stat_screens_time").toInt();
    doc["stat_speed"] = server.arg("stat_speed").toInt();
    doc["start_logging_speed"] = server.arg("start_logging_speed").toInt();
    doc["archive_days"] = server.arg("archive_days").toInt();
    doc["gpio12_screen"] = server.arg("gpio12_screen");
    doc["Board_Logo"] = server.arg("Board_Logo").toInt();
    doc["Sail_Logo"] = server.arg("Sail_Logo").toInt();
    doc["sleep_off_screen"] = server.arg("sleep_off_screen").toInt();
    doc["screen_orientation"] = server.arg("screen_orientation").toInt();
    doc["logTXT"] = server.arg("logTXT").toInt();
    doc["logSBP"] = server.arg("logSBP").toInt();
    doc["logUBX"] = server.arg("logUBX").toInt();
    doc["logUBX_nav_set"] = server.arg("logUBX_nav_set").toInt();
    doc["logGPY"] = server.arg("logGPY").toInt();
    #ifdef AUTO_UPLOAD_SPEEDSURF
    doc["auto_upload_speedsurf"] = server.arg("auto_upload").toInt();
    #endif
    doc["logGPX"] = server.arg("logGPX").toInt();
    doc["file_date_time"] = server.arg("file_date_time").toInt();
    doc["dynamic_model"] = server.arg("dynamic_model").toInt();
    doc["GPIO12_screens"] = server.arg("GPIO12_screens").toInt();
    doc["ublox_type"] = server.arg("GPS_Type").toInt();//select is named GPS_Type, is overwritten @ boot by EEPROM value !!!
    doc["cpu_freq"] = server.arg("CPU_freq").toInt();
    doc["timezone"] = serialized(jsonNumber("timezone", "1.0"));
    doc["timezone_DST"] = server.arg("timezone_DST").toInt();
    doc["UBXfile"] = server.arg("UBXfile");
    doc["Sleep_info"] = server.arg("Sleep_info");
    doc["ssid"] = server.arg("ssid");
    doc["password"] = server.arg("password");
    doc["ssid2"] = server.arg("ssid2");
    doc["password2"] = server.arg("password2");
    apiKeyShort = server.arg("apiKeyShort");
    // Kopiëer de String veilig naar de globale char-array 'apiKey'
    //apiKeyString.toCharArray(apiKey, MAX_API_KEY_LENGTH);
    String shutdown_voltage = jsonNumber("shutdown_voltage", "3.2");
    doc["shutdown_voltage"] = serialized(shutdown_voltage);
    config.shutdown_voltage = shutdown_voltage.toFloat();
    doc["track_distance"] = server.arg("track_distance").toInt();
    doc["p1_lon"] = server.arg("p1_lon");
    doc["p1_lat"] = server.arg("p1_lat");
    doc["p2_lon"] = server.arg("p2_lon");
    doc["p2_lat"] = server.arg("p2_lat");

    int Ublox_type = server.arg("GPS_Type").toInt();
    if(Ublox_type == 0xFF) {  //not in config.txt but saved in EEPROM !!!)
      preferences.begin("gps_config", false); 
      preferences.putUChar("ublox_type", Ublox_type);
      preferences.end();
    }
    config.M10_high_nav = server.arg("M10_high_nav").toInt();
    if( config.M10_high_nav == SET_M10_HIGH_NAV) {  //not in config.txt but saved in EEPROM !!!)
      preferences.begin("gps_config", false);
      preferences.putUChar("M10_high_nav", SET_M10_HIGH_NAV);
      preferences.end();
      //config.M10_high_nav=SET_M10_HIGH_NAV;
    }
    apiKeyShort.trim();
    if(apiKeyShort.length()>35){
      preferences.begin("gps_config", false); // Open namespace in read-write modus
      // Sla de string permanent op onder de naam "api_key"
      preferences.putString("api_key", apiKeyShort);  
      preferences.end(); // Sluit en sla fysiek op 
      // Update direct de actieve globale char-array voor de uploadTask
      apiKeyShort.toCharArray(apiKey, MAX_API_KEY_LENGTH);
      // Een nieuwe sleutel krijgt een nieuwe kans: na een 401/403 stond de upload
      // anders stil tot een reboot, ook met de goede sleutel erin.
      apiKeyValid = true;
      // En de pagina toont daarna weer alleen het begin, zoals na een boot.
      apiKeyShort = kortApiKey(apiKeyShort);
    }
    //Write the new config first to a temporary file. Only if that worked, the old config.txt
    //becomes config_backup.txt and the temporary file becomes config.txt.
    //Before, config.txt was renamed first : if writing failed, there was no config.txt anymore.
    fs::FS& fs = sdOK ? (fs::FS&)SD_MMC : (fs::FS&)LITTLEFS;
    File file = fs.open("/config.tmp", FILE_WRITE);
    if (!file) {
      Serial.println(F("Failed to create /config.tmp"));
      sendConfigResult(F("Could not create the file (SD full / write-protected?), config.txt was NOT changed"));
      return;
    }
    size_t written = serializeJsonPretty(doc, file);
    file.close();
    if (written == 0) {
      Serial.println(F("Failed to write to /config.tmp"));
      fs.remove("/config.tmp");
      sendConfigResult(F("Failed to write the file, config.txt was NOT changed"));
      return;
    }
    if (config.config_fail == 2) {
      fs.remove("/config.txt");                         //config.txt was unreadable, keep the good config_backup.txt
    } else {
      fs.remove("/config_backup.txt");                  //rename fails on FAT if the target exists
      if (fs.exists("/config.txt")) fs.rename("/config.txt", "/config_backup.txt");
    }
    if (!fs.rename("/config.tmp", "/config.txt")) {
      Serial.println(F("Failed to rename /config.tmp -> /config.txt"));
      sendConfigResult(F("Failed to save config.txt, the previous config is in config_backup.txt"));
      return;
    }
    config.config_fail = 0;
  }
  sendConfigResult(F("Upload was successful!"));
  if (server.arg("reboot") == "yes") {
    Ublox_off();
    delay(1000);
    ESP.restart();  //restart as wanted
  }
}

//end SD Card webinterface download section

//begin OTA
/* Style */
String style =
  "<style>#file-input,input{width:100%;height:44px;border-radius:4px;margin:10px auto;font-size:15px}"
  "input{background:#f1f1f1;border:0;padding:0 15px}body{background:#3498db;font-family:'sans-serif';font-size:14px;color:#777}"
  "#file-input{padding:0;border:1px solid #ddd;line-height:44px;text-align:left;display:block;cursor:pointer}"
  "#bar,#prgbar{background-color:#f1f1f1;border-radius:10px}#bar{background-color:#3498db;width:0%;height:10px}"
  "form{background:#fff;max-width:358px;margin:75px auto;padding:30px;border-radius:5px;text-align:center}"
  ".btn{background:#3498db;color:#fff;cursor:pointer}</style>";

/* Login page *//*
void makeLoginString(void) {
  String actual_SW = SW_version;
  String e_type = E_paper_version;
  loginIndex = "";
  loginIndex += F("<form name=loginForm>");
  loginIndex += F("<h1>ESP32 Login</h1>");
  loginIndex += F("<h2>Actual firmware : ");
  loginIndex += actual_SW + "</h2>";
  loginIndex += F("<h2>");
  loginIndex += e_type + "</h2>";
  loginIndex += F("<input name=userid placeholder='User ID'> ");
  loginIndex += F("<input name=pwd placeholder=Password type=Password> ");
  loginIndex += F("<input type=submit onclick=check(this.form) class=btn value=Login></form>");
  loginIndex += F("<script>");
  loginIndex += F("function check(form) {");
  loginIndex += F("if(form.userid.value=='admin' && form.pwd.value=='admin')");  //hier wordt het paswoord bepaald !!
  loginIndex += F("{window.open('/serverIndex')}");
  loginIndex += F("else");
  loginIndex += F("{alert('Error Password or Username')}");
  loginIndex += F("}");
  loginIndex += F("</script>");
  loginIndex += style;
}
*/
void makeLoginString(void) {
  String actual_SW = SW_version;
  String e_type = E_paper_version; 
  // Haal de partitiegrootte op en bereken het aantal MB (met 2 decimalen)
  String partition_size_str = "Onbekend";
  const esp_partition_t* running_partition = esp_ota_get_running_partition();
  if (running_partition != NULL) {
    float size_mb = (float)running_partition->size / 1024.0 / 1024.0;
    partition_size_str = String(size_mb, 2) + " MB";
  }
  loginIndex = "";
  loginIndex += F("<form name=loginForm>");
  loginIndex += F("<h1>ESP32 Login</h1>");
  loginIndex += F("<h2>Actual firmware : ");
  loginIndex += actual_SW + "</h2>";
  // --- HIER IS DE PARTITIE GROOTTE TOEGEVOEGD ---
  loginIndex += F("<h2>.bin has to fit in this Partition : ");
  loginIndex += partition_size_str + "</h2>";
  // ----------------------------------------------
  loginIndex += F("<h2>");
  loginIndex += e_type + "</h2>";
  loginIndex += F("<input name=userid placeholder='User ID'> ");
  loginIndex += F("<input name=pwd placeholder=Password type=Password> ");
  loginIndex += F("<input type=submit onclick=check(this.form) class=btn value=Login></form>");
  loginIndex += F("<script>");
  loginIndex += F("function check(form) {");
  loginIndex += F("if(form.userid.value=='admin' && form.pwd.value=='admin')");  //hier wordt het paswoord bepaald !!
  loginIndex += F("{window.open('/serverIndex')}");
  loginIndex += F("else");
  loginIndex += F("{alert('Error Password or Username')}");
  loginIndex += F("}");
  loginIndex += F("</script>");
  loginIndex += style;
}

/* Server Index Page */
//https://github.com/italocjs/ESP32_OTA_APMODE/blob/main/Main.cpp
//Plain JavaScript, no external libraries (jQuery from googleapis was removed):
//in AP mode the browser has no internet access, so the page has to work stand-alone (issue #16).
//action='/update' is also the fallback if JavaScript is disabled.
String serverIndex =
  "<form method='POST' action='/update' enctype='multipart/form-data' id='upload_form'>"
  "<input type='file' name='update' id='file' accept='.bin' onchange='sub(this)' style='display:none'>"
  "<label id='file-input' for='file'>   Choose file...</label>"
  "<input type='submit' class='btn' value='Update'>"
  "<br><br>"
  "<a href='/'>download files</a>"
  "<div id='prg'></div>"
  "<br><div id='prgbar'><div id='bar'></div></div><br></form>"
  "<script>"
  "function sub(obj){"
  "var fileName = obj.value.split('\\\\');"
  "document.getElementById('file-input').innerHTML = '   '+ fileName[fileName.length-1];"
  "}"
  "document.getElementById('upload_form').addEventListener('submit', function(e){"
  "e.preventDefault();"
  "if (!document.getElementById('file').files.length) { alert('Choose a .bin file first'); return; }"
  "var prg = document.getElementById('prg');"
  "var bar = document.getElementById('bar');"
  "var xhr = new XMLHttpRequest();"
  "xhr.upload.addEventListener('progress', function(evt) {"
  "if (evt.lengthComputable) {"
  "var per = Math.round(evt.loaded / evt.total * 100);"
  "prg.innerHTML = 'progress: ' + per + '%';"
  "bar.style.width = per + '%';"
  "}"
  "});"
  "xhr.onload = function() {"
  "prg.innerHTML = (xhr.responseText == 'OK') ? 'Update OK, the logger reboots now...' : 'Update FAILED';"
  "};"
  "xhr.onerror = function() { prg.innerHTML = 'Upload error, connection lost?'; };"
  "xhr.open('POST', '/update');"
  "xhr.send(new FormData(this));"
  "});"
  "</script>"
  + style;

const uint16_t OTA_CHECK_INTERVAL = 20000;  // ms
uint32_t _lastOTACheck = 0;

/* setup function */
void OTA_setup(void) {
  //Wifi connection already started !!
  /*use mdns for host name resolution*/

  /* add initialize sd card */
  if (!MDNS.begin(host)) {  //http://esp32.local
    Serial.println("Error config up MDNS responder!");
    while (1) {
      delay(1000);
    }
  }
  Serial.println("mDNS responder started");
  /*return index page which is stored in serverIndex */
  server.on("/firmware", HTTP_GET, []() {
    lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
    makeLoginString();
    server.sendHeader("Connection", "close");
    server.send(200, "text/html", loginIndex);
  });
  server.on("/serverIndex", HTTP_GET, []() {
    lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
    server.sendHeader("Connection", "close");
    server.send(200, "text/html", serverIndex);
  });
  //add webserver and fileupload part
  server.on("/", SD_directory);
  server.on("/archive_list", SD_archive_list);
  server.on("/archive_file", SD_archive_file);
  server.on("/upload", File_Upload);
  server.on("/gpstc",GPSTC_Upload);
  server.on("/sleep", HTTP_POST, Web_sleep);
  server.on("/sleep", HTTP_GET, []() {
    //GET never turns the logger off (prefetch, crawler); a 405 here tells an app this firmware has POST /sleep
    lastHttpMs = millis();  //also the app's keep-alive, every 15 s
    server.sendHeader("Allow", "POST");
    server.send(405, "text/plain", "Use POST to turn the logger off");
  });
  server.on("/fupload", HTTP_POST, []() {
      server.send(200);
    },
    handleFileUpload);
  server.on("/config", Config_TXT);
  server.on("/configupload", HTTP_POST, handleConfigUpload);  //POST only, a GET must never overwrite config.txt
  /*handling uploading firmware file */
  server.on("/update", HTTP_POST, []() {
      server.sendHeader("Connection", "close");
      server.send(200, "text/plain", (Update.hasError()) ? "FAIL" : "OK");
      Ublox_off();
      delay(1000);  //to force the ublox again to default (9600 bd)
      ESP.restart();
    },
    []() {
      HTTPUpload& upload = server.upload();
      static bool update_rejected = false;  //set when the file is not a valid firmware, the running firmware stays untouched
      lastHttpMs = millis();  //a person on this page is here, for the soft AP grace
      if (upload.status == UPLOAD_FILE_START) {
        Serial.printf("Update: %s\n", upload.filename.c_str());
        update_rejected = false;
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {  //start with max available size
          Update.printError(Serial);
          update_rejected = true;
        }
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (update_rejected) return;  //ignore the rest of a rejected upload
        //first block : totalSize is still 0 ; every ESP32 app image starts with magic byte 0xE9, anything else is not a firmware .bin
        if (upload.totalSize == 0 && upload.buf[0] != 0xE9) {
          Serial.println("Update rejected : not a valid ESP32 firmware file");
          Update.abort();
          update_rejected = true;
          return;
        }
        /* flashing firmware to ESP*/
        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
          Update.printError(Serial);
          Update.abort();  //.bin too big for the partition, or write error : stop, running firmware stays untouched
          update_rejected = true;
        }
      } else if (upload.status == UPLOAD_FILE_END) {
        if (update_rejected) {
          Serial.println("Update FAILED, firmware not changed");
        } else if (Update.end(true)) {  //true to set the size to the current progress
          Serial.printf("Update Success: %u\nRebooting...\n", upload.totalSize);
        } else {
          Update.printError(Serial);
        }
      }
    });
  server.begin();

  _lastOTACheck = millis();
}

#if defined USE_AUTO_OTA_UPDATE
#include "HTTPClient.h"
/**
 * from https://github.com/platformio/bintray-secure-ota
*/
#define STRINGV(s) #s
#ifndef OTA_URL
#define OTA_URL http://esplogger.majasa.ee
#endif
#ifndef OTA_PATH
#define OTA_PATH / api / firmware / versions /
#endif
//const char *test_host = "http://esplogger.majasa.ee";  
// Connection port (HTTPS)
const int port = 443;

// Connection timeout
const uint32_t RESPONSE_TIMEOUT_MS = 5000;

// Variables to validate firmware content
volatile int contentLength = 0;
volatile bool isValidContentType = false;

inline String getHeaderValue(String header, String headerName) {
  return header.substring(strlen(headerName.c_str()));
}

String getApiHost() {
  return String("https://esplogger.majasa.ee");
  //return String(STRINGV(OTA_URL));
}

String getLatestVersionRequestPath() {
  //String path = STRINGV(OTA_PATH);
  String path ="https://esplogger.majasa.ee/api/firmware/versions/";
  return String(path + "_stable");
}

String getBinaryRequestPath(const String& version) {
  return String("/api/firmware/versions/" + version + "/firmware_v_" + version + ".bin");
}

void processOTAUpdate(const String version) {
  String currentHost = getApiHost();
  String prevHost = currentHost;
  String firmwarePath = getBinaryRequestPath(version);
  if (!firmwarePath.endsWith(".bin")) {
    Serial.println("Unsupported binary format. OTA update cannot be performed!");
    return;
  }
  WiFiClientSecure client;
  client.setInsecure();
  //WiFiClient client;
  if (!client.connect(currentHost.c_str(), port)) {
    Serial.println("Cannot connect to " + currentHost);
    return;
  }
  bool redirect = true;
  while (redirect) {
    if (currentHost != prevHost) {
      client.stop();
      //client.setCACert(bintray.getCertificate(currentHost));
      if (!client.connect(currentHost.c_str(), port)) {
        Serial.println("Redirect detected! Cannot connect to " + currentHost + " for some reason!");
        return;
      }
    }
    client.print(String("GET ") + firmwarePath  + " HTTP/1.1\r\n");
   // client.print(String("Host: ") + currentHost + "\r\n");
   // client.print("Cache-Control: no-cache\r\n");
    client.print("Connection: close\r\n\r\n");

    unsigned long timeout = millis();
    while (client.available() == 0) {
      if (millis() - timeout > RESPONSE_TIMEOUT_MS) {
        Serial.println("Client Timeout !");
        client.stop();
        return;
      }
    }
    while (client.available()) {
      String line = client.readStringUntil('\n');
      Serial.println(line);
      // Check if the line is end of headers by removing space symbol
      line.trim();
      // if the the line is empty, this is the end of the headers
      if (!line.length()) {
        break;  // proceed to OTA update
      }
      // Check allowed HTTP responses
      if (line.startsWith("HTTP/1.1")) {
        if (line.indexOf("200") > 0) {
          Serial.println("Got 200 status code from server. Proceeding to firmware flashing");
          redirect = false;
        } else if (line.indexOf("302") > 0) {
          Serial.println("Got 302 status code from server. Redirecting to the new address");
          redirect = true;
        } else {
          Serial.println("Could not get a valid firmware url");
          //Unexptected HTTP response. Retry or skip update?
          redirect = false;
        }
      }

      // Extracting new redirect location
      if (line.startsWith("Location: ")) {
        String newUrl = getHeaderValue(line, "Location: ");
        Serial.println("Got new url: " + newUrl);
        newUrl.remove(0, newUrl.indexOf("//") + 2);
        currentHost = newUrl.substring(0, newUrl.indexOf('/'));
        newUrl.remove(newUrl.indexOf(currentHost), currentHost.length());
        firmwarePath = newUrl;
        Serial.println("firmwarePath: " + firmwarePath);
        continue;
      }

      // Checking headers
      if (line.startsWith("content-length: ")) {
        contentLength = atoi((getHeaderValue(line, "content-length: ")).c_str());
        Serial.println("Got " + String(contentLength) + " bytes from server");
      }

      if (line.startsWith("content-type: ")) {
        String contentType = getHeaderValue(line, "content-type: ");
        Serial.println("Got " + contentType + " payload.");
        if (contentType == "application/octet-stream") {
          isValidContentType = true;
        }
      }
    }

    // check whether we have everything for OTA update
    if (contentLength && isValidContentType) {
      Serial.println("Starting Over-The-Air update. This may take some time to complete ...");
    } else {
      Serial.println("There was no valid content in the response from the OTA server!");
      client.flush();
    }
  }
}

String requestHTTPContent() {
  String payload = "";
  String currentHost = getApiHost();
  WiFiClientSecure client;
  client.setInsecure();
  String versionPath = getLatestVersionRequestPath();
  Serial.println(versionPath);
  if (!client.connect(currentHost.c_str(), port)) {
    Serial.println("request : Cannot connect to " + currentHost);
    return payload;
  }
  client.print(String("GET ") + versionPath + " HTTP/1.1\r\n");
  Serial.println(String("GET ") + versionPath + " HTTP/1.1\r\n");
  //client.print(String("Host: ") + currentHost + "\r\n");
  //Serial.println(String("Host: ") + currentHost + "\r\n");
  client.print("Cache-Control: no-cache\r\n");
  client.print("Connection: close\r\n\r\n");
  unsigned long timeout = millis();
  while (client.available() == 0) {
    if (millis() - timeout > RESPONSE_TIMEOUT_MS) {
      Serial.println("Client Timeout !");
      client.stop();
      return payload;
    }
  }
  while (client.available()) {
    String line = client.readStringUntil('\n');
    line.trim();
    Serial.print("Return  ");
    Serial.print(line);
    Serial.print(" length");
    Serial.println(line.length());
    int content = 0;
   
    // if the the line is empty, this is the end of the headers
    if (!content && !line.length()) {
      content = 1;  // proceed to OTA update
      continue;
    }
    if (line.startsWith("content-type: ")) {
      String contentType = getHeaderValue(line, "content-type: ");
      Serial.println(contentType);
      //if (contentType == "text/plain") {
      //if (contentType == "application/octet_stream") { 
      if(true){
        Serial.println("ValidContentType") ;
        isValidContentType = true;
      }
      continue;
    }
    if (isValidContentType && content == 1) {
      if (!line.length()) {
        Serial.println("isValidContentType && content == 1");
        continue;
      }
      payload += line;
      Serial.print(payload);Serial.print(" Line length "); Serial.println(line.length());
      break;  //1 line for version string
    }
  }
  client.flush();
  Serial.println(payload);
  return payload;
}

void checkFirmwareUpdates() {
  // Fetch the latest firmware version
 // const String latest = requestHTTPContent();
  const String latest = "https://github.com/RP6conrad/ESP-GPS-Logger/blob/master/Bin_files_B74/Rtos5.89B74.bin"
  if (latest.length() == 0) {
    Serial.println("Could not load info about the latest firmware, so nothing to update. Continue ...");
    return;
  } else if (atoi(latest.c_str()) <= VERSION) {
    //Serial.println("The current firmware is up to date. Continue ...");
    return;
  }

  Serial.println("There is a new version of firmware available: v." + latest);
 // https://github.com/RP6conrad/ESP-GPS-Logger/blob/master/Bin_files_B74/Rtos5.89B74.bin
  processOTAUpdate(latest);
}

#endif