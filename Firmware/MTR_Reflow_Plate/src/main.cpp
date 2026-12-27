/*
Name: MTR Reflow Plate
Version: 1.3.0
Description: This program is used to control the temperature of a reflow plate.
Plateform: ESP32 DevKit V1
Author: Ciciliano Altmann (MTR)
Date: 23/07/2023
License: MIT License

NON TESTÉ SUR CARTE : depuis la version 1.3.0, ce firmware a seulement été compilé
et sa logique de sécurité testée sur ordinateur. Il ne remplace pas un fusible
thermique indépendant : un relais statique en panne reste souvent fermé, et le
firmware ne peut alors rien couper. Voir l'avertissement du README.
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <ESPmDNS.h>
#include <AutoPID.h>
#include <Adafruit_MAX31865.h>
#include <ESPAsyncWebServer.h>
#include <WebAuthentication.h>
#include <SPIFFS.h>
#include <AsyncElegantOTA.h>
#include <ESPConnect.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_task_wdt.h>
#include <rom/gpio.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_struct.h>
#include <reflow_safety.h>
#include <web_access.h>

#define FIRMWARE_VERSION "1.3.0"

#define RREF 430.0
#define RNOMINAL 100.0

#define OUTPUT_PIN 4
#define LED_PIN 2
#define LED_GREEN 12
#define LED_RED 14
#define LED_BLUE 27
#define LED_WHITE 26
#define LED_YELLOW 32

#define BUTTON_EREASE 15

#define SPI_CS 5
#define SPI_MOSI 23
#define SPI_MISO 19
#define SPI_CLK 18

#define OUTPUT_MIN 0
#define OUTPUT_MAX 255
#define KP 100
#define KI 0.5
#define KD 0

// Chien de garde : redémarrage si la boucle principale se fige (en secondes)
#define WATCHDOG_S 3

// Accès web : identifiant fixe, mot de passe choisi au premier démarrage
#define AUTH_USER "mtr"
#define AUTH_REALM "MTR Reflow Plate"

enum Mode
{
  MODE_IDLE,
  MODE_AUTO,
  MODE_MANUAL
};

// La boucle principale et le serveur web tournent dans deux tâches : tout ce
// bloc se lit et se modifie sous verrou.
SemaphoreHandle_t stateMutex = xSemaphoreCreateMutex();
struct Lock
{
  Lock() { xSemaphoreTake(stateMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(stateMutex); }
};
rs_state_t safety;
Mode mode = MODE_IDLE;
bool resetRequested = false;
float manuSetPoint = 0;
double temperature, outputVal, setPoint;

// Sn42Bi58 paste profile
struct Profile
{
  uint32_t preheatingTime = 60000;      // Durée de la zone 1 (en millisecondes)
  uint32_t recirculationTime = 100000;  // Durée de la zone 2 (en millisecondes)
  uint32_t reflowTime = 90000;          // Durée de la zone 3 (en millisecondes)
  float preheatingTemperature = 90;     // Température de la zone 1 (en degrés Celsius)
  float recirculationTemperature = 120; // Température de la zone 2 (en degrés Celsius)
  float reflowTemperature = 150;        // Température de la zone 3 (en degrés Celsius)
  float coolingTemperature = 23;        // Température de la zone 4 (en degrés Celsius)
} profile;

rs_fault_t savedFault = RS_FAULT_NONE;
rs_button_t eraseButton = {};

// un entier aléatoire en 1000 et 9999

int randNb = random(1001, 9999);
String wifiAPName = "MTR_" + String(randNb);

const uint16_t RTD_LOW = rs_rtd_threshold(RS_RTD_LOW_OHM, RREF);
const uint16_t RTD_HIGH = rs_rtd_threshold(RS_RTD_HIGH_OHM, RREF);

AutoPID myPID(&temperature, &setPoint, &outputVal, OUTPUT_MIN, OUTPUT_MAX, KP, KI, KD);
Adafruit_MAX31865 thermo = Adafruit_MAX31865(SPI_CS, SPI_MOSI, SPI_MISO, SPI_CLK);
AsyncWebServer server(80);

// Coupe le relais tout de suite : la broche est retirée du PWM, puis mise à 0.
void heaterOff()
{
  digitalWrite(OUTPUT_PIN, LOW);
  pinMatrixOutDetach(OUTPUT_PIN, false, false);
  pinMode(OUTPUT_PIN, OUTPUT);
}

// Appelé par le chien de garde avant le redémarrage. Un redémarrage logiciel de
// l'ESP32 ne remet pas les périphériques à zéro : le PWM continuerait sinon
// jusqu'à setup(). Uniquement la ROM et les registres, car on est en interruption.
extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void)
{
  GPIO.out_w1tc = 1UL << OUTPUT_PIN;
  gpio_matrix_out(OUTPUT_PIN, SIG_GPIO_OUT_IDX, false, false);
}

void stopHeating()
{
  Lock lock;
  rs_stop(&safety);
  mode = MODE_IDLE;
  heaterOff();
}

void startWatchdog()
{
  esp_task_wdt_init(WATCHDOG_S, true);
  esp_task_wdt_add(NULL);
}

void initSensor()
{
  thermo.begin(MAX31865_3WIRE); // set to 2WIRE or 4WIRE as necessary
  // Les seuils par défaut (0 et 0xFFFF) ne signalent pas une sonde ouverte ou en court-circuit.
  thermo.setThresholds(RTD_LOW, RTD_HIGH);
}

// Défaut gardé en mémoire flash : couper l'alimentation ne l'efface pas.
rs_fault_t loadBootFault()
{
  Preferences prefs;
  prefs.begin("mtr-safety", false);
  uint8_t stored = prefs.getUChar("fault", RS_FAULT_NONE);
  prefs.end();
  savedFault = (rs_fault_t)stored;
  if (stored >= RS_FAULT_COUNT)
    return RS_FAULT_WATCHDOG;
  if (stored != RS_FAULT_NONE)
    return (rs_fault_t)stored;

  switch (esp_reset_reason())
  {
  case ESP_RST_PANIC:
  case ESP_RST_INT_WDT:
  case ESP_RST_TASK_WDT:
  case ESP_RST_WDT:
    return RS_FAULT_WATCHDOG;
  default:
    return RS_FAULT_NONE;
  }
}

void saveFault(rs_fault_t fault)
{
  if (fault == savedFault)
    return;
  Preferences prefs;
  prefs.begin("mtr-safety", false);
  prefs.putUChar("fault", (uint8_t)fault);
  prefs.end();
  savedFault = fault;
  Serial.printf("Defaut : %s\n", rs_fault_code(fault));
}

void sendFile(const char *uri, const char *path, const char *type)
{
  server.on(uri, HTTP_GET, [path, type](AsyncWebServerRequest *request)
            { request->send(SPIFFS, path, type); });
}

void refuse(AsyncWebServerRequest *request, int code, const String &message)
{
  request->send(code, "text/plain; charset=utf-8", message);
}

// Empreinte « utilisateur:domaine:MD5 » de l'authentification Digest, vide tant
// qu'aucun mot de passe n'est choisi. Le mot de passe lui-même n'est pas gardé.
String authHash;

void loadPassword()
{
  Preferences prefs;
  prefs.begin("mtr-auth", false);
  authHash = prefs.getString("hash", "");
  prefs.end();
}

bool savePassword(const String &password)
{
  String hash = generateDigestHash(AUTH_USER, password.c_str(), AUTH_REALM);
  Preferences prefs;
  bool ok = hash.length() && prefs.begin("mtr-auth", false) && prefs.putString("hash", hash) == hash.length();
  prefs.end();
  if (ok)
    authHash = hash;
  return ok;
}

void erasePassword()
{
  Preferences prefs;
  prefs.begin("mtr-auth", false);
  prefs.clear();
  prefs.end();
}

// Placé avant toutes les routes, y compris celles d'AsyncElegantOTA : il prend et
// refuse les demandes interdites, avant que leur contenu soit lu.
class AccessGuard : public AsyncWebHandler
{
  static wa_result_t check(AsyncWebServerRequest *request)
  {
    String ip = request->client()->localIP().toString();
    String origin = request->hasHeader("Origin") ? request->getHeader("Origin")->value() : String();
    wa_request_t r = {};
    r.read_only = request->method() & (HTTP_GET | HTTP_HEAD | HTTP_OPTIONS);
    r.path = request->url().c_str();
    r.host = request->host().c_str();
    r.origin = request->hasHeader("Origin") ? origin.c_str() : NULL;
    r.has_header = request->hasHeader(WA_HEADER);
    r.ip = ip.c_str();
    r.password_set = authHash.length() > 0;
    r.auth_ok = r.password_set && request->authenticate(authHash.c_str());
    {
      Lock lock;
      r.heating = safety.running;
    }
    return wa_check(&r);
  }

public:
  bool canHandle(AsyncWebServerRequest *request) override
  {
    if (check(request) == WA_ALLOW)
      return false;
    request->addInterestingHeader("ANY");
    return true;
  }

  void handleRequest(AsyncWebServerRequest *request) override
  {
    switch (check(request))
    {
    case WA_NEED_AUTH:
      return request->requestAuthentication(AUTH_REALM);
    case WA_NEED_SETUP:
      return refuse(request, 403, "Choisissez d'abord un mot de passe : page /setup");
    case WA_BUSY:
      return refuse(request, 409, "Arrêtez la chauffe avant la mise à jour");
    default:
      return refuse(request, 403, "Demande refusée : ouvrez l'interface par l'adresse IP de la carte ou " WA_HOSTNAME);
    }
  }
};

void startHeating(AsyncWebServerRequest *request, Mode wanted)
{
  String error;
  {
    Lock lock;
    if (Update.isRunning())
      error = "Mise à jour en cours";
    else if (safety.running && mode != wanted)
      error = "Un autre mode chauffe déjà : arrêtez-le d'abord";
    else if (wanted == MODE_MANUAL && mode != MODE_MANUAL)
      error = "Activez d'abord le mode manuel";
    else if (rs_start(&safety, millis()))
      mode = wanted;
    else if (safety.fault != RS_FAULT_NONE)
      error = String("Chauffe verrouillée : ") + rs_fault_text(safety.fault);
    else
      error = "Aucune mesure de température récente";
  }
  if (error.length())
    refuse(request, 409, error);
  else
    request->send(204);
}

// Un paramètre absent garde sa valeur. Un paramètre illisible fait tout refuser.
bool readTemp(AsyncWebServerRequest *request, const char *name, float *out)
{
  return !request->hasParam(name, true) || rs_parse_temp(request->getParam(name, true)->value().c_str(), out);
}

bool readTime(AsyncWebServerRequest *request, const char *name, uint32_t *out)
{
  return !request->hasParam(name, true) || rs_parse_ms(request->getParam(name, true)->value().c_str(), out);
}

void setupWeb()
{
  ESPConnect.autoConnect(wifiAPName.c_str());

  Serial.print("AP Name: ");
  Serial.println(wifiAPName);

  if (ESPConnect.begin(&server))
  {
    Serial.println("Connected to WiFi");
    Serial.println("IPAddress: " + WiFi.localIP().toString());
  }
  else
  {
    Serial.println("Failed to connect to WiFi");
  }

  MDNS.begin("mtr-reflow-plate"); // même nom que WA_HOSTNAME
  MDNS.addService("http", "tcp", 80);
  MDNS.addServiceTxt("http", "tcp", "name", "MTR Reflow Plate");
  MDNS.addServiceTxt("http", "tcp", "version", FIRMWARE_VERSION);

  server.addHandler(new AccessGuard()); // avant toutes les routes
  server.onNotFound([](AsyncWebServerRequest *request)
                    { request->send(404); });

  sendFile("/setup", "/setup.html", "text/html");
  sendFile("/", "/index.html", "text/html");
  sendFile("/chart", "/chart.html", "text/html");
  sendFile("/manu", "/manu.html", "text/html");
  sendFile("/script.js", "/script.js", "text/javascript");
  sendFile("/safety.js", "/safety.js", "text/javascript");
  sendFile("/export-data.js", "/export-data.js", "text/javascript");
  sendFile("/exporting.js", "/exporting.js", "text/javascript");
  sendFile("/highcharts.js", "/highcharts.js", "text/javascript");
  sendFile("/jquery-3.5.1.min.js", "/jquery-3.5.1.min.js", "text/javascript");
  sendFile("/offline-exporting.js", "/offline-exporting.js", "text/javascript");
  sendFile("/w3-colors-ios.css", "/w3-colors-ios.css", "text/css");
  sendFile("/w3.css", "/w3.css", "text/css");

  server.on("/readTemperature", HTTP_GET, [](AsyncWebServerRequest *request)
            {
    float value;
    { Lock lock; value = safety.temp; }
    request->send(200, "text/plain", String(value)); });

  server.on("/readSetPoint", HTTP_GET, [](AsyncWebServerRequest *request)
            {
    double value;
    { Lock lock; value = setPoint; }
    request->send(200, "text/plain", String(value)); });

  // État de sécurité, lu par toutes les pages
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest *request)
            {
    rs_state_t s;
    Mode m;
    { Lock lock; s = safety; m = mode; }
    String json = "{\"fault\":\"";
    json += rs_fault_code(s.fault);
    json += "\",\"locked\":";
    json += s.fault != RS_FAULT_NONE ? "true" : "false";
    json += ",\"message\":\"";
    json += rs_fault_text(s.fault);
    json += "\",\"sensorStatus\":";
    json += String(s.chip_status);
    json += ",\"heating\":";
    json += s.running ? "true" : "false";
    json += ",\"mode\":\"";
    json += m == MODE_AUTO ? "auto" : m == MODE_MANUAL ? "manu" : "arret";
    json += "\",\"passwordSet\":";
    json += authHash.length() ? "true" : "false";
    json += ",\"maxSetPoint\":";
    json += String(RS_SETPOINT_MAX_C);
    json += ",\"cutoff\":";
    json += String(RS_CUTOFF_C);
    json += "}";
    request->send(200, "application/json", json); });

  // Premier choix du mot de passe, puis changement (AccessGuard exige alors l'ancien)
  server.on("/setup", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    String password = request->hasParam("password", true) ? request->getParam("password", true)->value() : String();
    if (!wa_password_ok(password.c_str()))
      return refuse(request, 400, "Mot de passe refusé : 10 à 64 caractères, sans accent");
    if (!savePassword(password))
      return refuse(request, 500, "Le mot de passe n'a pas pu être enregistré");
    request->send(204); });

  server.on("/start", HTTP_POST, [](AsyncWebServerRequest *request)
            { startHeating(request, MODE_AUTO); });

  // Arrêt d'urgence : libre, il ne peut que couper la chauffe
  server.on("/stop", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    stopHeating();
    request->send(204); });

  // Remise à zéro manuelle : la boucle réinitialise le capteur, mesure, puis
  // accepte ou refuse. Le résultat se lit dans /status.
  server.on("/faultReset", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    { Lock lock; resetRequested = true; }
    request->send(202); });

  server.on("/manu", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    String value = request->hasParam("manuMode", true) ? request->getParam("manuMode", true)->value() : String();
    if (value != "0" && value != "2")
      return refuse(request, 400, "manuMode doit valoir 0 ou 2");
    stopHeating();
    { Lock lock; mode = value == "2" ? MODE_MANUAL : MODE_IDLE; }
    request->send(204); });

  server.on("/manuStart", HTTP_POST, [](AsyncWebServerRequest *request)
            { startHeating(request, MODE_MANUAL); });

  server.on("/manuStop", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    {
      Lock lock;
      rs_stop(&safety);
      heaterOff();
    }
    request->send(204); });

  server.on("/params", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    Profile p;
    { Lock lock; p = profile; }
    bool ok = readTime(request, "temps_zone_preheating", &p.preheatingTime) &&
              readTime(request, "temps_zone_recirculation", &p.recirculationTime) &&
              readTime(request, "temps_zone_reflow", &p.reflowTime) &&
              readTemp(request, "temperature_zone_preheating", &p.preheatingTemperature) &&
              readTemp(request, "temperature_zone_recirculation", &p.recirculationTemperature) &&
              readTemp(request, "temperature_zone_reflow", &p.reflowTemperature) &&
              readTemp(request, "temperature_zone_cooling", &p.coolingTemperature) &&
              rs_profile_ok(p.preheatingTime, p.recirculationTime, p.reflowTime);
    if (!ok)
      return refuse(request, 400, "Réglages refusés : températures de 0 à " + String(RS_SETPOINT_MAX_C, 0) +
                                      " °C, durées en ms, total de " + String(RS_MAX_PROFILE_MS) + " ms au plus");
    { Lock lock; profile = p; }
    request->send(204); });

  server.on("/manuSetTemperature", HTTP_POST, [](AsyncWebServerRequest *request)
            {
    float value;
    if (!request->hasParam("manuTemperature", true) || !readTemp(request, "manuTemperature", &value))
      return refuse(request, 400, "Température refusée : de 0 à " + String(RS_SETPOINT_MAX_C, 0) + " °C");
    { Lock lock; manuSetPoint = value; }
    request->send(204); });

  server.on("/getParams", HTTP_GET, [](AsyncWebServerRequest *request)
            {
  Profile p;
  { Lock lock; p = profile; }
  String json = "{";
  json += "\"temps_zone_preheating\":";
  json += String(p.preheatingTime);
  json += ",";

  json += "\"temperature_zone_preheating\":";
  json += String(p.preheatingTemperature);
  json += ",";

  json += "\"temps_zone_recirculation\":";
  json += String(p.recirculationTime);
  json += ",";

  json += "\"temperature_zone_recirculation\":";
  json += String(p.recirculationTemperature);
  json += ",";

  json += "\"temps_zone_reflow\":";
  json += String(p.reflowTime);
  json += ",";

  json += "\"temperature_zone_reflow\":";
  json += String(p.reflowTemperature);
  json += ",";

  json += "\"temperature_zone_cooling\":";
  json += String(p.coolingTemperature);

  json += "}";

  request->send(200, "text/plain", json); });

  AsyncElegantOTA.begin(&server); // Start ElegantOTA, protégé par AccessGuard

  server.begin();
  Serial.println("Serveur actif!");
}

void setup()
{
  heaterOff(); // Toujours en premier : rien ne doit chauffer pendant le démarrage

  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  pinMode(LED_WHITE, OUTPUT);
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(BUTTON_EREASE, INPUT_PULLUP);

  rs_init(&safety, loadBootFault());
  loadPassword();
  initSensor();

  myPID.setBangBang(10);
  myPID.setTimeStep(50);

  if (SPIFFS.begin())
  {
    setupWeb();
  }
  else
  {
    Serial.println("Erreur SPIFFS...");
    heaterOff();
    Lock lock;
    rs_trip(&safety, RS_FAULT_STORAGE);
  }

  startWatchdog();
}

struct Measure
{
  bool chipOk;
  uint8_t status;
  float value;
};

Measure readSensor()
{
  Measure m;
  m.value = thermo.temperature(RNOMINAL, RREF); // efface les anciens défauts, puis convertit

  // Cycle de détection du MAX31865 (fiche technique, p. 14). La polarisation met
  // jusqu'à 10 ms à s'établir (p. 3), et le cycle dure jusqu'à 0,6 ms.
  thermo.enableBias(true);
  delay(10);
  m.status = thermo.readFault(MAX31865_FAULT_AUTO);
  delay(1);
  m.status |= thermo.readFault(MAX31865_FAULT_NONE);
  thermo.enableBias(false);

  // Relire les seuils prouve que le composant répond et n'a pas redémarré :
  // il aurait alors aussi perdu le réglage 3 fils, donc la bonne température.
  m.chipOk = thermo.getLowerThreshold() == RTD_LOW && thermo.getUpperThreshold() == RTD_HIGH;
  return m;
}

// Consigne du moment. Arrête le cycle à la fin de la zone 3.
void updateSetPoint(uint32_t now)
{
  if (!safety.running)
  {
    if (mode == MODE_AUTO) // cycle interrompu par un défaut
      mode = MODE_IDLE;
    setPoint = mode == MODE_MANUAL ? manuSetPoint : 0;
    return;
  }
  if (mode == MODE_MANUAL)
  {
    setPoint = manuSetPoint;
    return;
  }

  uint32_t elapsed = now - safety.start_ms;
  if (elapsed < profile.preheatingTime) // Zone 1: Preheating
    setPoint = profile.preheatingTemperature;
  else if (elapsed - profile.preheatingTime < profile.recirculationTime) // Zone 2: Recirculation
    setPoint = profile.recirculationTemperature;
  else if (elapsed - profile.preheatingTime - profile.recirculationTime < profile.reflowTime) // Zone 3: Reflow
    setPoint = profile.reflowTemperature;
  else // Zone 4: Cooling
  {
    setPoint = profile.coolingTemperature;
    rs_stop(&safety);
    mode = MODE_IDLE;
  }
}

void updateLeds()
{
  bool fault, running, atSetPoint, reflow;
  Mode m;
  {
    Lock lock;
    fault = safety.fault != RS_FAULT_NONE;
    running = safety.running;
    m = mode;
    atSetPoint = running && myPID.atSetPoint(3);
    reflow = running && m == MODE_AUTO &&
             (uint32_t)(millis() - safety.start_ms) >= profile.preheatingTime + profile.recirculationTime;
  }

  // Défaut : LED rouge et LED de la carte clignotent ensemble, les autres sont éteintes.
  bool blink = (millis() / 250) % 2;
  digitalWrite(LED_PIN, fault && blink);
  digitalWrite(LED_RED, fault ? blink : atSetPoint);
  digitalWrite(LED_WHITE, !fault && m == MODE_IDLE);
  digitalWrite(LED_YELLOW, !fault && m == MODE_MANUAL);
  digitalWrite(LED_BLUE, !fault && running);
  digitalWrite(LED_GREEN, !fault && reflow);
}

void handleButton()
{
  switch (rs_button(&eraseButton, digitalRead(BUTTON_EREASE) == LOW, millis()))
  {
  case RS_BUTTON_PRESSED: // coupe dès l'appui, sans attendre les 3 s
    stopHeating();
    break;
  case RS_BUTTON_ACK:
  {
    Lock lock;
    resetRequested = true;
    break;
  }
  case RS_BUTTON_ERASE:
    stopHeating();
    ESPConnect.erase();
    erasePassword();
    ESP.restart();
    break;
  default:
    break;
  }
}

void loop()
{
  handleButton();

  bool resetting;
  {
    Lock lock;
    resetting = resetRequested && safety.fault != RS_FAULT_NONE;
    resetRequested = false;
  }
  if (resetting)
    initSensor();

  Measure m = readSensor();

  rs_fault_t fault;
  {
    Lock lock;
    uint32_t now = millis();
    rs_sample(&safety, now, m.chipOk, m.status, m.value);
    if (resetting)
      rs_reset(&safety, now);

    if (Update.isRunning()) // jamais de chauffe pendant une mise à jour
      rs_stop(&safety);

    updateSetPoint(now);
    temperature = m.value;
    if (safety.running)
    {
      myPID.run();
    }
    else
    {
      myPID.stop();
      outputVal = 0;
    }

    uint8_t duty = rs_output(&safety, now, setPoint, outputVal);
    if (duty > 0)
      analogWrite(OUTPUT_PIN, duty);
    else
      heaterOff();
    fault = safety.fault;
  }

  saveFault(fault);
  updateLeds();
  esp_task_wdt_reset();
}
