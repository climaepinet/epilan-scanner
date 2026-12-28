// Epilan Scanner: scanner di rete per D1 mini ESP32 (ESP32-WROOM-32, 4 MB). Core Arduino-ESP32 3.x, nessuna libreria esterna.
// Primo avvio: rete Wi-Fi "Epilan-Scanner" (password "epinet-scanner"), poi http://192.168.4.1
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <map>
#include <vector>
#include <algorithm>
#include "nvs.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "lwip/etharp.h"
#include "lwip/sockets.h"
#include "page.h"

#define HOSTNAME "epinet"            // indirizzo: http://epinet.local
#define DEFAULT_PASS "epinet-scanner" // rete di configurazione e accesso alla pagina, se non se ne sceglie un'altra
const char *AP_SSID = "Epilan-Scanner";
const char *AP_PASS = DEFAULT_PASS;
#define DEBUG_WIFI 0                 // 1: stato del Wi-Fi sulla seriale ogni 5 secondi
const int PARALLEL = 8;              // connessioni contemporanee (limite di memoria dell'ESP32)
const uint32_t CONNECT_MS = 500;     // attesa per ogni tentativo; ogni porta muta è provata 2 volte
const size_t NAME_MAX_BYTES = 60;

struct PortInfo { uint16_t port; const char *scheme; bool silent; String title; };
struct Host { uint32_t ip; String mac; bool online; bool portsDone; std::vector<PortInfo> ports; }; // ip in ordine host, 0 = ignoto
struct Service { uint16_t port; const char *name; };
enum JobType { JOB_NONE, JOB_SCAN, JOB_PORTS };
struct Job {
  JobType type; bool running; volatile bool cancel; uint32_t done, total;
  uint32_t ip; String key; uint16_t from, to; String error; // from = 0: porte comuni
};
struct ArpCall { struct netif *nif; uint32_t first; int count; const std::map<uint32_t, String> *skip; std::map<uint32_t, String> *out; uint32_t lo, hi; };

const Service SERVICES[] = {
  {21,"FTP"},{22,"SSH"},{23,"Telnet"},{25,"SMTP"},{53,"DNS"},{80,"HTTP"},{81,"HTTP alternativo"},{88,"Kerberos"},
  {110,"POP3"},{111,"RPC"},{135,"RPC Windows"},{139,"NetBIOS"},{143,"IMAP"},{389,"LDAP"},{443,"HTTPS"},
  {445,"Condivisione file (SMB)"},{465,"SMTPS"},{502,"Modbus"},{515,"Stampa LPD"},{548,"AFP"},{554,"Video RTSP"},
  {587,"SMTP"},{631,"Stampa IPP"},{873,"rsync"},{993,"IMAPS"},{995,"POP3S"},{1400,"Sonos"},{1433,"SQL Server"},
  {1723,"VPN PPTP"},{1880,"Node-RED"},{1883,"MQTT"},{2049,"NFS"},{2375,"Docker"},{3000,"Web app"},{3306,"MySQL"},
  {3389,"Desktop remoto (RDP)"},{5000,"NAS / Web app"},{5001,"NAS HTTPS"},{5060,"VoIP SIP"},{5357,"WSD Windows"},
  {5432,"PostgreSQL"},{5900,"VNC"},{6379,"Redis"},{6668,"Tuya"},{7000,"AirPlay"},{8000,"Web / telecamera"},
  {8006,"Proxmox"},{8008,"Chromecast"},{8009,"Chromecast"},{8080,"HTTP alternativo"},{8081,"HTTP alternativo"},
  {8088,"HTTP alternativo"},{8096,"Jellyfin"},{8123,"Home Assistant"},{8200,"DLNA"},{8291,"MikroTik Winbox"},
  {8443,"HTTPS alternativo"},{8554,"Video RTSP"},{8883,"MQTT TLS"},{8888,"HTTP alternativo"},{9000,"Portainer / Web"},
  {9090,"Web app"},{9091,"Transmission"},{9100,"Stampa RAW"},{9443,"HTTPS alternativo"},{10000,"Webmin"},
  {32400,"Plex"},{34567,"DVR / telecamera"},{37777,"DVR Dahua"},{49152,"UPnP"},{62078,"iPhone / iPad"},
};
const uint32_t SERVICE_COUNT = sizeof(SERVICES) / sizeof(SERVICES[0]);

