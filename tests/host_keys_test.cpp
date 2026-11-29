// tests/host_keys_test.cpp — host keyboard bindings (emerald_host_keys.h).
//
// The host layer exists so an accessibility command can be driven without the
// game seeing a button press. These cases pin the two things that can go wrong
// without a keyboard in the loop: a name that maps to the wrong key (or to
// nothing), and a held key repeating a command every frame.
#include "accessibility/emerald_host_keys.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using emerald::accessibility::HostKeyEdges;
using emerald::accessibility::host_key_from_name;
using emerald::accessibility::host_key_name;
using emerald::accessibility::kHostBackspace;
using emerald::accessibility::kHostEnd;
using emerald::accessibility::kHostF1;
using emerald::accessibility::kHostF12;
using emerald::accessibility::kHostHome;
using emerald::accessibility::kHostInsert;
using emerald::accessibility::kHostNone;
using emerald::accessibility::kHostPageDown;
using emerald::accessibility::kHostPageUp;
using emerald::accessibility::kHostTab;
using emerald::accessibility::kHostUnknown;

namespace {

void require(bool pass, const char* message) {
    if (!pass) {
        std::fprintf(stderr, "host-keys: %s\n", message);
        std::exit(1);
    }
}

}  // namespace

int main() {
    {   // Every name in the table parses back to itself.
        const char* names[] = {"f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8",
                               "f9", "f10", "f11", "f12", "insert", "home", "end",
                               "pageup", "pagedown", "backspace", "tab"};
        for (const char* name : names) {
            const int code = host_key_from_name(name);
            require(code >= 0, "a table name parses");
            require(std::strcmp(host_key_name(code), name) == 0, "and names back");
        }
        require(host_key_from_name("none") == kHostNone, "none is off");
        require(host_key_from_name("") == kHostNone, "absent is off");
        require(host_key_from_name(nullptr) == kHostNone, "null is off");
        require(host_key_from_name("f13") == kHostUnknown, "f13 is unknown");
        require(host_key_from_name("F1") == kHostUnknown, "names are case-sensitive");
        require(host_key_from_name("l") == kHostUnknown, "a pad name is not a host key");
        require(host_key_from_name("f1 ") == kHostUnknown, "trailing space is unknown");
    }
    {   // An unbound slot is never "down", whatever the caller reports.
        int codes[HostKeyEdges::kSlots] = {kHostNone, kHostNone, kHostNone,
                                           kHostNone, kHostNone, kHostNone,
                                           kHostNone};
        bool down[HostKeyEdges::kSlots] = {true, true, true, true, true, true, true};
        HostKeyEdges edges;
        for (int i = 0; i < 10; ++i)
            require(edges.poll(codes, down) == 0, "unbound slots ignore the keyboard");
    }
    {   // A press fires once; holding does not repeat; release re-arms.
        int codes[HostKeyEdges::kSlots] = {kHostF1, kHostNone, kHostNone,
                                           kHostNone, kHostNone, kHostNone,
                                           kHostNone};
        bool down[HostKeyEdges::kSlots] = {false, false, false, false,
                                           false, false, false};
        HostKeyEdges edges;
        require(edges.poll(codes, down) == 0, "nothing pressed");
        down[0] = true;
        require(edges.poll(codes, down) == 1u, "the press fires");
        for (int i = 0; i < 30; ++i)
            require(edges.poll(codes, down) == 0, "holding does not repeat");
        down[0] = false;
        require(edges.poll(codes, down) == 0, "release is silent");
        down[0] = true;
        require(edges.poll(codes, down) == 1u, "a second press fires again");
    }
    {   // Slots are independent and reported by bit.
        int codes[HostKeyEdges::kSlots] = {kHostNone, kHostTab, kHostF12, kHostNone,
                                           kHostHome, kHostNone, kHostEnd};
        bool down[HostKeyEdges::kSlots] = {true, true, false, true,
                                           true, false, true};
        HostKeyEdges edges;
        // Bits: slot 1 (Tab), slot 4 (Home), slot 6 (End); slot 0 unbound.
        require(edges.poll(codes, down) == 0x52u, "each bound slot reports its own bit");
        require(edges.poll(codes, down) == 0u, "and only once");
        down[2] = true;
        require(edges.poll(codes, down) == 0x04u, "a later press reports alone");
        edges.reset();
        require(edges.poll(codes, down) == 0x56u, "reset re-arms every held slot");
    }
    {   // Every other host key is in range and names itself.
        const int codes[] = {kHostInsert,  kHostPageUp,   kHostPageDown,
                             kHostBackspace, kHostF12};
        for (int code : codes) {
            require(code >= 0 && code < emerald::accessibility::kHostCount,
                    "code in range");
            require(std::strcmp(host_key_name(code), "none") != 0, "has a name");
        }
        require(std::strcmp(host_key_name(-5), "none") == 0, "off names itself");
    }
    std::printf("host-keys: ok\n");
    return 0;
}
