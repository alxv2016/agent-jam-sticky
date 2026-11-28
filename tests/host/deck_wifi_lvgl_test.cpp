// Host test of the agent deck's Wi-Fi on the real radio (components/agent_deck/deck_wifi.cpp) against the real model and link, stand-ins
// for the station and the TLS server (tests/host/stubs) and NVS and SNTP stand-ins, on the computer with no board (STICKY_AGENT_DECK §12):
// a kept network rejoined at boot; Connect's scan sent to the bridge on the cable, its networks offered strongest first, a pick, the
// network joined and kept with the pairing's key; the pairing — the server started with the key, wifi_status on the cable, step 3, Bridge
// paired by the bridge's word or by a session, its failure and Retry, the server stopped by Forget, the `use` raised; the joined page's
// facts and its refresh; the network lost and rejoined;
// Disconnect to the saved page and Connect rejoining from the deck alone; a refused password, the handshake's three tries, the bridge's
// errors, its silence and its loss; a join given no address; Forget; the Wi-Fi switch; SNTP's server by the zone and its time kept in
// the RTC; the cable's look; every line within the cable's limit.
// host-sources: components/agent_deck/deck_model.cpp components/agent_deck/deck_link.cpp components/agent_deck/deck_mock.cpp components/agent_deck/deck_wifi.cpp tests/host/stubs/wifi_station_fake.cpp tests/host/stubs/net_server_fake.cpp managed_components/espressif__cjson/cJSON/cJSON.c
// Build and run: bash tests/host/run.sh deck_wifi

#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "../../components/agent_deck/deck_link.h"
#include "../../components/agent_deck/deck_model.h"
#include "../../components/agent_deck/deck_rules.h"
#include "../../components/agent_deck/deck_store.h"
#include "../../components/agent_deck/deck_wifi.h"
#include "devices.h"
#include "esp_netif_sntp.h"
#include "lvgl.h"
#include "nvs.h"
#include "uart_line/uart_line.h"
#include "net_server_fake.h"
#include "wifi_station_fake.h"

using namespace agent_deck;
using model::WifiFailure;
using model::WifiStage;
using wifi_station::Event;
using wifi_station::Reason;

namespace devices {
bool s_usb = true;
bool UsbPresent() { return s_usb; }
time_t s_utc_set = 0;
int s_utc_sets = 0;
esp_err_t SetUtc(time_t utc)
{
    s_utc_set = utc;
    ++s_utc_sets;
    return ESP_OK;
}
}  // namespace devices

namespace {

int s_failures = 0;
int s_checks = 0;

void Check(bool ok, const std::string &what)
{
    ++s_checks;
    if (!ok) {
        ++s_failures;
        std::printf("FAIL  %s\n", what.c_str());
    }
}

uint32_t s_ms = 100000;
uint32_t Ticks() { return s_ms; }

// What the deck wrote to the cable, one line each.
std::vector<std::string> s_sent;
bool Send(const char *line, size_t len)
{
    s_sent.emplace_back(line, len);
    return true;
}

// One record from the bridge, framed as the bridge frames it: the prefix stripped, as uart_line hands it on.
bool Feed(const std::string &json)
{
    std::vector<char> line(json.size() + 64);
    const size_t n = link::Encode(line.data(), line.size(), json.c_str());
    const size_t prefix = std::strlen(link::kPrefix);
    return n > prefix && link::Take(line.data() + prefix, n - prefix);
}

// Time passing with the bridge on the cable: its ping every 2 s keeps the link up, as it does.
bool s_bridge = true;
void Advance(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 10) {
        s_ms += 10;
        if (s_bridge && s_ms % link::kPingMs == 0) {
            Feed(R"({"type":"ping"})");
        }
        lv_timer_handler();
    }
}

// The last line the deck sent of `type`, or "".
std::string Sent(const std::string &type)
{
    for (auto it = s_sent.rbegin(); it != s_sent.rend(); ++it) {
        if (it->find("\"type\":\"" + type + "\"") != std::string::npos) {
            return *it;
        }
    }
    return "";
}

