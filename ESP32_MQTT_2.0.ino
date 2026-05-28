// ============================================================
//  Smart Window Lighting System — ESP32-C3 SuperMini
//  Version 2.0 — MQTT + 21 Patterns + ArduinoOTA + Fast Reconnect + Remote Restart
//  Compatible: ESP32 Arduino core 3.x, ESP32-C3
//  Libraries: PubSubClient, ArduinoJson
// ============================================================

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoOTA.h>   // Over-the-Air wireless firmware update
#include <ArduinoJson.h>
#include <Preferences.h>
#include <math.h>

// ── WiFi & MQTT Configuration ─────────────────────────────
const char* WIFI_SSID     = "TP-Link_5C26";
const char* WIFI_PASSWORD = "90254635";
const char* MQTT_BROKER   = "192.168.1.101";
const int   MQTT_PORT     = 1883;
// ── OTA password — required in Arduino IDE when uploading wirelessly
// Change this before deploying to production
#define OTA_PASSWORD  "smartwindow2026"

const int   WINDOW_ID     = x;           // Change 1-18 per box

// ── Pin Definitions ───────────────────────────────────────
#define LED_PIN   2
#define NUM_LEDS  16    // Full 16 LED border frame
// ── LED Wiring Order ──────────────────────────────────────
// Start: bottom-right corner, wiring goes CLOCKWISE:
// RIGHT edge (bottom→top): LEDs 0,1,2,3
// TOP edge   (right→left): LEDs 4,5,6,7
// LEFT edge  (top→bottom): LEDs 8,9,10,11
// BOTTOM edge(left→right): LEDs 12,13,14,15
// Interior positions (1,1)(1,2)(2,1)(2,2) have no LED
// Node-RED matrix publisher maps pixels to correct LED indices
#define TEMP_PIN  0
#define BTN_PIN   9  // Confirmed GPIO9 on ESP32-C3 SuperMini
#define STAT_LED  8     // Active LOW

// ── MQTT Topics ───────────────────────────────────────────
char TOPIC_COMMAND[40];
char TOPIC_STATUS[40];
char TOPIC_TEXT[40];
char TOPIC_ALL[40];
char TOPIC_LWT[40];
char CLIENT_ID[20];

// ── LED Frame Buffers ─────────────────────────────────────
struct Colour { uint8_t r, g, b; };
Colour leds[NUM_LEDS];       // current pattern renders here
Colour ledsFrom[NUM_LEDS];   // cross-fade source frame
uint8_t brightness = 160;

// ── Cross-Fade Transition ─────────────────────────────────
bool     inTransition    = false;
uint32_t transitionStart = 0;
uint32_t transitionMs    = 600;   // default 600 ms smooth fade

// ── System State ──────────────────────────────────────────
int    currentPattern = 0;
bool   autoMode       = true;
String displayMode    = "pattern";
uint8_t textFrame[16][3];  // indexed by LED number 0-15
bool   newTextFrame   = false;


// ── Timing ────────────────────────────────────────────────
unsigned long lastStatusPub = 0;
unsigned long lastPatTick   = 0;
unsigned long lastStatLed   = 0;
unsigned long patStart      = 0;
unsigned long lastBtn       = 0;

// ── Objects ───────────────────────────────────────────────
WiFiClient   wifiClient;
PubSubClient mqtt(wifiClient);
Preferences  prefs;

// ── Status LED states ─────────────────────────────────────
enum StatState { BOOT, WIFI_CONNECTING, PAT_RUNNING, WIFI_LOST, TEXT_MODE };
StatState statState = BOOT;

// ─────────────────────────────────────────────────────────
// HELPERS
// ─────────────────────────────────────────────────────────
inline uint8_t cu8(float v){ return (uint8_t)constrain((int)v,0,255); }

float easeInOut(float t){ return t*t*(3.0f-2.0f*t); }

uint8_t lerp8(uint8_t a, uint8_t b, float t){
  return cu8(a + (b-a)*t);
}

Colour lerpC(Colour a, Colour b, float t){
  return {lerp8(a.r,b.r,t), lerp8(a.g,b.g,t), lerp8(a.b,b.b,t)};
}

bool tick(unsigned long &last, unsigned long ms){
  if(millis()-last>=ms){ last=millis(); return true; }
  return false;
}

void fillAll(Colour c){
  for(int i=0;i<NUM_LEDS;i++) leds[i]=c;
}