WebServer server(80);
DNSServer dns;
Preferences prefs;
SemaphoreHandle_t mtx;
TaskHandle_t worker;
std::vector<Host> hosts;
std::map<String, String> names; // MAC -> nome, copia in RAM di quanto è in flash
Job job = {JOB_NONE, false, false, 0, 0, 0, "", 0, 0, ""};
String appPass, session;
bool portal = false, configured = false;
uint32_t portalSince = 0;

struct Lock { Lock() { xSemaphoreTake(mtx, portMAX_DELAY); } ~Lock() { xSemaphoreGive(mtx); } };

/* ---------- utilità ---------- */
String ipStr(uint32_t ip) {
  if (!ip) return "";
  char b[16];
  snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 8 & 255), (unsigned)(ip & 255));
  return b;
}
String macStr(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof b, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return b;
}
String keyOf(const Host &h) { return h.mac + "@" + ipStr(h.ip); }
Host *findHost(const String &key) {
  for (auto &h : hosts) if (keyOf(h) == key) return &h;
  return nullptr;
}
const char *serviceName(uint16_t p) {
  for (auto &s : SERVICES) if (s.port == p) return s.name;
  return "";
}
String jsonStr(const String &s) {
  String o = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
    else if (c < 32) o += ' ';
    else o += (char)c;
  }
  return o + "\"";
}
String htmlEsc(String s) {
  s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;"); s.replace("\"", "&quot;");
  return s;
}

/* ---------- nomi in memoria flash ---------- */
String nvsKey(String mac) { mac.replace(":", ""); return mac; } // 12 caratteri, il limite NVS è 15

void loadNames() {
  Preferences p;
  p.begin("names", false); // crea lo spazio se non esiste
  nvs_iterator_t it = nullptr;
  esp_err_t e = nvs_entry_find("nvs", "names", NVS_TYPE_STR, &it);
  while (e == ESP_OK) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    String k = info.key, mac;
    for (int i = 0; i < 12; i += 2) mac += (i ? ":" : "") + k.substring(i, i + 2);
    names[mac] = p.getString(info.key, "");
    e = nvs_entry_next(&it);
  }
  nvs_release_iterator(it);
  p.end();
  for (auto &n : names) hosts.push_back({0, n.first, false, false, {}});
}

bool storeName(const String &mac, const String &name) {
  Preferences p;
  if (!p.begin("names", false)) return false;
  String k = nvsKey(mac);
  bool ok = name.length() ? p.putString(k.c_str(), name) == name.length() : (!p.isKey(k.c_str()) || p.remove(k.c_str()));
  p.end();
  return ok;
}

/* ---------- scansione IP (ARP) ---------- */
// Le funzioni ARP vanno eseguite nel thread di rete di lwIP.
esp_err_t arpClear(void *p) { etharp_cleanup_netif(((ArpCall *)p)->nif); return ESP_OK; }
esp_err_t arpAsk(void *p) {
  auto *c = (ArpCall *)p;
  for (int i = 0; i < c->count; i++) {
    uint32_t ip = c->first + i;
    if (ip > c->hi || c->skip->count(ip)) continue;
    ip4_addr_t a;
    a.addr = htonl(ip);
    etharp_request(c->nif, &a);
  }
  return ESP_OK;
}
esp_err_t arpRead(void *p) {
  auto *c = (ArpCall *)p;
  for (size_t i = 0; i < ARP_TABLE_SIZE; i++) {
    ip4_addr_t *ip; struct netif *nif; struct eth_addr *mac;
    if (!etharp_get_entry(i, &ip, &nif, &mac) || nif != c->nif) continue;
    uint32_t h = ntohl(ip->addr);
    if (h >= c->lo && h <= c->hi) (*c->out)[h] = macStr(mac->addr);
  }
  return ESP_OK;
}