int s_wifi_writes = 0;
void Listen(const model::Change &change, void *)
{
    if (change.event == model::Event::kWifi) {
        ++s_wifi_writes;
    }
}

const model::Wifi &W() { return model::GetWifi(); }

std::string Fact(const char *name)
{
    for (size_t i = 0; i < W().fact_count; ++i) {
        if (std::strcmp(W().facts[i].name, name) == 0) {
            return W().facts[i].value;
        }
    }
    return "";
}

std::string Nvs(const char *key)
{
    const auto it = g_host_nvs.strings.find(std::string(store::kNamespace) + "/" + key);
    return it == g_host_nvs.strings.end() ? "<none>" : it->second;
}

void Scanned(std::initializer_list<wifi_station::Network> networks)
{
    g_fake_station.result_count = 0;
    for (const wifi_station::Network &n : networks) {
        g_fake_station.results[g_fake_station.result_count++] = n;
    }
    FakeRadio(Event::kScanDone);
    Advance(200);
}

const char *kKey = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
const char *kFingerprint = "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100";

// --- Boot with a network kept ----------------------------------------------------------------------------------------------------------

void TestBootRejoins()
{
    std::printf("a network kept, rejoined at boot\n");
    Check(g_fake_station.hostname == "agentdeck-3f2a", "the host name is agentdeck-<id>");
    Check(g_fake_station.started && g_fake_station.connects == 1 && g_fake_station.name == "Studio" && g_fake_station.password == "example-pass",
          "the switch on: the radio started and the kept network joined with its kept password");
    Check(W().stage == WifiStage::kJoining && std::strcmp(W().network.name, "Studio") == 0 && W().network.locked,
          "the page: joining Studio, locked");
    Check(s_sent.size() == 1, "no line to the bridge: a kept network needs no Mac");
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kJoined, "given an address: the network's page");
    Check(Fact("IP") == "192.168.1.42" && Fact("Host") == "agentdeck-3f2a" && Fact("Bridge") == "Cable" && Fact("Router") == "192.168.1.1" &&
              Fact("Subnet") == "255.255.255.0" && Fact("MAC") == "02:3F:2A:00:00:42",
          "its facts: IP, Host, Bridge on the cable, Router, Subnet, MAC");
    Check(W().network.signal == 3, "-55 dBm is three bars");
    Check(g_host_sntp.on && g_host_sntp.starts == 1 && g_host_sntp.server == rules::kTimeServer, "SNTP asks time.windows.com once joined");
}

void TestJoinedRefreshAndClock()
{
    std::printf("the joined page's refresh and the clock\n");
    const int writes = s_wifi_writes;
    Advance(wifi::kRefreshMs + 200);
    Check(s_wifi_writes == writes, "a refresh that changes nothing writes nothing");
    g_fake_station.info.rssi = -80;
    Advance(wifi::kRefreshMs + 200);
    Check(W().network.signal == 1 && s_wifi_writes == writes + 1, "the signal fallen to -80 dBm: one bar, one write");
    g_fake_station.info.rssi = -55;
    Advance(wifi::kRefreshMs + 200);

    g_host_sntp.sync_cb(nullptr);
    Advance(200);
    Check(devices::s_utc_sets == 1 && devices::s_utc_set == std::time(nullptr), "SNTP's time kept in the RTC, on LVGL's task");
    model::SetTimeZone(rules::kTimeZoneChina);
    Advance(200);
    Check(g_host_sntp.on && g_host_sntp.server == rules::kTimeServerChina && g_host_sntp.stops == 1, "China's zone: ntp.aliyun.com instead");
    model::SetTimeZone(0);
    Advance(200);
    Check(g_host_sntp.server == rules::kTimeServer && g_host_sntp.stops == 2, "and back");
    Advance(200);
    Check(g_host_sntp.stops == 2, "a zone that changes no server restarts nothing");
}

