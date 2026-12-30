// The settings line the web page sends over USB, checked here so it can be tested on a PC:
//   SETUP <tab> Wi-Fi name <tab> password <tab> ping URL
#pragma once
#include <string>

struct NetSettings {
    std::string ssid, password, pingUrl;
    bool        complete() const { return !ssid.empty() && !pingUrl.empty(); }
};

// Returns nullptr when out is filled in, or what is wrong with the line.
inline const char* parseSetupLine(const std::string& line, NetSettings& out) {
    std::string part[4];
    size_t      start = 0;
    for (int i = 0; i < 4; i++) {
        size_t tab = line.find('\t', start);
        if ((tab == std::string::npos) != (i == 3)) return "line not understood";
        part[i] = line.substr(start, i == 3 ? std::string::npos : tab - start);
        start   = tab + 1;
    }
    if (part[0] != "SETUP") return "line not understood";
    if (part[1].empty() || part[1].size() > 32) return "Wi-Fi name must be 1 to 32 characters";
    // An open network has no password
    if (!part[2].empty() && (part[2].size() < 8 || part[2].size() > 63)) return "Wi-Fi password must be 8 to 63 characters";
    while (!part[3].empty() && part[3].back() == '/') part[3].pop_back();
    if (part[3].compare(0, 8, "https://") != 0 || part[3].size() < 12 || part[3].size() > 200 ||
        part[3].find(' ') != std::string::npos) {
        return "ping URL must start with https://";
    }
    out.ssid     = part[1];
    out.password = part[2];
    out.pingUrl  = part[3];
    return nullptr;
}