// HSV to RGB (h=0-360, s=0-1, v=0-1)
Colour hsv(float h, float s, float v){
  float c=v*s, x=c*(1-fabsf(fmod(h/60,2)-1)), m=v-c;
  float r=0,g=0,b=0;
  int i=(int)(h/60)%6;
  if(i==0){r=c;g=x;}      else if(i==1){r=x;g=c;}
  else if(i==2){g=c;b=x;} else if(i==3){g=x;b=c;}
  else if(i==4){r=x;b=c;} else{r=c;b=x;}
  return {cu8((r+m)*255), cu8((g+m)*255), cu8((b+m)*255)};
}

// ── Show LEDs with cross-fade blending ───────────────────
void showLEDs(){
  uint8_t sc = brightness;
  for(int i=0;i<NUM_LEDS;i++){
    Colour out = leds[i];
    if(inTransition){
      float elapsed = (float)(millis()-transitionStart);
      float t = easeInOut(constrain(elapsed/(float)transitionMs,0.0f,1.0f));
      out = lerpC(ledsFrom[i], leds[i], t);
      if(elapsed >= transitionMs) inTransition = false;
    }
    neopixelWrite(LED_PIN,
      (out.g*sc)/255,
      (out.r*sc)/255,
      (out.b*sc)/255);
  }
}

// Call before changing currentPattern to trigger cross-fade
void startTransition(){
  for(int i=0;i<NUM_LEDS;i++) ledsFrom[i] = leds[i];
  transitionStart = millis();
  inTransition    = true;
}

// ── Convert raw ADC to Celsius using Steinhart-Hart equation ─
float readRawTemperature(int raw){
  if(raw<10) return 25.0f;
  float v   = raw*(3.3f/4095.0f);
  float res = 10000.0f*v/(3.3f-v);
  float lr  = log(res/10000.0f);
  float tK  = 1.0f/(0.001129148f+0.000234125f*lr+0.0000000876741f*lr*lr*lr);
  return tK-273.15f;
}

// ── Read temperature — averaged 5 readings, last-known fallback ─
// Replaces hardcoded 25.0C default on startup and on ADC glitches.
float readTemperature(){
  static float lastTemp = -999.0f;
  // Average 5 ADC readings to reduce noise
  long rawSum = 0;
  for(int i=0;i<5;i++){
    rawSum += analogRead(TEMP_PIN);
    delay(2);
  }
  int raw = rawSum/5;
  if(raw<100||raw>3900){
    return (lastTemp>-999.0f)?lastTemp:25.0f;
  }
  float tC = readRawTemperature(raw);
  if(tC>=-20.0f && tC<=85.0f) lastTemp=tC;
  return (tC<-20.0f||tC>85.0f)?((lastTemp>-999.0f)?lastTemp:25.0f):tC;
}

// ─────────────────────────────────────────────────────────
// STATUS LED
// ─────────────────────────────────────────────────────────
void updateStatLed(){
  switch(statState){
    case BOOT:
      if(tick(lastStatLed,100)){
        static bool on=false; on=!on;
        digitalWrite(STAT_LED,on?LOW:HIGH);
      }
      break;
    case WIFI_CONNECTING:
      if(tick(lastStatLed,300)){
        static bool on2=false; on2=!on2;
        digitalWrite(STAT_LED,on2?LOW:HIGH);
      }
      break;
    case PAT_RUNNING:
      if(tick(lastStatLed,5000)){
        digitalWrite(STAT_LED,LOW); delay(80); digitalWrite(STAT_LED,HIGH);
      }
      break;
    case WIFI_LOST:
      if(tick(lastStatLed,3000)){
        for(int i=0;i<2;i++){
          digitalWrite(STAT_LED,LOW); delay(80);
          digitalWrite(STAT_LED,HIGH); delay(80);
        }
      }
      break;
    case TEXT_MODE:
      if(tick(lastStatLed,5000)){
        for(int i=0;i<2;i++){
          digitalWrite(STAT_LED,LOW); delay(80);
          digitalWrite(STAT_LED,HIGH); delay(120);
        }
      }
      break;
  }
}