void TestLostAndRejoined()
{
    std::printf("the network lost and rejoined\n");
    const int connects = g_fake_station.connects;
    FakeRadio(Event::kDisconnected, Reason::kOther);
    Advance(200);
    Check(W().stage == WifiStage::kJoining && std::strcmp(W().network.name, "Studio") == 0 && !g_host_sntp.on,
          "lost: joining Studio again, SNTP stopped");
    FakeRadio(Event::kDisconnected, Reason::kNotFound);
    Advance(wifi::kRejoinMs + 200);
    Check(g_fake_station.connects == connects + 1, "asked for again kRejoinMs on");
    Check(W().stage == WifiStage::kJoining, "a rejoin keeps trying: never a failure");
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kJoined && g_host_sntp.on, "back: the network's page, SNTP again");
}

void TestDisconnectAndSaved()
{
    std::printf("Disconnect, the saved page and its Connect\n");
    const int writes = s_wifi_writes;
    model::AskWifi(model::WifiAsk::kDisconnect);
    Check(s_wifi_writes == writes && W().stage == WifiStage::kJoined,
          "an ask changes nothing inside the call that asked: the page's button is not rebuilt in its own click");
    Advance(200);
    Check(W().stage == WifiStage::kSaved && std::strcmp(W().network.name, "Studio") == 0 && W().network.signal == 0,
          "Disconnect: Studio saved, no signal known");
    Check(g_fake_station.disconnects > 0 && !g_host_sntp.on, "the radio left it, SNTP stopped");
    Check(Nvs(wifi::kNvsName) == "Studio", "the network still kept");
    const size_t lines = s_sent.size();
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Check(W().stage == WifiStage::kJoining && g_fake_station.name == "Studio" && g_fake_station.password == "example-pass" && s_sent.size() == lines,
          "Connect rejoins it from the deck alone, no line to the bridge");
    FakeRadio(Event::kDisconnected, Reason::kAuthFailed);
    Advance(200);
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kWrongPassword && W().failed_step == 1 && W().rejoin,
          "refused outright: wrong password at the network's step, a saved network's own join");
    model::AskWifi(model::WifiAsk::kRetry);
    Advance(200);
    Check(W().stage == WifiStage::kJoining && g_fake_station.name == "Studio", "Retry rejoins it, still no Mac");
    for (int i = 0; i < wifi::kJoinTries; ++i) {
        FakeRadio(Event::kDisconnected, Reason::kHandshake);
        Advance(200);
    }
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kWrongPassword && g_fake_station.retries >= wifi::kJoinTries - 1,
          "the handshake timing out kJoinTries times: a wrong password");
    model::AskWifi(model::WifiAsk::kRetry);
    Advance(200);
    for (int i = 0; i < wifi::kJoinTries; ++i) {
        FakeRadio(Event::kDisconnected, Reason::kNotFound);
        Advance(200);
    }
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kNotInReach && W().rejoin, "not found kJoinTries times: not in reach");
    model::AskWifi(model::WifiAsk::kRetry);
    Advance(wifi::kJoinMs + 200);
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kNotInReach, "a join given no address in kJoinMs: not in reach");
    model::AskWifi(model::WifiAsk::kCancel);
    Advance(200);
    Check(W().stage == WifiStage::kSaved, "Cancel rests the page on the saved network");
}

void TestForget()
{
    std::printf("Forget\n");
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined && W().network.name[0] == '\0', "Forget: not connected");
    Check(Nvs(wifi::kNvsName) == "<none>" && Nvs(wifi::kNvsPassword) == "<none>", "the name and the password erased");
}

// --- Connect: the Mac asked on the cable ----------------------------------------------------------------------------------------------------

