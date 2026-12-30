// PC test of the USB settings line: g++ -std=c++11 -I../src setup_test.cpp && ./a.out
#include <cstdio>
#include "SetupLine.h"

static int fails = 0;
#define CHECK(x) do { if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static bool ok(const std::string& line) { NetSettings n; return parseSetupLine(line, n) == nullptr; }

int main() {
    const std::string url = "https://hc-ping.com/some-id";
    NetSettings n;
    CHECK(!n.complete());
    CHECK(parseSetupLine("SETUP\tMy home WiFi\tpass word;1\t" + url + "/", n) == nullptr);
    CHECK(n.complete() && n.ssid == "My home WiFi" && n.password == "pass word;1" && n.pingUrl == url);
    CHECK(ok("SETUP\topen net\t\t" + url));               // no password
    CHECK(!ok("SETUP\tnet\tshort\t" + url));
    CHECK(!ok("SETUP\t\tpassword\t" + url));
    CHECK(!ok("SETUP\t" + std::string(33, 'a') + "\tpassword\t" + url));
    CHECK(!ok("SETUP\tnet\t" + std::string(64, 'a') + "\t" + url));
    CHECK(!ok("SETUP\tnet\tpassword\thttp://hc-ping.com/some-id"));
    CHECK(!ok("SETUP\tnet\tpassword\t"));
    CHECK(!ok("SETUP\tnet\tpassword"));
    CHECK(!ok("SETUP\tnet\tpassword\t" + url + "\textra"));
    CHECK(!ok("OTHER\tnet\tpassword\t" + url));
    CHECK(!ok(""));
    parseSetupLine("SETUP\tbad\tx\ty", n);
    CHECK(n.ssid == "My home WiFi");                       // a bad line changes nothing
    printf(fails ? "%d failed\n" : "All passed\n", fails);
    return fails;
}