// ─────────────────────────────────────────────────────────
// MQTT
// ─────────────────────────────────────────────────────────
void mqttCallback(char* topic, byte* payload, unsigned int length){
  String topicStr=String(topic);
  String ps="";
  for(unsigned int i=0;i<length;i++) ps+=(char)payload[i];

  StaticJsonDocument<256> doc;
  if(deserializeJson(doc,ps)) return;

  if(topicStr==String(TOPIC_COMMAND)||topicStr==String(TOPIC_ALL)){
    if(doc.containsKey("pattern")){
      int np=doc["pattern"].as<int>();
      if(np!=currentPattern){
        startTransition();
        currentPattern=np;
        patStart=millis();
      }
    }
    if(doc.containsKey("brightness")){
      brightness=doc["brightness"].as<uint8_t>();
      // ALL OFF: brightness=0 clears white mode and turns off immediately
      if(brightness==0){
        fillAll({0,0,0});
        showLEDs();
      }
    }
    if(doc.containsKey("auto_mode"))    autoMode=doc["auto_mode"].as<bool>();

    // ── Remote restart from dashboard ────────────────────
    // Dashboard sends {restart:true} to reboot this box cleanly.
    // After restart, retained MQTT command restores the pattern.
    if(doc.containsKey("restart") && doc["restart"].as<bool>()){
      Serial.println("Remote restart received — rebooting...");
      for(int i=0;i<3;i++){
        digitalWrite(STAT_LED,LOW);  delay(100);
        digitalWrite(STAT_LED,HIGH); delay(100);
      }
      delay(300);
      ESP.restart();
      return;
    }
    if(doc.containsKey("transition_ms")) transitionMs=doc["transition_ms"].as<uint32_t>();
    if(doc.containsKey("mode")){
      String nm=doc["mode"].as<String>();
      if(nm!=displayMode){ startTransition(); displayMode=nm; }
    }
    // Pattern commands handled above
    digitalWrite(STAT_LED,LOW); delay(40); digitalWrite(STAT_LED,HIGH);
  }


    if(topicStr==String(TOPIC_TEXT)){
    JsonArray arr=doc["pixels"].as<JsonArray>();
    if(!arr.isNull()&&(int)arr.size()==NUM_LEDS){
      for(int i=0;i<NUM_LEDS;i++){
        textFrame[i][0]=arr[i][0].as<uint8_t>();
        textFrame[i][1]=arr[i][1].as<uint8_t>();
        textFrame[i][2]=arr[i][2].as<uint8_t>();
      }
      newTextFrame=true;
    }
    statState=TEXT_MODE;
  }
}

void connectMQTT(){
  Serial.println("Connecting to MQTT: " + String(MQTT_BROKER));

  StaticJsonDocument<128> lwt;
  lwt["id"]=WINDOW_ID; lwt["online"]=false;
  char lwtBuf[64]; serializeJson(lwt,lwtBuf);
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setKeepAlive(15);

  // Try once — non-blocking. Main loop retries if needed.
  if(mqtt.connect(CLIENT_ID,NULL,NULL,TOPIC_LWT,1,true,lwtBuf)){
    mqtt.subscribe(TOPIC_COMMAND,1);
    mqtt.subscribe(TOPIC_ALL,1);
    mqtt.subscribe(TOPIC_TEXT,0);
    publishStatus();
    Serial.println("MQTT connected");
  } else {
    Serial.print("MQTT rc="); Serial.println(mqtt.state());
  }
}

void publishStatus(){
  StaticJsonDocument<256> doc;
  doc["id"]=WINDOW_ID; doc["ip"]=WiFi.localIP().toString();
  doc["online"]=true; doc["pattern"]=currentPattern;
  doc["brightness"]=brightness; doc["temp"]=readTemperature();
  doc["rssi"]=WiFi.RSSI();
  char buf[256]; serializeJson(doc,buf);
  mqtt.publish(TOPIC_STATUS,buf,true);
}

void connectWiFi(){
  // ── Connect to WiFi network ──────────────────────────────
  // WiFi.setAutoReconnect(true) enables automatic background reconnection
  // if the signal drops briefly during operation (e.g. router reboot).
  // Timeout reduced from 20s to 10s for faster retry cycle.
  statState = WIFI_CONNECTING;
  Serial.println("Connecting to: " + String(WIFI_SSID));
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);   // auto-reconnect on signal drop
  WiFi.persistent(false);        // prevent unnecessary flash writes
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long t = millis();
  while(WiFi.status() != WL_CONNECTED){
    if(millis() - t > 10000){   // 10s timeout (was 20s)
      Serial.println("\nWiFi timeout — retrying...");
      WiFi.disconnect();
      delay(500);
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      t = millis();
    }
    delay(300);
    Serial.print(".");
    updateStatLed();
  }
  Serial.println("\nConnected! IP: " + WiFi.localIP().toString());
  Serial.println("Signal: " + String(WiFi.RSSI()) + " dBm");
}
// ═════════════════════════════════════════════════════════
//  21 LIGHTING PATTERNS (0-20)
//  All non-blocking — write to leds[] then call showLEDs()
// ═════════════════════════════════════════════════════════

// 0 ── Solid White — pure cool white (used by ALL WHITE button) ─
void pat00_SolidWhite(){
  fillAll({255, 200, 130});  // warm daylight white
  showLEDs();
}