void TestConnectChooseJoin()
{
    std::printf("Connect, the Mac's networks, a pick, the join\n");
    const int scans = g_fake_station.scans;
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Check(g_fake_station.scans == scans + 1 && W().stage == WifiStage::kAsking, "Connect scans, and the page asks the Mac: step 1");
    Scanned({{"Cafe", -80, false}, {"Studio", -50, true}, {"Lab", -70, true}});
    const std::string join = Sent("wifi_join");
    Check(join.find(R"("names":["Cafe","Studio","Lab"])") != std::string::npos && join.find(R"("rssi":[-80,-50,-70])") != std::string::npos &&
              join.find(R"("secure":[false,true,true])") != std::string::npos,
          "the scan goes to the bridge: names, signals, locks");
    Check(W().stage == WifiStage::kAsking, "still asking: the Mac's prompt");

    Feed(R"({"type":"wifi_choose","names":["Cafe","Studio"],"rssi":[-80,-50]})");
    Advance(200);
    Check(W().stage == WifiStage::kChoosing && W().network_count == 2, "two the Mac knows: offered to pick");
    Check(std::strcmp(W().networks[0].name, "Studio") == 0 && W().networks[0].signal == 3 && W().networks[0].locked &&
              std::strcmp(W().networks[1].name, "Cafe") == 0 && W().networks[1].signal == 1 && !W().networks[1].locked,
          "strongest first, the scan's locks");
    model::AskWifi(model::WifiAsk::kPick, 0);
    Advance(200);
    Check(Sent("wifi_pick").find(R"("name":"Studio")") != std::string::npos, "the pick goes to the bridge");
    Check(W().stage == WifiStage::kAsking && std::strcmp(W().network.name, "Studio") == 0, "and the page asks the Mac again, for Studio");

    Feed(std::string(R"({"type":"wifi","name":"Studio","password":"example-pass","key":")") + kKey + "\"}");
    Advance(200);
    Check(W().stage == WifiStage::kJoining && g_fake_station.name == "Studio" && g_fake_station.password == "example-pass",
          "the bridge's network: joining it with its password");
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kPairing && std::strcmp(W().network.name, "Studio") == 0, "joined with a key: step 3, the bridge's pairing");
    Check(Nvs(wifi::kNvsName) == "Studio" && Nvs(wifi::kNvsPassword) == "example-pass", "the network and its password kept");
    Check(Nvs(wifi::kNvsPairKey) == kKey, "and the pairing's key with them");
    Check(g_fake_server.running && g_fake_server.key_hex == kKey && g_fake_server.port == wifi::kPort && g_fake_server.service == "_agentdeck" &&
              g_fake_server.hostname == g_fake_station.hostname && g_fake_server.txt_key == "use" && g_fake_server.txt_value == "0",
          "the server started with the key, on 8443, as _agentdeck._tcp, the host's name, use=0");
}

// Follows TestConnectChooseJoin, the deck joined with the bridge's key: the server listening tells the bridge where, the bridge's word
// pairs it, Done shows the network, the Bridge row follows a session, and Forget erases the key and stops the server.
void TestPairedByBridge()
{
    std::printf("the bridge keeps the pairing\n");
    FakeServerReady(kFingerprint);
    Advance(200);
    const std::string status = Sent("wifi_status");
    Check(status.find(R"("host":")" + g_fake_station.hostname + R"(.local")") != std::string::npos &&
              status.find(R"("address":"192.168.1.42")") != std::string::npos && status.find(R"("port":8443)") != std::string::npos &&
              status.find(std::string(R"("fingerprint":")") + kFingerprint + "\"") != std::string::npos &&
              status.find(R"("id":")" + g_fake_station.hostname.substr(std::strlen("agentdeck-")) + "\"") != std::string::npos,
          "listening: where the deck is, to the bridge on the cable — its id, host, address, port and fingerprint");
    Check(W().stage == WifiStage::kPairing, "still step 3 until the bridge says");
    Feed(R"({"type":"wifi_paired"})");
    Advance(200);
    Check(W().stage == WifiStage::kPaired, "the bridge kept the pairing: Bridge paired");
    Advance(wifi::kRefreshMs + 200);
    Check(W().stage == WifiStage::kPaired, "held through the refresh until Done");
    model::AskWifi(model::WifiAsk::kDone);
    Advance(200);
    Check(W().stage == WifiStage::kJoined && Fact("Bridge") == "Cable", "Done: the network's page, the bridge on the cable");
    FakeSession(true);
    Advance(200);
    Check(Fact("Bridge") == "Wi-Fi", "a session over Wi-Fi: the Bridge row says so");
    FakeSession(false);
    Advance(200);
    Check(Fact("Bridge") == "Cable", "and back as it ends");
    const int stops = g_fake_server.stops;
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    Check(Nvs(wifi::kNvsPairKey) == "<none>" && !g_fake_server.running && g_fake_server.stops == stops + 1,
          "Forget: the key erased with the network, the server stopped");
}

