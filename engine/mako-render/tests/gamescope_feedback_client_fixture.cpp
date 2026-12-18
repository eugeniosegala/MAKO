/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace {
    constexpr std::array names{
        "GAMESCOPE_PID", "GAMESCOPE_XWAYLAND_SERVER_ID",
        "GAMESCOPE_DISPLAY_REFRESH_RATE_FEEDBACK", "GAMESCOPE_VRR_ENABLED",
        "GAMESCOPE_VRR_CAPABLE", "GAMESCOPE_VRR_FEEDBACK", "GAMESCOPE_ALLOW_TEARING",
        "GAMESCOPE_FOCUSED_APP_GFX", "GAMESCOPE_FOCUSED_APP",
        "GAMESCOPE_HDR_OUTPUT_FEEDBACK", "GAMESCOPE_COLOR_APP_HDR_METADATA_FEEDBACK",
        "GAMESCOPE_COLOR_APP_WANTS_HDR_FEEDBACK", "_NET_SUPPORTED", "GAMESCOPE_LIMITER_FEEDBACK",
    };
    std::atomic<unsigned> hdrAtoms{}, hdrReads{}, refresh{90};
    std::atomic<unsigned> pid{77}, server{0};
    std::atomic<int> hdrOutput{1};
    std::atomic<bool> changePidOnHdrRead{false};
    // Hides the two identity properties, as seen in an unidentified session.
    std::atomic<bool> identityMissing{false};
    std::atomic<unsigned> propertyLists{};
}

extern "C" {
    void mako_test_feedback_reset() {
        hdrAtoms = 0; hdrReads = 0; refresh = 90; pid = 77; server = 0;
        hdrOutput = 1; changePidOnHdrRead = false; identityMissing = false;
        propertyLists = 0;
    }
    void mako_test_feedback_identity_missing(bool value) { identityMissing = value; }
    unsigned mako_test_feedback_property_lists() { return propertyLists.load(); }
    void mako_test_feedback_identity(unsigned process, unsigned id) { pid = process; server = id; }
    void mako_test_feedback_hdr_output(int value) { hdrOutput = value; }
    void mako_test_feedback_change_pid_on_hdr_read() { changePidOnHdrRead = true; }
    unsigned mako_test_feedback_hdr_atoms() { return hdrAtoms.load(); }
    unsigned mako_test_feedback_hdr_reads() { return hdrReads.load(); }
    void mako_test_feedback_refresh(unsigned value) { refresh = value; }
    Display* XOpenDisplay(const char*) { return reinterpret_cast<Display*>(1); }
    int XCloseDisplay(Display*) { return 0; }
    Window XDefaultRootWindow(Display*) { return 1; }
    int XGetWindowAttributes(Display*, Window, XWindowAttributes* attributes) {
        *attributes = {}; attributes->width = 1920; attributes->height = 1080;
        return 1;
    }
    Atom XInternAtom(Display*, const char* name, Bool) {
        for (size_t index = 0; index < names.size(); ++index) {
            if (std::string_view(name) != names[index]) continue;
            if (index >= 9 && index <= 11) ++hdrAtoms;
            return index + 1;
        }
        return None;
    }
    int XGetWindowProperty(Display*, Window, Atom atom, long, long, Bool,
            Atom, Atom* type, int* format, unsigned long* count,
            unsigned long* remaining, unsigned char** data) {
        if (atom >= 10 && atom <= 12) ++hdrReads;
        if ((atom == 1 || atom == 2) && identityMissing) {
            *type = None; *format = 0; *count = 0; *remaining = 0; *data = nullptr;
            return Success;
        }
        if (atom == 10 && changePidOnHdrRead.exchange(false)) pid = 88;
        if (atom == 10 && hdrOutput < 0) {
            *type = None; *format = 0; *count = 0; *remaining = 0; *data = nullptr;
            return Success;
        }
        const unsigned long value = atom == 1 ? pid.load() : atom == 2 ? server.load() :
            atom == 3 ? refresh.load() : atom == 8 || atom == 9 ? 730 :
            atom == 10 ? static_cast<unsigned>(hdrOutput.load()) : 1;
        auto* result = static_cast<unsigned long*>(std::malloc(sizeof(unsigned long)));
        if (!result) return BadAlloc;
        *result = value; *type = XA_CARDINAL; *format = 32; *count = 1; *remaining = 0;
        *data = reinterpret_cast<unsigned char*>(result);
        return Success;
    }
    Atom* XListProperties(Display*, Window, int* count) {
        ++propertyLists;
        auto* atoms = static_cast<Atom*>(std::malloc(sizeof(Atom) * names.size()));
        if (!atoms) { *count = 0; return nullptr; }
        int listed = 0;
        for (size_t index = 0; index < names.size(); ++index)
            if (!identityMissing || index >= 2)
                atoms[listed++] = index + 1;
        *count = listed;
        return atoms;
    }
    Status XGetAtomNames(Display*, Atom* atoms, int count, char** result) {
        for (int index = 0; index < count; ++index)
            result[index] = atoms[index] >= 1 && atoms[index] <= names.size()
                ? strdup(names[atoms[index] - 1]) : nullptr;
        return 1;
    }
    int XFree(void* data) { std::free(data); return 0; }
}