// 1 ── Ocean Waves — deep blue rolling shimmer ────────────
void pat01_OceanWaves(){
  static float phase=0;
  if(!tick(lastPatTick,40)) return;
  phase+=0.05f;
  for(int i=0;i<NUM_LEDS;i++){
    float w=0.5f*sinf(phase+i*0.6f)+0.5f*sinf(phase*0.7f+i*1.1f);
    w=(w+1.0f)*0.5f;
    leds[i]={cu8(5+20*w),cu8(40+80*w),cu8(130+110*w)};
  }
  showLEDs();
}

// 2 ── Aurora Borealis — green-purple curtains ────────────
void pat02_Aurora(){
  static float phase=0;
  if(!tick(lastPatTick,45)) return;
  phase+=0.012f;
  for(int i=0;i<NUM_LEDS;i++){
    float g=0.6f*sinf(phase+i*0.55f)+0.4f*sinf(phase*1.4f+i*0.9f);
    float p=0.5f*sinf(phase*0.8f+i*0.7f+1.5f);
    g=(g+1.0f)*0.5f; p=(p+1.0f)*0.5f*0.5f;
    leds[i]={cu8(30+60*p),cu8(80+160*g),cu8(60+80*p)};
  }
  showLEDs();
}

// 3 ── Fireplace — heat simulation rising from bottom ─────
void pat03_Fireplace(){
  static uint8_t heat[16]={0};
  static unsigned long lastFire=0;
  if(millis()-lastFire>40){
    lastFire=millis();
    for(int i=0;i<NUM_LEDS;i++)
      heat[i]=heat[i]>(uint8_t)random(10,28)?heat[i]-random(10,28):0;
    for(int i=NUM_LEDS-1;i>=2;i--)
      heat[i]=(heat[i-1]+heat[i-2]+heat[i-2])/3;
    if(random(3)==0) heat[0]=random(160,255);
    if(random(5)==0) heat[1]=random(120,200);
  }
  if(!tick(lastPatTick,20)) return;
  for(int i=0;i<NUM_LEDS;i++){
    uint8_t h=heat[i];
    // Dark amber palette: black -> dark red -> amber -> dark orange
    if(h<85)       leds[i]={cu8(h*2),0,0};              // dark red
    else if(h<170) leds[i]={cu8(100+(h-85)),cu8((h-85)*2),0}; // amber
    else           leds[i]={200,cu8(80+(h-170)/2),0};   // dark orange glow
  }
  showLEDs();
}

// 4 ── Starlight — deep space twinkling ───────────────────
void pat04_Starlight(){
  static uint8_t star[16]={0}, tgt[16]={0};
  static unsigned long lastStar=0;
  if(millis()-lastStar>120){
    lastStar=millis();
    for(int i=0;i<NUM_LEDS;i++){
      if(random(5)==0) tgt[i]=random(20,255);
      else if(random(3)==0) tgt[i]=random(0,20);
    }
  }
  if(!tick(lastPatTick,25)) return;
  for(int i=0;i<NUM_LEDS;i++){
    if(star[i]<tgt[i]) star[i]=min((int)tgt[i],(int)star[i]+8);
    else star[i]=max((int)tgt[i],(int)star[i]-6);
    uint8_t v=star[i];
    uint8_t type=i%3;
    if(type==0)      leds[i]={v,v,cu8(v*0.85f)};           // cool white
    else if(type==1) leds[i]={v,cu8(v*0.9f),cu8(v*0.4f)};  // golden
    else             leds[i]={cu8(v*0.7f),cu8(v*0.8f),v};   // blue-white
  }
  showLEDs();
}

// 5 ── Comet — bright streak with fading tail ─────────────
void pat05_Comet(){
  static float pos=0;
  if(!tick(lastPatTick,35)) return;
  pos+=0.8f; if(pos>=NUM_LEDS+8) pos=0;
  for(int i=0;i<NUM_LEDS;i++){
    leds[i].r=cu8(leds[i].r*0.75f);
    leds[i].g=cu8(leds[i].g*0.75f);
    leds[i].b=cu8(leds[i].b*0.75f);
  }
  int head=(int)pos;
  for(int t=0;t<5;t++){
    int idx=head-t;
    if(idx>=0&&idx<NUM_LEDS){
      float f=1.0f-t*0.2f;
      leds[idx]={cu8(255*f),cu8(200*f),cu8(80*f)};
    }
  }
  showLEDs();
}

// 6 ── Mood Lamp — slow smooth random colour transitions ──
void pat06_MoodLamp(){
  static Colour moodFrom={255,100,50}, moodTo={50,100,255};
  static float moodPhase=0;
  if(!tick(lastPatTick,30)) return;
  moodPhase+=0.005f;
  if(moodPhase>=1.0f){
    moodPhase=0;
    moodFrom=moodTo;
    float h=random(360);
    moodTo=hsv(h,0.9f,1.0f);
  }
  float t=easeInOut(moodPhase);
  Colour c=lerpC(moodFrom,moodTo,t);
  fillAll(c);
  showLEDs();
}