// The bridge silent past kJoinMs: the pairing failed, the deck still joined; Retry tells the bridge again, and a session answering the
// challenge pairs it as the bridge's word would. A paired deck rejoined serves again; the network lost stops the server.
void TestPairingFailsAndRetry()
{
    std::printf("the pairing failed, Retry, a session pairs\n");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(std::string(R"({"type":"wifi","name":"Studio","password":"example-pass","key":")") + kKey + "\"}");
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(200);
    FakeServerReady(kFingerprint);
    Advance(wifi::kJoinMs + 200);
    Check(W().stage == WifiStage::kFailed && W().failure == model::WifiFailure::kNotPaired && W().failed_step == 2 && g_fake_station.joined,
          "no word in 20 s: Pairing failed, the third step marked, the deck still joined");
    Advance(wifi::kRefreshMs + 200);
    Check(W().stage == WifiStage::kFailed, "held through the refresh until Retry or Cancel");
    s_sent.clear();
    const int scans = g_fake_station.scans;
    model::AskWifi(model::WifiAsk::kRetry);
    Advance(200);
    Check(W().stage == WifiStage::kPairing && !Sent("wifi_status").empty() && g_fake_station.scans == scans && Sent("wifi_join").empty(),
          "Retry: step 3 again, wifi_status sent again — the Mac not asked");
    FakeSession(true);
    Advance(200);
    Check(W().stage == WifiStage::kPaired, "a session over Wi-Fi answering the challenge pairs it, the bridge's word or not");
    FakeSession(false);
    model::AskWifi(model::WifiAsk::kDone);
    Advance(200);
    const int starts = g_fake_server.starts;
    FakeRadio(Event::kDisconnected, wifi_station::Reason::kNone);
    Advance(200);
    Check(!g_fake_server.running, "the network lost: the server stopped");
    Advance(wifi::kRejoinMs + 200);
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(g_fake_server.running && g_fake_server.starts == starts + 1 && W().stage == WifiStage::kJoined,
          "rejoined, the deck still paired: it serves again, with no pairing step");
    Check(wifi::RaiseUse() && g_fake_server.txt_value == "1", "the standby page's Connect with no link: use=1 announced");
}

// Every way off the network stops the server; back on it, a paired deck serves again. A key the flash gives back unreadable serves
// nothing, and says why in the log, not on the page. Follows TestPairingFailsAndRetry: the deck joined and paired.
void TestServerStops()
{
    std::printf("the server stopped by every way off the network\n");
    model::AskWifi(model::WifiAsk::kDisconnect);
    Advance(200);
    Check(!g_fake_server.running && W().stage == WifiStage::kSaved, "Disconnect: the server stopped, the network saved");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(g_fake_server.running && W().stage == WifiStage::kJoined, "Connect rejoins from the deck alone, and serves");
    model::AskWifi(model::WifiAsk::kSwitch, 0);
    Advance(200);
    Check(!g_fake_server.running, "the switch off: the server stopped");
    model::AskWifi(model::WifiAsk::kSwitch, 1);
    Advance(200);
    model::AskWifi(model::WifiAsk::kCancel);
    Advance(200);
    Check(!g_fake_server.running, "Cancel mid-rejoin: nothing served");

    g_host_nvs.strings[std::string(store::kNamespace) + "/" + wifi::kNvsPairKey] = std::string(64, 'z');
    const int starts_before = g_fake_server.starts;
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(wifi::kRejoinMs + 200);
    Check(!g_fake_server.running && g_fake_server.starts == starts_before && W().stage == WifiStage::kJoined,
          "an unreadable key: joined, never served");
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    Check(!wifi::RaiseUse(), "not serving: nothing to raise");
}