void runScan() {
  uint32_t me = ntohl((uint32_t)WiFi.localIP()), mask = ntohl((uint32_t)WiFi.subnetMask());
  if (mask < 0xFFFFFF00) mask = 0xFFFFFF00; // reti più grandi: solo il blocco /24 dell'ESP32
  std::map<uint32_t, String> found;
  found[me] = WiFi.macAddress();
  ArpCall c;
  c.nif = (struct netif *)esp_netif_get_netif_impl(WiFi.STA.netif());
  c.skip = c.out = &found;
  c.lo = (me & mask) + 1;
  c.hi = (me | ~mask) - 1;
  // La tabella ARP dell'ESP32 tiene circa 10 voci: si chiede a gruppi di 8 e si legge spesso.
  const int GROUP = 8, ROUNDS = 3;
  job.total = ROUNDS * ((c.hi - c.lo) / GROUP + 1);
  esp_netif_tcpip_exec(arpClear, &c);
  for (int r = 0; r < ROUNDS; r++) {
    for (uint32_t ip = c.lo; ip <= c.hi; ip += GROUP) {
      c.first = ip;
      c.count = GROUP;
      esp_netif_tcpip_exec(arpAsk, &c);
      for (int k = 0; k < 6; k++) { delay(40); esp_netif_tcpip_exec(arpRead, &c); }
      job.done++;
    }
  }
  if (WiFi.status() != WL_CONNECTED) { Lock l; job.error = "Wi-Fi scollegato durante la scansione"; return; }

  Lock l;
  std::map<String, bool> online;
  for (auto &f : found) online[f.second] = true;
  for (auto &h : hosts) h.online = false;
  hosts.erase(std::remove_if(hosts.begin(), hosts.end(), [&](const Host &h) {
    auto f = found.find(h.ip);
    return online.count(h.mac) && (f == found.end() || f->second != h.mac); // ha cambiato IP
  }), hosts.end());
  for (auto &f : found) {
    bool known = false;
    for (auto &h : hosts) if (h.ip == f.first && h.mac == f.second) { h.online = true; known = true; }
    if (!known) hosts.push_back({f.first, f.second, true, false, {}});
  }
  std::sort(hosts.begin(), hosts.end(), [](const Host &a, const Host &b) { return a.ip - 1 < b.ip - 1; }); // IP ignoti in fondo
}

/* ---------- scansione porte ---------- */
int startConnect(uint32_t ip, uint16_t port) {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return -1;
  fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
  struct sockaddr_in a = {};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(ip);
  connect(s, (struct sockaddr *)&a, sizeof a); // l'esito arriva da select()
  return s;
}

// Connessione, invio e lettura dei primi byte della risposta.
String exchange(uint32_t ip, uint16_t port, const uint8_t *data, size_t len, size_t maxLen) {
  String out;
  int s = startConnect(ip, port);
  if (s < 0) return out;
  fd_set w;
  FD_ZERO(&w); FD_SET(s, &w);
  struct timeval tv = {1, 0};
  int err = 1; socklen_t el = sizeof err;
  if (select(s + 1, nullptr, &w, nullptr, &tv) == 1 && !getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &el) && !err
      && send(s, data, len, 0) == (int)len) {
    uint32_t t0 = millis();
    char buf[256];
    while (out.length() < maxLen && millis() - t0 < 2000) {
      fd_set r;
      FD_ZERO(&r); FD_SET(s, &r);
      tv = {0, 200000};
      if (select(s + 1, &r, nullptr, nullptr, &tv) != 1) continue;
      int n = recv(s, buf, sizeof buf, 0);
      if (n <= 0) break;
      out.concat(buf, n);
    }
  }
  close(s);
  return out;
}