// 7 ── Curtain — wipe opens from centre, then closes ──────
void pat07_Curtain(){
  static int stage=0;     // 0=opening, 1=hold, 2=closing
  static int pos=0;
  static unsigned long stageTimer=0;
  if(!tick(lastPatTick,50)) return;
  int centre=NUM_LEDS/2;
  if(stage==0){
    // Opening: light spreads from centre outward
    pos++; if(pos>=centre){ stage=1; stageTimer=millis(); }
    fillAll({0,0,0});
    for(int i=0;i<pos;i++){
      if(centre+i<NUM_LEDS) leds[centre+i]={200,160,80};
      if(centre-1-i>=0)     leds[centre-1-i]={200,160,80};
    }
  } else if(stage==1){
    // Hold open briefly
    fillAll({200,160,80});
    if(millis()-stageTimer>800){ stage=2; pos=centre; }
  } else {
    // Closing: light collapses toward centre
    pos--; if(pos<0){ stage=0; pos=0; }
    fillAll({0,0,0});
    for(int i=0;i<pos;i++){
      if(centre+i<NUM_LEDS) leds[centre+i]={200,160,80};
      if(centre-1-i>=0)     leds[centre-1-i]={200,160,80};
    }
  }
  showLEDs();
}

// 8 ── Pulse Ring — expanding brightness wave ──────────────
void pat08_PulseRing(){
  static float phase=0;
  if(!tick(lastPatTick,25)) return;
  phase+=0.08f; if(phase>6.2832f) phase-=6.2832f;
  for(int i=0;i<NUM_LEDS;i++){
    // Travelling wave from index 0 to NUM_LEDS
    float dist=(float)i/(float)NUM_LEDS;
    float wave=sinf(phase-dist*6.2832f*1.5f);
    wave=(wave+1.0f)*0.5f;
    // Pink-magenta colour
    leds[i]={cu8(200+50*wave),cu8(20+40*wave),cu8(150+80*wave)};
  }
  showLEDs();
}

// 9 ── Waterfall — blue-white drops falling downward ──────
void pat09_Waterfall(){
  static float drops[4]={0,3,6,9};
  static float speeds[4]={0.3f,0.5f,0.4f,0.35f};
  if(!tick(lastPatTick,40)) return;
  // Decay all
  for(int i=0;i<NUM_LEDS;i++){
    leds[i].b=cu8(leds[i].b*0.7f);
    leds[i].g=cu8(leds[i].g*0.7f);
    leds[i].r=cu8(leds[i].r*0.6f);
  }
  for(int d=0;d<4;d++){
    drops[d]+=speeds[d];
    if(drops[d]>=NUM_LEDS){ drops[d]=0; speeds[d]=0.2f+random(40)/100.0f; }
    int idx=(int)drops[d];
    if(idx<NUM_LEDS)    leds[idx]   ={200,230,255};  // bright head
    if(idx-1>=0)        leds[idx-1] ={50,120,220};
    if(idx-2>=0)        leds[idx-2] ={10,50,150};
  }
  showLEDs();
}

// 10 ── Candy Cane — red/white segments chasing ───────────
void pat10_CandyCane(){
  static int offset=0;
  if(!tick(lastPatTick,80)) return;
  offset=(offset+1)%(NUM_LEDS);
  for(int i=0;i<NUM_LEDS;i++){
    int pos=(i+offset)%8;  // 8-LED repeat cycle
    if(pos<4) leds[i]={220,20,30};   // red
    else      leds[i]={255,255,255}; // white
  }
  showLEDs();
}

// 11 ── Matrix Rain — green digital rain ──────────────────
void pat11_MatrixRain(){
  static uint8_t col[16]={0};
  static unsigned long lastMatrix=0;
  if(millis()-lastMatrix>50){
    lastMatrix=millis();
    for(int i=0;i<NUM_LEDS;i++){
      col[i]=col[i]>20?col[i]-20:0;
      if(col[i]==0&&random(4)==0) col[i]=255;
    }
  }
  if(!tick(lastPatTick,30)) return;
  for(int i=0;i<NUM_LEDS;i++){
    uint8_t v=col[i];
    if(v>200)      leds[i]={180,255,180};
    else if(v>100) leds[i]={0,v,0};
    else           leds[i]={0,cu8(v*0.5f),0};
  }
  showLEDs();
}