void TestOneNetworkAndOpen()
{
    std::printf("one network the Mac knows, open\n");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Cafe", -60, false}});
    Feed(R"({"type":"wifi","name":"Cafe","password":""})");
    Advance(200);
    Check(W().stage == WifiStage::kJoining && !W().network.locked && W().network.signal == 3 && g_fake_station.password.empty(),
          "one: joined straight away, open, the scan's bars");
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kJoined && Nvs(wifi::kNvsPassword) == "", "kept with no password");
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
}

void TestBridgeErrors()
{
    std::printf("the bridge's errors, its silence and its loss\n");
    const struct {
        const char *reason;
        WifiFailure failure;
    } errors[] = {{"cancelled", WifiFailure::kPromptCancelled}, {"no_password", WifiFailure::kNoPassword}, {"not_in_reach", WifiFailure::kNotInReach}};
    for (const auto &e : errors) {
        model::AskWifi(model::WifiAsk::kConnect);
        Advance(200);
        Scanned({{"Studio", -50, true}});
        Feed(std::string(R"({"type":"wifi_error","reason":")") + e.reason + "\"}");
        Advance(200);
        Check(W().stage == WifiStage::kFailed && W().failure == e.failure && W().failed_step == 0 && !W().rejoin,
              std::string("wifi_error ") + e.reason + ": the Mac's step failed");
    }
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({});
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kNotInReach && W().failed_step == 0, "nothing in reach: not found");

    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Advance(wifi::kAnswerMs + 200);
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kNoAnswer, "the Mac silent past kAnswerMs: no answer");

    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    s_bridge = false;
    Advance(link::kLostMs + 500);
    Check(W().stage == WifiStage::kFailed && W().failure == WifiFailure::kNoAnswer, "the bridge gone from the cable: no answer, at once");
    const int scans = g_fake_station.scans;
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Check(g_fake_station.scans == scans && W().stage == WifiStage::kFailed, "Connect with no bridge asks nothing");
    s_bridge = true;
    Feed(R"({"type":"ping"})");
    Advance(200);

    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    model::AskWifi(model::WifiAsk::kCancel);
    Advance(200);
    Feed(std::string(R"({"type":"wifi","name":"Studio","password":"example-pass","key":")") + kKey + "\"}");
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined && Nvs(wifi::kNvsName) == "<none>", "an answer after Cancel is dropped");
}

void TestSwitchAndCable()
{
    std::printf("the Wi-Fi switch and the cable\n");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(R"({"type":"wifi","name":"Studio","password":"example-pass"})");
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(200);
    model::SetWifiOn(false);
    Advance(200);
    Check(!g_fake_station.started && W().stage == WifiStage::kSaved && !g_host_sntp.on, "off: the radio off, the network saved");
    const int connects = g_fake_station.connects;
    model::SetWifiOn(true);
    Advance(200);
    Check(g_fake_station.started && g_fake_station.connects == connects + 1 && W().stage == WifiStage::kJoining, "on: the saved network rejoined");
    FakeRadio(Event::kConnected);
    Advance(200);

    devices::s_usb = false;
    Advance(wifi::kCableLookMs + 200);
    Check(!model::CablePlugged(), "the cable out, within kCableLookMs");
    devices::s_usb = true;
    Advance(wifi::kCableLookMs + 200);
    Check(model::CablePlugged(), "and back in");
}

void TestCancelMidJoin()
{
    std::printf("Cancel while joining\n");
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(R"({"type":"wifi","name":"Studio","password":"example-pass"})");
    Advance(200);
    Check(W().stage == WifiStage::kJoining, "joining");
    const int disconnects = g_fake_station.disconnects;
    model::AskWifi(model::WifiAsk::kCancel);
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined && g_fake_station.disconnects == disconnects + 1, "Cancel leaves: not connected");
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined && Nvs(wifi::kNvsName) == "<none>", "an address that comes after Cancel joins nothing, keeps nothing");
    FakeRadio(Event::kDisconnected, Reason::kLeft);
    Advance(200);
}