// Un ClientHello minimo: un server TLS risponde con ServerHello (0x16) o con un avviso (0x15).
bool speaksTls(uint32_t ip, uint16_t port) {
  static const uint8_t tail[] = {
    0, 0, 16, 0xC0,0x2F, 0xC0,0x30, 0xC0,0x2B, 0xC0,0x2C, 0,0x9C, 0,0x9D, 0,0x2F, 0,0x35, 1, 0, // sessione, cifrari, compressione
    0, 28, 0,10,0,6,0,4,0,0x17,0,0x18, 0,11,0,2,1,0, 0,13,0,8,0,6,4,1,4,3,2,1 };                // estensioni
  uint8_t h[43 + sizeof tail] = {0x16, 3, 1, 0, 38 + sizeof tail, 1, 0, 0, 34 + sizeof tail, 3, 3};
  esp_fill_random(h + 11, 32);
  memcpy(h + 43, tail, sizeof tail);
  String r = exchange(ip, port, h, sizeof h, 2);
  return r.length() >= 2 && (r[0] == 0x16 || r[0] == 0x15) && r[1] == 3;
}

template <size_t N> bool oneOf(uint16_t p, const uint16_t (&list)[N]) {
  for (uint16_t x : list) if (x == p) return true;
  return false;
}

PortInfo identify(uint32_t ip, uint16_t port) {
  static const uint16_t httpPorts[] = {80, 81, 8000, 8080, 8081, 8088, 8888}, httpsPorts[] = {443, 5001, 8443, 9443};
  // Inviare dati qui farebbe stampare fogli, disturberebbe impianti o aprirebbe TLS non web.
  static const uint16_t noProbe[] = {465, 502, 515, 636, 853, 990, 993, 995, 8883, 20000};
  PortInfo p = {port, nullptr, false, ""};
  if ((port >= 9100 && port <= 9107) || oneOf(port, noProbe)) return p;
  if (speaksTls(ip, port)) { p.scheme = "https"; return p; }
  String req = "GET / HTTP/1.0\r\nHost: " + ipStr(ip) + ":" + port + "\r\nAccept: text/html\r\n\r\n";
  String r = exchange(ip, port, (const uint8_t *)req.c_str(), req.length(), 2048);
  if (r.startsWith("HTTP/")) {
    p.scheme = "http";
    String low = r;
    low.toLowerCase();
    int a = low.indexOf("<title");
    if (a >= 0) a = low.indexOf('>', a);
    int b = a >= 0 ? low.indexOf('<', a) : -1;
    if (b > a) { p.title = r.substring(a + 1, min(b, a + 81)); p.title.trim(); }
  } else if (oneOf(port, httpPorts)) { p.scheme = "http"; p.silent = true; }
  else if (oneOf(port, httpsPorts)) { p.scheme = "https"; p.silent = true; }
  return p;
}