// 12 ── Sunset — 60-second golden to purple dusk ──────────
void pat12_Sunset(){
  if(!tick(lastPatTick,250)) return;
  float t=constrain((float)(millis()-patStart)/60000.0f,0,1);
  Colour c;
  if(t<0.25f)      {float p=t/0.25f;      c={255,cu8(220-60*p),cu8(140-100*p)};}
  else if(t<0.5f)  {float p=(t-0.25f)/0.25f;c={255,cu8(160-100*p),cu8(40-30*p)};}
  else if(t<0.75f) {float p=(t-0.5f)/0.25f; c={cu8(255-80*p),cu8(60-50*p),cu8(10+120*p)};}
  else             {float p=(t-0.75f)/0.25f; c={cu8(175-145*p),0,cu8(130-80*p)};}
  fillAll(c); showLEDs();
}

// 13 ── Lightning — thunderstorm with random flash ─────────
void pat13_Lightning(){
  static enum {IDLE,FLASH,PAUSE} ts=IDLE;
  static unsigned long tsTimer=0;
  static int flashCount=0;
  if(ts==IDLE){
    fillAll({10,15,40}); showLEDs();
    if(millis()-tsTimer>random(2000,6000)){
      ts=FLASH; tsTimer=millis(); flashCount=random(1,5);
    }
  } else if(ts==FLASH){
    if(millis()-tsTimer<60){ fillAll({255,255,255}); showLEDs(); }
    else{
      fillAll({10,15,40}); showLEDs(); tsTimer=millis();
      if(--flashCount<=0) ts=PAUSE;
    }
  } else {
    if(millis()-tsTimer>random(200,600)){ ts=IDLE; tsTimer=millis(); }
  }
}

// 14 ── Neon Breathing — cyan and magenta anti-phase pulse ─
void pat14_Scanner(){
  static float phase=0;
  if(!tick(lastPatTick,20)) return;
  phase+=0.03f; if(phase>6.2832f) phase-=6.2832f;
  float v =(sinf(phase)+1.0f)*0.5f;
  float v2=(sinf(phase+3.14159f)+1.0f)*0.5f;
  int half=NUM_LEDS/2;
  for(int i=0;i<half;i++)
    leds[i]={cu8(v2*30), cu8(v*200), cu8(v*255)};   // cyan
  for(int i=half;i<NUM_LEDS;i++)
    leds[i]={cu8(v*255), cu8(v2*40), cu8(v*200)};   // magenta
  showLEDs();
}

// 15 ── Christmas — alternating red/green chase ────────────
void pat15_Christmas(){
  static int offset=0;
  if(!tick(lastPatTick,120)) return;
  offset=(offset+1)%6;
  for(int i=0;i<NUM_LEDS;i++){
    int pos=(i+offset)%6;
    if(pos<3) leds[i]={200,10,10};   // red
    else      leds[i]={10,180,10};   // green
  }
  showLEDs();
}

// 16 ── Police — blue/red alternating flash ────────────────
void pat16_Police(){
  static int phase=0;
  static unsigned long lastPolice=0;
  if(millis()-lastPolice<80) return;
  lastPolice=millis();
  phase=(phase+1)%8;
  int half=NUM_LEDS/2;
  if(phase<4){
    // White left, blue right
    for(int i=0;i<half;i++)        leds[i]={255,255,255};  // white
    for(int i=half;i<NUM_LEDS;i++) leds[i]={0,0,0};
  } else if(phase<6){
    for(int i=0;i<half;i++)        leds[i]={0,0,0};
    for(int i=half;i<NUM_LEDS;i++) leds[i]={0,0,255};      // blue
  } else {
    fillAll({0,0,0});
  }
  showLEDs();
}

// 17 ── RGB Cycle — whole strip same hue slowly rotating ──
void pat17_RGBCycle(){
  static float hue=0;
  if(!tick(lastPatTick,20)) return;
  hue+=0.5f; if(hue>=360) hue-=360;
  Colour c=hsv(hue,1.0f,1.0f);
  fillAll(c);
  showLEDs();
}

// 18 ── Bounce — coloured ball bouncing left-right ─────────
void pat18_Bounce(){
  static float pos=0;
  static float vel=0.6f;
  static float hue=0;
  if(!tick(lastPatTick,30)) return;
  pos+=vel;
  if(pos>=NUM_LEDS-1){ pos=NUM_LEDS-1; vel=-fabsf(vel); hue=fmod(hue+40,360); }
  if(pos<=0)          { pos=0;          vel= fabsf(vel); hue=fmod(hue+40,360); }
  // Decay trail
  for(int i=0;i<NUM_LEDS;i++){
    leds[i].r=cu8(leds[i].r*0.6f);
    leds[i].g=cu8(leds[i].g*0.6f);
    leds[i].b=cu8(leds[i].b*0.6f);
  }
  // Draw ball
  Colour ball=hsv(hue,1.0f,1.0f);
  int idx=(int)pos;
  if(idx<NUM_LEDS)    leds[idx]   =ball;
  if(idx>0)           leds[idx-1] ={cu8(ball.r*0.4f),cu8(ball.g*0.4f),cu8(ball.b*0.4f)};
  if(idx<NUM_LEDS-1)  leds[idx+1] ={cu8(ball.r*0.4f),cu8(ball.g*0.4f),cu8(ball.b*0.4f)};
  showLEDs();
}

