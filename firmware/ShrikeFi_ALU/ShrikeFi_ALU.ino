// ShrikeFi Wi-Fi 4-bit ALU. Arduino IDE > ESP32S3 Dev Module.
// Install "hd44780" by Bill Perry. See README.md before connecting a 5 V LCD.
// Use tools/Make_header.html to turn FPGA_bitstream_MCU.bin into alu_image.h.
// Without the header the phone panel and LCD diagnostics still run.
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Select ESP32S3 Dev Module for the Vicharak ShrikeFi."
#endif

#if __has_include("alu_image.h")
#include "alu_image.h"
#define ALU_IMAGE_PRESENT 1
#else
#define ALU_IMAGE_PRESENT 0
#endif

// Change the lab password before using the board in a shared space.
constexpr char AP_NAME[] = "ShrikeFi-ALU";
constexpr char AP_PASSWORD[] = "ShrikeALU4";
static_assert(sizeof(AP_PASSWORD) >= 9 && sizeof(AP_PASSWORD) <= 64,
              "Choose an 8 to 63 character password.");
constexpr int LCD_SDA = 17, LCD_SCL = 18; // ESP GPIO numbers, not F_GPIO
constexpr int FPGA_EN = 9, FPGA_PWR = 8;
constexpr int CS_PIN = 10, MOSI_PIN = 11, SCK_PIN = 12, MISO_PIN = 13;
constexpr uint32_t CONFIG_HZ = 1600000, ALU_HZ = 100000;
constexpr uint8_t C_FLAG=16, BR_FLAG=8, Z_FLAG=4, N_FLAG=2, V_FLAG=1;
WebServer server(80);
hd44780_I2Cexp lcd; // Detect the backpack address and supported pin mapping.
bool lcdOK = false, fpgaOK = false, imageSent = false;
const IPAddress panelIP(192,168,4,1);

// Pad both lines so a shorter message completely overwrites the old one.
void displayLines(const char *upper, const char *lower) {
  Serial.printf("[LCD] %-16.16s | %-16.16s\n", upper, lower);
  if (!lcdOK) return;
  for (int row=0; row<2; ++row) {
    char line[17];
    snprintf(line, sizeof(line), "%-16.16s", row ? lower : upper);
    lcd.setCursor(0,row);
    lcd.print(line);
  }
}

// Use the same SPI peripheral, mode and pin assignments for configuration
// and for the application. The FPGA configuration is volatile.
bool configureFPGA() {
  pinMode(CS_PIN,OUTPUT);
  digitalWrite(CS_PIN,HIGH);
  pinMode(FPGA_EN,OUTPUT);
  pinMode(FPGA_PWR,OUTPUT);
  digitalWrite(FPGA_EN,LOW);
  digitalWrite(FPGA_PWR,LOW);
#if ALU_IMAGE_PRESENT
  static_assert(sizeof(ALU_IMAGE) > 0 && sizeof(ALU_IMAGE) % 4 == 0,
                "Regenerate alu_image.h from the MCU binary.");
  if (!SPI.begin(SCK_PIN,MISO_PIN,MOSI_PIN,-1)) return false;
  digitalWrite(CS_PIN,LOW);
  delay(100);
  digitalWrite(FPGA_EN,HIGH);
  digitalWrite(FPGA_PWR,HIGH);
  delay(600);
  digitalWrite(CS_PIN,HIGH);
  delay(2);
  SPI.beginTransaction(SPISettings(CONFIG_HZ,MSBFIRST,SPI_MODE0));
  digitalWrite(CS_PIN,LOW);
  SPI.writeBytes(ALU_IMAGE,sizeof(ALU_IMAGE));
  digitalWrite(CS_PIN,HIGH);
  SPI.endTransaction();
  delay(100);
  Serial.printf("Sent %u configuration bytes. Checking FPGA replies.\n",
                (unsigned)sizeof(ALU_IMAGE));
  return true;
#else
  Serial.println("Missing alu_image.h. See tools/Make_header.html.");
  return false;
#endif
}

// Validate echoes and complementary bytes before displaying any reply.
// The ESP32 never calculates a substitute result.
bool unpackReply(const uint8_t *rx, uint8_t op, uint8_t ab, uint8_t &y, uint8_t &flags) {
  if (rx[2] != (0x58 | op) || rx[3] != ab) return false;
  if (((rx[4] >> 4) ^ (rx[4] & 15)) != 15) return false;
  if ((rx[5] & 0xE0) != 0xC0 || (rx[5] ^ rx[6]) != 0xFF) return false;
  y = rx[4] & 15;
  flags = rx[5] & 31;
  return true;
}