void runPorts() {
  struct Slot { int fd = -1; uint16_t port; uint8_t tries; uint32_t t0; } slots[PARALLEL];
  const uint32_t ip = job.ip;
  uint32_t next = 0;
  int active = 0;
  std::vector<uint16_t> open;
  { Lock l; Host *h = findHost(job.key); if (h) { h->ports.clear(); h->portsDone = false; } }

  while (!job.cancel && (next < job.total || active)) {
    for (auto &s : slots) {
      if (s.fd >= 0 || next >= job.total) continue;
      uint16_t port = job.from ? job.from + next : SERVICES[next].port;
      int fd = startConnect(ip, port);
      if (fd < 0) break; // socket esauriti: si riprova al prossimo giro
      s.fd = fd; s.port = port; s.tries = 1; s.t0 = millis();
      next++; active++;
    }
    if (!active) { delay(50); continue; }
    fd_set w, e;
    FD_ZERO(&w); FD_ZERO(&e);
    int maxFd = 0;
    for (auto &s : slots) if (s.fd >= 0) { FD_SET(s.fd, &w); FD_SET(s.fd, &e); maxFd = max(maxFd, s.fd); }
    struct timeval tv = {0, 50000};
    int n = select(maxFd + 1, nullptr, &w, &e, &tv);
    for (auto &s : slots) {
      if (s.fd < 0) continue;
      bool ready = n > 0 && (FD_ISSET(s.fd, &w) || FD_ISSET(s.fd, &e));
      if (!ready && millis() - s.t0 < CONNECT_MS) continue;
      if (ready) {
        int err = 1; socklen_t el = sizeof err;
        if (!getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &err, &el) && !err) open.push_back(s.port);
      }
      close(s.fd);
      s.fd = -1;
      if (!ready && s.tries == 1) { // nessuna risposta: un secondo tentativo, sul Wi-Fi i pacchetti si perdono
        s.fd = startConnect(ip, s.port);
        s.tries = 2; s.t0 = millis();
        if (s.fd >= 0) continue;
      }
      active--;
      job.done++;
    }
    delay(1);
  }
  for (auto &s : slots) if (s.fd >= 0) close(s.fd);

  std::sort(open.begin(), open.end());
  for (uint16_t p : open) {
    PortInfo info = job.cancel ? PortInfo{p, nullptr, false, ""} : identify(ip, p);
    Lock l;
    Host *h = findHost(job.key);
    if (h) h->ports.push_back(info);
  }
  Lock l;
  Host *h = findHost(job.key);
  if (h) h->portsDone = true;
}

void workerTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (job.type == JOB_SCAN) runScan(); else runPorts();
    Lock l;
    job.running = false;
  }
}

// Da chiamare con il lock preso.
bool startJob(JobType type, uint32_t total) {
  if (job.running) return false;
  job.type = type; job.running = true; job.cancel = false; job.done = 0; job.total = total; job.error = "";
  xTaskNotifyGive(worker);
  return true;
}

/* ---------- pagine e API ---------- */
void sendHtml(const char *html) {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Frame-Options", "DENY");
  server.send_P(200, "text/html; charset=utf-8", html);
}
void fail(int code, const char *msg) { server.send(code, "application/json", "{\"error\":" + jsonStr(msg) + "}"); }

bool logged() { return ("; " + server.header("Cookie") + ";").indexOf("; sid=" + session + ";") >= 0; }
bool guard() { if (logged()) return true; fail(401, "Accesso richiesto"); return false; }