void TestNvsRefused()
{
    std::printf("the flash refusing\n");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(R"({"type":"wifi","name":"Studio","password":"example-pass"})");
    Advance(200);
    g_host_nvs.fail_commit = true;
    FakeRadio(Event::kConnected);
    Advance(200);
    Check(W().stage == WifiStage::kJoined, "a network the flash would not keep: joined for now");
    const int connects = g_fake_station.connects;
    FakeRadio(Event::kDisconnected, Reason::kOther);
    Advance(wifi::kRejoinMs + 200);
    Check(W().stage == WifiStage::kNotJoined && g_fake_station.connects == connects, "lost: not connected, nothing asked for again");
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(R"({"type":"wifi","name":"Studio","password":"example-pass"})");
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(200);
    model::AskWifi(model::WifiAsk::kDisconnect);
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined, "and Disconnect leaves nothing to rejoin");
    g_host_nvs.fail_commit = false;

    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    Scanned({{"Studio", -50, true}});
    Feed(R"({"type":"wifi","name":"Studio","password":"example-pass"})");
    Advance(200);
    FakeRadio(Event::kConnected);
    Advance(200);
    model::AskWifi(model::WifiAsk::kDisconnect);
    Advance(200);
    Check(W().stage == WifiStage::kSaved, "kept: saved");
    g_host_nvs.fail_commit = true;
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    Check(W().stage == WifiStage::kSaved, "a Forget the flash refused: the network still shown saved");
    g_host_nvs.fail_commit = false;
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    Check(W().stage == WifiStage::kNotJoined && Nvs(wifi::kNvsName) == "<none>" && Nvs(wifi::kNvsPassword) == "<none>",
          "Forget again: erased");
}

void TestLongestScan()
{
    std::printf("the longest scan within the cable's line\n");
    model::AskWifi(model::WifiAsk::kForget);
    Advance(200);
    model::AskWifi(model::WifiAsk::kConnect);
    Advance(200);
    g_fake_station.result_count = 0;
    for (int i = 0; i < 12; ++i) {
        wifi_station::Network n{};
        std::snprintf(n.name, sizeof n.name, "%c%s", 'A' + i, std::string(31, '"').c_str());  // every character escaped
        n.rssi = -127;
        n.secure = false;
        g_fake_station.results[g_fake_station.result_count++] = n;
    }
    FakeRadio(Event::kScanDone);
    Advance(200);
    const std::string join = Sent("wifi_join");
    Check(!join.empty() && join.size() <= uart_line::kMaxWrite, "ten names of 32 characters, each escaped: " + std::to_string(join.size()) + " B");
    for (const std::string &line : s_sent) {
        Check(line.size() <= uart_line::kMaxWrite, "every line within uart_line::kMaxWrite");
    }
    model::AskWifi(model::WifiAsk::kCancel);
    Advance(200);
}

}  // namespace

int main()
{
    lv_init();
    lv_tick_set_cb(Ticks);
    model::Subscribe(Listen, nullptr);
    g_host_nvs.strings[std::string(store::kNamespace) + "/" + wifi::kNvsName] = "Studio";
    g_host_nvs.strings[std::string(store::kNamespace) + "/" + wifi::kNvsPassword] = "example-pass";
    model::SetWifiOn(true);
    link::Init(Send, {"3f2a", "sticky", "usb"});
    Feed(R"({"type":"ping"})");
    Check(link::Up(), "the bridge on the cable");
    Check(wifi::Prepare("3f2a"), "the radio prepared");
    wifi::Start();
    Advance(200);
    TestBootRejoins();
    TestJoinedRefreshAndClock();
    TestLostAndRejoined();
    TestDisconnectAndSaved();
    TestForget();
    TestConnectChooseJoin();
    TestPairedByBridge();
    TestPairingFailsAndRetry();
    TestServerStops();
    TestOneNetworkAndOpen();
    TestBridgeErrors();
    TestSwitchAndCable();
    TestCancelMidJoin();
    TestNvsRefused();
    TestLongestScan();
    std::printf("%d checks, %d failed\n", s_checks, s_failures);
    return s_failures == 0 ? 0 : 1;
}