bool readALU(uint8_t op, uint8_t a, uint8_t b, uint8_t &y, uint8_t &flags) {
  if (!imageSent || op>7 || a>15 || b>15) return false;
  const uint8_t ab = (a << 4) | b;
  // Aligned storage is eight bytes. Only the seven protocol bytes go out.
  alignas(4) const uint8_t tx[8] = {uint8_t(0xA0|op),ab,0,0,0,0,0,0};
  alignas(4) uint8_t rx[8] = {};
  SPI.beginTransaction(SPISettings(ALU_HZ,MSBFIRST,SPI_MODE0));
  digitalWrite(CS_PIN,LOW);
  delayMicroseconds(5);
  SPI.transferBytes(tx,rx,7);
  delayMicroseconds(5);
  digitalWrite(CS_PIN,HIGH);
  SPI.endTransaction();
  delayMicroseconds(5);
  return unpackReply(rx,op,ab,y,flags);
}

// Known test vectors prevent an unconfigured chip from passing as ready.
bool selfTest() {
  uint8_t y=0,f=0;
  return readALU(0,15,1,y,f) && y==0  && f==(C_FLAG|Z_FLAG) &&
         readALU(1, 3,5,y,f) && y==14 && f==(BR_FLAG|N_FLAG) &&
         readALU(0, 7,1,y,f) && y==8  && f==(N_FLAG|V_FLAG);
}

void formatResult(uint8_t op, uint8_t a, uint8_t b, uint8_t y, uint8_t flags,
                  char *upper, char *lower) {
  static const char *binaryOps[] = {"+","-","&","|","^"};
  char expression[10];
  if (op<5) snprintf(expression,sizeof(expression),"%u%s%u",
                     (unsigned)a,binaryOps[op],(unsigned)b);
  else if (op==5) snprintf(expression,sizeof(expression),"NOT %u",(unsigned)a);
  else snprintf(expression,sizeof(expression),"%u%s1",(unsigned)a,op==6?"<<":">>");
  char bits[5] = {};
  for (int i=0; i<4; ++i) bits[i] = ((y >> (3-i)) & 1) ? '1' : '0';
  snprintf(upper,17,"%s=%s (%u)", expression,bits,(unsigned)y);
  snprintf(lower,17,"C%d Br%d Z%d N%d V%d", !!(flags&C_FLAG), !!(flags&BR_FLAG),
           !!(flags&Z_FLAG), !!(flags&N_FLAG), !!(flags&V_FLAG));
}

// Reject missing fields, signs, whitespace, fractions and trailing text.
// Arduino String::toInt alone would silently accept some malformed values.
bool decimalField(const String &raw, uint8_t maximum, uint8_t &out) {
  if (raw.length()==0 || raw.length()>2) return false;
  int value=0;
  for (size_t i=0; i<raw.length(); ++i) {
    if (raw[i]<'0' || raw[i]>'9') return false;
    value = value*10 + (raw[i]-'0');
  }
  if (value>maximum) return false;
  out=(uint8_t)value;
  return true;
}

void respond(int code, const char *text) {
  server.sendHeader("Cache-Control","no-store");
  server.send(code,"text/plain; charset=utf-8",text);
}

void showFPGAFault() {
  if (!ALU_IMAGE_PRESENT) displayLines("FPGA BIN MISSING","Add alu_image.h");
  else displayLines("FPGA COMM ERROR","Check SPI & BIN");
}

void handleRun() {
  uint8_t op=0,a=0,b=0,y=0,f=0;
  if (server.arg("op").length()!=1 || !decimalField(server.arg("op"),7,op)) {
    displayLines("INVALID OP","Choose operation");
    respond(400,"Choose one of the eight operations.");
    return;
  }
  if (server.args()!=3 || !server.hasArg("b") || !decimalField(server.arg("a"),15,a)
      || (op<5 && !decimalField(server.arg("b"),15,b))) {
    displayLines("INPUT ERROR", op<5 ? "A,B must be 0-15" : "A must be 0-15");
    respond(400,op<5 ? "Enter whole numbers from 0 to 15 for A and B."
                     : "Enter a whole number from 0 to 15 for A.");
    return;
  }
  // B stays at zero for NOT and the two single-bit shifts.
  if (!fpgaOK) fpgaOK=selfTest();
  if (!fpgaOK || !readALU(op,a,b,y,f)) {
    fpgaOK=false;
    showFPGAFault();
    respond(503,ALU_IMAGE_PRESENT ? "FPGA check failed. Check the pin map and bitstream."
                                  : "Add alu_image.h to the sketch and upload again.");
    return;
  }
  char upper[17], lower[17];
  formatResult(op,a,b,y,f,upper,lower);
  displayLines(upper,lower);
  if (lcdOK) respond(200,"Done. Read the result and flags on the LCD.");
  else respond(503,"FPGA replied. LCD not detected at startup. Check the serial monitor.");
}