void sendState() {
  String sel = server.arg("sel"), o;
  {
    Lock l;
    o.reserve(hosts.size() * 130 + 1500);
    o = "{\"job\":{\"type\":\"" + String(job.type == JOB_SCAN ? "scan" : job.type == JOB_PORTS ? "ports" : "") + "\",\"running\":" + (job.running ? "true" : "false")
      + ",\"cancel\":" + (job.cancel ? "true" : "false") + ",\"done\":" + job.done + ",\"total\":" + job.total + ",\"key\":" + jsonStr(job.key) + ",\"error\":" + jsonStr(job.error)
      + "},\"common\":" + SERVICE_COUNT + ",\"self\":\"" + WiFi.macAddress() + "\",\"hosts\":[";
    bool first = true;
    for (auto &h : hosts) {
      String key = keyOf(h);
      auto n = names.find(h.mac);
      if (!first) o += ',';
      first = false;
      o += "{\"key\":\"" + key + "\",\"ip\":\"" + ipStr(h.ip) + "\",\"mac\":\"" + h.mac + "\",\"online\":" + (h.online ? "true" : "false")
        + ",\"name\":" + jsonStr(n == names.end() ? String("") : n->second);
      if (key == sel) {
        o += String(",\"portsDone\":") + (h.portsDone ? "true" : "false") + ",\"ports\":[";
        for (size_t i = 0; i < h.ports.size(); i++) {
          auto &p = h.ports[i];
          o += String(i ? "," : "") + "{\"port\":" + p.port + ",\"service\":\"" + serviceName(p.port) + "\",\"scheme\":\"" + (p.scheme ? p.scheme : "")
            + "\",\"silent\":" + (p.silent ? "true" : "false") + ",\"title\":" + jsonStr(p.title) + "}";
        }
        o += ']';
      }
      o += '}';
    }
    o += "]}";
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", o);
}

void apiScan() {
  if (!guard()) return;
  bool ok;
  { Lock l; ok = startJob(JOB_SCAN, 1); }
  ok ? sendState() : fail(409, "C'è già una scansione in corso");
}

void apiPorts() {
  if (!guard()) return;
  const char *err = nullptr;
  long from = server.arg("from").toInt(), to = server.arg("to").toInt();
  bool range = server.arg("mode") == "range";
  if (range && (from < 1 || to > 65535 || from > to)) return fail(400, "Intervallo non valido: usa porte da 1 a 65535");
  {
    Lock l;
    Host *h = findHost(server.arg("key"));
    if (job.running) err = "C'è già una scansione in corso";
    else if (!h || !h->ip) err = "Dispositivo non trovato: ripeti la scansione della rete";
    else if (h->mac == WiFi.macAddress()) err = "Lo scanner non può controllare sé stesso";
    else {
      job.ip = h->ip; job.key = keyOf(*h);
      job.from = range ? from : 0; job.to = range ? to : 0;
      startJob(JOB_PORTS, range ? to - from + 1 : SERVICE_COUNT);
    }
  }
  err ? fail(400, err) : sendState();
}

void apiName() {
  if (!guard()) return;
  String name = server.arg("name");
  name.trim();
  if (name.length() > NAME_MAX_BYTES) return fail(400, "Nome troppo lungo");
  const char *err = nullptr;
  {
    Lock l;
    Host *h = findHost(server.arg("key"));
    if (!h) err = "Dispositivo non trovato";
    else if (!storeName(h->mac, name)) err = "Memoria piena: nome non salvato";
    else if (name.length()) names[h->mac] = name;
    else names.erase(h->mac);
  }
  err ? fail(400, err) : sendState();
}

void apiLogin() {
  if (server.arg("password") != appPass) {
    delay(1000); // frena i tentativi a raffica
    server.sendHeader("Location", "/?errore");
  } else {
    server.sendHeader("Set-Cookie", "sid=" + session + "; HttpOnly; SameSite=Strict; Path=/; Max-Age=2592000");
    server.sendHeader("Location", "/");
  }
  server.send(303);
}

/* ---------- configurazione iniziale ---------- */
void startPortal() {
  portal = true;
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  int n = WiFi.scanNetworks();
  String options;
  for (int i = 0; i < n; i++) options += "<option value=\"" + htmlEsc(WiFi.SSID(i)) + "\">";
  WiFi.scanDelete();
  WiFi.softAP(AP_SSID, AP_PASS);
  dns.start(53, "*", WiFi.softAPIP());
  server.on("/save", HTTP_POST, [] {
    if (!server.arg("ssid").length() || (server.arg("app").length() && server.arg("app").length() < 8))
      return server.send(400, "text/plain; charset=utf-8", "Serve il nome della rete; la password dello scanner, se la cambi, deve avere almeno 8 caratteri.");
    prefs.begin("cfg", false);
    prefs.putString("ssid", server.arg("ssid"));
    prefs.putString("pass", server.arg("pass"));
    if (server.arg("app").length()) prefs.putString("app", server.arg("app")); // vuota: resta quella attuale
    prefs.end();
    server.send(200, "text/html; charset=utf-8", "<meta name=viewport content='width=device-width'><p>Salvato. Ricollegati alla tua rete Wi-Fi e apri <b>http://" HOSTNAME ".local</b>");
    delay(1500);
    ESP.restart();
  });
  server.onNotFound([options] {
    String page = FPSTR(SETUP_HTML);
    page.replace("%OPTIONS%", options);
    server.send(200, "text/html; charset=utf-8", page);
  });
  portalSince = millis();
  Serial.printf("Configurazione: collegati a \"%s\" e apri http://192.168.4.1\n", AP_SSID);
}

void setup() {
  Serial.begin(115200);
  mtx = xSemaphoreCreateMutex();
  prefs.begin("cfg", false);
  String ssid = prefs.getString("ssid", ""), pass = prefs.getString("pass", "");
  appPass = prefs.getString("app", DEFAULT_PASS);
  configured = ssid.length();
  prefs.end();

  if (ssid.length()) {
    WiFi.persistent(false);
    WiFi.setHostname(HOSTNAME);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false); // con il risparmio energetico si perdono risposte ARP
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t i) {
      Serial.printf("[%lu] Wi-Fi scollegato, motivo %d (%s), segnale %d\n", millis(), i.wifi_sta_disconnected.reason,
        WiFi.disconnectReasonName((wifi_err_reason_t)i.wifi_sta_disconnected.reason), i.wifi_sta_disconnected.rssi);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
#if DEBUG_WIFI
    int found = WiFi.scanNetworks();
    for (int i = 0; i < found; i++) if (WiFi.SSID(i) == ssid)
      Serial.printf("Punto di accesso %s canale %d segnale %d dBm\n", WiFi.BSSIDstr(i).c_str(), (int)WiFi.channel(i), (int)WiFi.RSSI(i));
    WiFi.scanDelete();
#endif
    // Con più punti di accesso dallo stesso nome sceglie il più forte, non il primo trovato.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.begin(ssid.c_str(), pass.c_str());
    for (int i = 0; i < 120 && WiFi.status() != WL_CONNECTED; i++) delay(250);
  }
  if (WiFi.status() != WL_CONNECTED) startPortal();
  else {
    char token[33];
    for (int i = 0; i < 4; i++) snprintf(token + i * 8, 9, "%08lx", (unsigned long)esp_random());
    session = token;
    loadNames();
    xTaskCreatePinnedToCore(workerTask, "scan", 10240, nullptr, 1, &worker, 0);
    MDNS.begin(HOSTNAME);
    MDNS.addService("http", "tcp", 80);
    server.on("/", HTTP_GET, [] { sendHtml(logged() ? APP_HTML : LOGIN_HTML); });
    server.on("/login", HTTP_POST, apiLogin);
    server.on("/api/state", HTTP_GET, [] { if (guard()) sendState(); });
    server.on("/api/scan", HTTP_POST, apiScan);
    server.on("/api/ports", HTTP_POST, apiPorts);
    server.on("/api/stop", HTTP_POST, [] { if (guard()) { job.cancel = true; sendState(); } });
    server.on("/api/name", HTTP_POST, apiName);
    server.onNotFound([] { fail(404, "Non trovato"); });
    Lock l;
    startJob(JOB_SCAN, 1);
    Serial.printf("Pronto: http://" HOSTNAME ".local oppure http://%s\n", WiFi.localIP().toString().c_str());
  }
  const char *wanted[] = {"Cookie"};
  server.collectHeaders(wanted, 1);
  server.begin();
}

void loop() {
  server.handleClient();
#if DEBUG_WIFI
  static uint32_t last = 0;
  if (!portal && millis() - last > 5000) {
    last = millis();
    Serial.printf("[%lu] stato %d AP %s canale %d segnale %d dBm IP %s gw %s | scansione %d %lu/%lu, %u dispositivi, heap %u\n", millis(), (int)WiFi.status(),
      WiFi.BSSIDstr().c_str(), (int)WiFi.channel(), (int)WiFi.RSSI(), WiFi.localIP().toString().c_str(), WiFi.gatewayIP().toString().c_str(),
      (int)job.running, (unsigned long)job.done, (unsigned long)job.total, (unsigned)hosts.size(), (unsigned)ESP.getFreeHeap());
  }
#endif
  if (portal) {
    dns.processNextRequest();
    // Se il Wi-Fi era già configurato (es. router in riavvio dopo un blackout), riprova ogni 3 minuti.
    if (configured && !WiFi.softAPgetStationNum() && millis() - portalSince > 180000) ESP.restart();
  }
  delay(2);
}