// 19 ── Spectrum — full rainbow shifting slowly ────────────
void pat19_Spectrum(){
  static float offset=0;
  if(!tick(lastPatTick,40)) return;
  offset+=0.3f; if(offset>=360) offset-=360;
  for(int i=0;i<NUM_LEDS;i++){
    float h=fmod(offset+i*(360.0f/NUM_LEDS),360);
    leds[i]=hsv(h,0.9f,1.0f);
  }
  showLEDs();
}

// 20 ── Finland — Finnish flag blue/white breathing ────────
void pat20_Finland(){
  static float phase=0;
  if(!tick(lastPatTick,40)) return;
  phase+=0.025f;
  for(int i=0;i<NUM_LEDS;i++){
    float mix=(sinf(phase+i*0.8f)+1.0f)*0.5f;
    // Finnish flag blue #003580 blending with white
    leds[i]={cu8(255*(1.0f-mix*0.8f)),
              cu8(53+202*(1.0f-mix)),
              cu8(128+127*(1.0f-mix))};
  }
  showLEDs();
}

// ── Pattern dispatcher ────────────────────────────────────
#define NUM_PATTERNS 21

void runPattern(){
  if(displayMode=="text"){
    if(newTextFrame){
      for(int i=0;i<NUM_LEDS;i++)
        leds[i]={textFrame[i][0],textFrame[i][1],textFrame[i][2]};
      showLEDs(); newTextFrame=false;
    }
    return;
  }
  switch(currentPattern){
    case  0: pat00_SolidWhite();  break;
    case  1: pat01_OceanWaves();  break;
    case  2: pat02_Aurora();      break;
    case  3: pat03_Fireplace();   break;
    case  4: pat04_Starlight();   break;
    case  5: pat05_Comet();       break;
    case  6: pat06_MoodLamp();    break;
    case  7: pat07_Curtain();     break;
    case  8: pat08_PulseRing();   break;
    case  9: pat09_Waterfall();   break;
    case 10: pat10_CandyCane();   break;
    case 11: pat11_MatrixRain();  break;
    case 12: pat12_Sunset();      break;
    case 13: pat13_Lightning();   break;
    case 14: pat14_Scanner();     break;
    case 15: pat15_Christmas();   break;
    case 16: pat16_Police();      break;
    case 17: pat17_RGBCycle();    break;
    case 18: pat18_Bounce();      break;
    case 19: pat19_Spectrum();    break;
    case 20: pat20_Finland();     break;
  }
}