void handleStatus() {
  if (!ALU_IMAGE_PRESENT) respond(503,"FPGA image missing");
  else if (!fpgaOK) respond(503,"FPGA check failed");
  else if (!lcdOK) respond(503,"LCD not detected");
  else respond(200,"FPGA ready");
}

// Served entirely from the board. No internet, app or external assets needed.
static const char PAGE[] PROGMEM = R"ALUPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ShrikeFi · 4-bit ALU</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f3f6fa;color:#102644;font:16px system-ui,sans-serif}
main{max-width:480px;margin:auto;padding:22px 18px 28px}header,.row,.step{display:flex;align-items:center;justify-content:space-between}
.brand{display:flex;align-items:center;gap:9px;font-size:19px;font-weight:790;letter-spacing:-.6px}
#state{font-size:12px;font-weight:650;color:#486080;padding:6px 10px;border-radius:20px;background:#e3eaf4}
#state[data-ok="true"]{color:#086344;background:#dcf6eb}#state[data-ok="false"]{color:#963411;background:#ffeadf}
h1{font-size:34px;letter-spacing:-1.3px;line-height:1.13;margin:27px 0 20px}
h2,label{font-size:15px;font-weight:700;margin:0}small{color:#516987;font-size:13px}
.inputs,.ops{display:grid;grid-template-columns:1fr 1fr;gap:10px} .inputs{margin:11px 0 22px}
article{min-width:0;border-radius:16px;border:1px solid #d9e1ef;padding:13px 10px 14px;background:white;text-align:center}
label{color:#304c76;font-size:14px} .step{margin:6px 0 10px}button,input{font:inherit;color:inherit}
button{touch-action:manipulation;cursor:pointer}button:focus-visible,input:focus-visible{outline:3px solid #db8a20;outline-offset:2px}
.step button{background:#edf3fe;color:#264a82;border-radius:10px;border:0;min-width:32px;min-height:39px;font-size:21px}
input{width:100%;min-width:0;line-height:1.3;text-align:center;font-weight:720;font-size:clamp(25px,8vw,34px);background:none;border:0;padding:2px 0}
output{display:block;font:600 15px monospace;letter-spacing:4px;color:#1556bb;padding-left:4px}
article.off{opacity:.55}article.off output{letter-spacing:0}button:disabled{cursor:default}
.ops{margin:11px 0 20px;gap:8px}
.ops button{display:flex;justify-content:space-between;align-items:center;text-align:left;font-size:14px;font-weight:700;background:white;
 border:1px solid #d5deec;border-radius:12px;padding:13px 14px;min-height:49px}
.ops span{font:13px monospace;color:#58718e}
.ops [aria-pressed="true"]{background:#e9f0ff;border-color:#1e61d6;box-shadow:inset 0 0 0 1px #1e61d6;color:#164ab0}
.ops [aria-pressed="true"] span{color:#164ab0}
#run{width:100%;background:#164ec4;color:white;border:none;border-radius:14px;font-weight:720;padding:16px}
#run:active{background:#10368a}#run:disabled{opacity:.65}#msg{text-align:center;font-size:14px;line-height:1.45;color:#516987;margin:12px 0}
#msg.error{color:#a33110;font-weight:600} @media(max-width:350px){main{padding:16px 10px}.ops button{padding:10px}.step button{min-width:27px}}
</style></head><body><main>
<header><div class="brand"><svg aria-hidden="true" width="30" height="30" viewBox="0 0 30 30" fill="none" stroke="#174db5" stroke-width="2.2" stroke-linecap="round"><rect x="5" y="5" width="20" height="20" rx="5"/><path d="M10 2v3m5-3v3m5-3v3M10 25v3m5-3v3m5-3v3M2 10h3m-3 5h3m-3 5h3m20-10h3m-3 5h3m-3 5h3"/><rect x="11" y="11" width="8" height="8" rx="1" fill="#174db5"/></svg>ShrikeFi</div>
<div id="state" role="status">Checking…</div></header>
<h1>4-bit ALU</h1>
<div class="row"><h2>Inputs</h2><small>Decimal · 0–15</small></div>
<div class="inputs">
<article id="carda"><label for="a">Input A</label><div class="step"><button aria-label="Decrease A" data-d="-1">−</button><input id="a" inputmode="numeric" value="15" autocomplete="off"><button aria-label="Increase A" data-d="1">+</button></div><output for="a">1111</output></article>
<article id="cardb"><label for="b">Input B</label><div class="step"><button aria-label="Decrease B" data-d="-1">−</button><input id="b" inputmode="numeric" value="1" autocomplete="off"><button aria-label="Increase B" data-d="1">+</button></div><output for="b">0001</output></article>
</div>
<div class="row"><h2>Operation</h2><small id="opcode">Opcode 000</small></div>
<div class="ops" role="group" aria-label="Operation"></div>
<button id="run">Send to FPGA &nbsp; →</button>
<p id="msg" role="status">Read the result and flags on the LCD.</p>
<script>
const $=s=>document.querySelector(s), ops=['ADD','SUB','AND','OR','XOR','NOT A','SHL A','SHR A'];
const sym=['A + B','A − B','A & B','A | B','A ^ B','~A','A << 1','A >> 1'];
let op=0;
function bits(el){
 const v=el.value;
 el.closest('article').querySelector('output').textContent=el.disabled?'Unused':(/^\d{1,2}$/.test(v)&&+v<=15?(+v).toString(2).padStart(4,'0'):'----');
}
function choose(i){
 op=i;
 document.querySelectorAll('.ops button').forEach((btn,j)=>btn.setAttribute('aria-pressed',String(i===j)));
 $('#opcode').textContent='Opcode '+i.toString(2).padStart(3,'0');
 $('#cardb').classList.toggle('off',i>=5);
 $('#cardb').querySelectorAll('input,button').forEach(el=>el.disabled=i>=5);
 bits($('#b'));
}
ops.forEach((name,i)=>{
 const btn=document.createElement('button'), formula=document.createElement('span');
 btn.textContent=name;formula.textContent=sym[i];btn.append(formula);
 btn.onclick=()=>choose(i);$('.ops').append(btn);
});
for(const el of document.querySelectorAll('input')){
 el.oninput=()=>bits(el);
 el.onfocus=()=>el.select();
 el.onkeydown=e=>{if(e.key==='Enter')$('#run').click()};
 for(const btn of el.parentNode.querySelectorAll('button')){
  btn.onclick=()=>{el.value=Math.min(15,Math.max(0,(parseInt(el.value,10)||0)+Number(btn.dataset.d)));bits(el)};
 }
}
async function statusCheck(){
 const st=$('#state');
 try{const r=await fetch('/status',{cache:'no-store',signal:AbortSignal.timeout(4500)});
 st.textContent=await r.text();st.dataset.ok=r.ok;}
 catch{st.textContent='Offline';st.dataset.ok=false;}
}
$('#run').onclick=async()=>{
 const msg=$('#msg'),run=$('#run');
 run.disabled=true;msg.className='';msg.textContent='Sending…';
 try{
  const body=new URLSearchParams({a:$('#a').value,b:op<5?$('#b').value:'0',op:String(op)});
  const r=await fetch('/run',{method:'POST',body,signal:AbortSignal.timeout(6000)});
  msg.textContent=await r.text();msg.className=r.ok?'':'error';
 }catch{msg.textContent='Reconnect to the ShrikeFi Wi-Fi and try again.';msg.className='error'}
 finally{run.disabled=false;statusCheck()}
};
choose(0);statusCheck();
</script></main></body></html>)ALUPAGE";

void setup() {
  Serial.begin(115200);
  delay(300);
  // hd44780_I2Cexp calls Wire.begin() internally. Select the pins FIRST.
  // The ESP32S3 default I2C pins 8 and 9 are reserved by this board.
  lcdOK = Wire.setPins(LCD_SDA,LCD_SCL) && (lcd.begin(16,2)==0);
  if (lcdOK) lcd.backlight();
  else Serial.println("LCD not detected. Check GPIO17/18, level shifter and power.");
  displayLines("ShrikeFi ALU","Starting FPGA...");
  imageSent=configureFPGA();
  fpgaOK=selfTest();
  Serial.println(fpgaOK ? "FPGA self-test passed." : "FPGA not ready.");

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAPConfig(panelIP,panelIP,IPAddress(255,255,255,0))
      || !WiFi.softAP(AP_NAME,AP_PASSWORD)) {
    displayLines("WI-FI ERROR","Reset the board");
    return;
  }
  server.on("/",HTTP_GET,[](){
    server.sendHeader("Cache-Control","no-store");
    server.send_P(200,"text/html; charset=utf-8",PAGE);
  });
  server.on("/status",HTTP_GET,handleStatus);
  server.on("/run",HTTP_POST,handleRun);
  server.onNotFound([](){respond(404,"Open http://192.168.4.1/");});
  server.begin();
  Serial.printf("Wi-Fi %s  |  http://192.168.4.1/\n",AP_NAME);
  if (fpgaOK) displayLines(AP_NAME,"192.168.4.1");
  else showFPGAFault();
}

void loop() {
  server.handleClient();
  delay(2);
}