// ── Push Button ───────────────────────────────────────────
void checkButton(){
  // Non-blocking button state machine
  // Short press (<1s) = next pattern
  // Long press (3s)   = clear saved WiFi, restart ESP32

  static unsigned long pressStart = 0;
  static bool wasPressed = false;
  static bool longFired  = false;

  bool pressed = (digitalRead(BTN_PIN) == LOW);

  // ── Pressed this frame ──────────────────────────────
  if(pressed && !wasPressed){
    pressStart = millis();
    longFired  = false;
    wasPressed = true;
  }

  // ── Still held down ─────────────────────────────────
  if(pressed && wasPressed && !longFired){
    unsigned long held = millis() - pressStart;

    // Visual feedback: blink faster as 3s approaches
    if(held > 500 && held < 3000){
      bool ledOn = ((millis() / 150) % 2 == 0);
      digitalWrite(STAT_LED, ledOn ? LOW : HIGH);
    }

    // 3 seconds reached — RESET
    if(held >= 3000){
      longFired = true;
      Serial.println("=== LONG PRESS: WiFi Reset ===");

      // 5 fast flashes to confirm
      for(int i = 0; i < 5; i++){
        digitalWrite(STAT_LED, LOW);  delay(80);
        digitalWrite(STAT_LED, HIGH); delay(80);
      }

      // Clear ALL saved credentials from NVS
      prefs.begin("wifi", false);
      prefs.clear();   // wipe entire wifi namespace
      prefs.end();
      Serial.println("NVS cleared. Restarting...");
      delay(200);

      // Restart ESP32 — on boot it will use compile-time defaults
      ESP.restart();
    }
  }

  // ── Released ────────────────────────────────────────
  if(!pressed && wasPressed){
    unsigned long held = millis() - pressStart;
    wasPressed = false;
    digitalWrite(STAT_LED, HIGH); // restore LED off

    // Short press = next pattern
    if(!longFired && held > 50 && held < 1000){
      if(millis() - lastBtn > 300){
        lastBtn = millis();
        startTransition();
        currentPattern = (currentPattern + 1) % NUM_PATTERNS;
        patStart = millis();
        Serial.println("Pattern: " + String(currentPattern));
      }
    }
  }
}// ═════════════════════════════════════════════════════════
// SETUP
// ═════════════════════════════════════════════════════════
void setup(){
  Serial.begin(115200);
  delay(500);
  Serial.println("Smart Window Box "+String(WINDOW_ID)+" v6.0 — 21 patterns");

  snprintf(TOPIC_COMMAND,sizeof(TOPIC_COMMAND),"hamk/window/%d/command",WINDOW_ID);
  snprintf(TOPIC_STATUS, sizeof(TOPIC_STATUS), "hamk/window/%d/status", WINDOW_ID);
  snprintf(TOPIC_TEXT,   sizeof(TOPIC_TEXT),   "hamk/window/%d/text",   WINDOW_ID);
  snprintf(TOPIC_LWT,    sizeof(TOPIC_LWT),    "hamk/window/%d/lwt",    WINDOW_ID);
  snprintf(TOPIC_ALL,    sizeof(TOPIC_ALL),    "hamk/window/all/command");
  snprintf(CLIENT_ID,    sizeof(CLIENT_ID),    "esp32-window-%d",       WINDOW_ID);

  pinMode(STAT_LED,OUTPUT); digitalWrite(STAT_LED,HIGH);
  pinMode(BTN_PIN,INPUT_PULLUP);
  pinMode(LED_PIN,OUTPUT);

  statState=BOOT;
  connectWiFi();
  connectMQTT();
  // ── Temperature sensor warm-up ───────────────────────────
  // Takes 10 readings over 2 seconds to stabilise ADC before
  // first status publish. Replaces hardcoded 25.0C default.
  Serial.print("Warming up temperature sensor");
  for(int i=0;i<10;i++){
    readTemperature();
    delay(200);
    Serial.print(".");
  }
  float initTemp = readTemperature();
  Serial.println(" Done: " + String(initTemp,1) + " C");

  // ── ArduinoOTA initialisation ─────────────────────────────
  // Allows wireless firmware updates from Arduino IDE after
  // first USB upload. Boxes appear as esp32-window-{id} in
  // Tools > Port > Network Ports. Password required to upload.
  ArduinoOTA.setHostname(CLIENT_ID);
  ArduinoOTA.setPassword(OTA_PASSWORD);

  ArduinoOTA.onStart([](){
    mqtt.disconnect();
    Serial.println("OTA start");
    fillAll({0,0,50}); showLEDs();   // blue = downloading
  });
  ArduinoOTA.onEnd([](){
    Serial.println("OTA complete");
    fillAll({0,50,0}); showLEDs();   // green = success
    delay(500);
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total){
    static bool led=false; led=!led;
    digitalWrite(STAT_LED,led?LOW:HIGH);
    Serial.printf("OTA: %u%%\r",(progress*100)/total);
  });
  ArduinoOTA.onError([](ota_error_t error){
    Serial.printf("OTA error[%u]\n",error);
    fillAll({50,0,0}); showLEDs();   // red = error
  });
  ArduinoOTA.begin();
  Serial.println("OTA ready — hostname: " + String(CLIENT_ID));

  statState=PAT_RUNNING;
  patStart=millis();
  Serial.println("Ready — subscribing to "+String(TOPIC_COMMAND)+" and "+String(TOPIC_ALL));
}

// ═════════════════════════════════════════════════════════
// MAIN LOOP
// ═════════════════════════════════════════════════════════
void loop(){
  // ── ArduinoOTA handler ───────────────────────────────────
  // Must be called every loop to listen for OTA upload requests.
  // When OTA starts, this function blocks until transfer is done.
  ArduinoOTA.handle();

  // ── MQTT reconnect — non-blocking, retry every 5 seconds ──
  if(!mqtt.connected()){
    statState = WIFI_LOST;
    static unsigned long lastMqttRetry = 0;
    if(millis() - lastMqttRetry > 3000){  // retry every 3s (was 5s)
      lastMqttRetry = millis();
      if(WiFi.status() != WL_CONNECTED) connectWiFi();
      connectMQTT();
      if(mqtt.connected()) statState = PAT_RUNNING;
    }
  }
  mqtt.loop();

  if(tick(lastStatusPub,10000)) publishStatus();
  runPattern();
  checkButton();
  updateStatLed();
}
