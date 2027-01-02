// SPDX-License-Identifier: GPL-3.0-only
// page lifecycle harness for every wrapper app; include it first, then the screen, then TEST_WRAPPER_FILES
#ifndef PLATFORM_WRAPPER_PAGE_TEST_HMI_HOST_HPP
#define PLATFORM_WRAPPER_PAGE_TEST_HMI_HOST_HPP
#define PLATFORM_WRAPPER_PAGE_LAUNCH_HPP
#define WRAPPER_PROOF_MS 300
#define RAM3_APPS_NOTICE "missing/notice"
#define WRAPPER_DRAW_PROOF_MS 400
#define RAM3_WRAPPER_WANT "test-wrapper-want"
#define RAM3_WRAPPER_DID "test-wrapper-did"
#define RAM3_WRAPPER_LOADED "test-wrapper-loaded"
#define RAM3_WRAPPER_PAGE_LOG "test-wrapper-page-log"
#include "platform/wrapper-page/wrapper-page.hpp"
#include "platform/idrive/data_table.hpp"
#include <assert.h>
#include <atomic>

#define TEST_WRAPPER_FILES(library, tag)                                                                      \
    const wrapper_page::Files wrapper_page::files = WRAPPER_PAGE_FILES(".", library, RAM3_WRAPPER_WANT, \
        RAM3_WRAPPER_DID, RAM3_WRAPPER_LOADED, RAM3_WRAPPER_PAGE_LOG, "test-wrapper-reader-log", tag)

namespace bmw {
void bmw_free(void*) {}
class IDispatcher {};
class Bundle {};
static FocusHandler focus, refresh, list_focus, detail_focus, row_press;   // the last three: the fault list
static std::atomic<Runnable*> queue(0);
static CdsDelegate rpm, road;
struct Property {
    char name[64];
    unsigned interval_ms, gets;
    CdsDelegate handler;
};
static Property properties[12];
static unsigned requests, speedRequests, subscriptions, expected = 4;

template<class T> BasicString<T>::BasicString(const T* text) : characters_(const_cast<T*>(text)) {}
template<class T> BasicString<T>::~BasicString() {}
Parcel::Parcel() : storage_() {}
Parcel::Parcel(bool value) : storage_() { storage_[0] = value; }
bool Parcel::readBool(bool& state) const { state = storage_[0] != 0; return true; }
bool Parcel::readInt32(int& value) const { value = int(storage_[0]); return true; }
// list models (platform/idrive/data_table.hpp): a fixed pool of cells, enough for the page tests
static Variant table_cells[512];
static unsigned table_updates;
DataTableBase::DataTableBase(Map<unsigned, Variant>* columns, unsigned count) : columns_(columns), count_(count) {}
Variant& DataTableBase::at(unsigned row, unsigned) const { return table_cells[row % 512]; }
void DataTableBase::clear() {
    for (unsigned i = 0; i < 512; ++i) { delete table_cells[i].impl; table_cells[i].impl = 0; }
}
PluginApp::PluginApp(IDispatcher&, BasicString<char>, const Bundle&, const Bundle&) {}
PluginApp::~PluginApp() {}
bool PluginApp::start() { return true; }
void PluginApp::stop() {}
// every state's and action's handler by its id, for the OPTION pages (added by NBT Dash, 2026-12)
static FocusHandler state_handlers[100], action_handlers[1000];
void PluginApp::addHandler(unsigned state, unsigned, const FocusHandler& handler) {
    if (state < 100) state_handlers[state] = handler;
    if (state == 10) focus = handler;
    if (state == 40) list_focus = handler;
    if (state == 41) detail_focus = handler;
}
void PluginApp::post(Runnable* task, unsigned delay_ms) {
    // A wall clock jump would strand any delayed refresh in the BMW queue.
    if (!delay_ms) assert(!queue.exchange(task));
}
// the real framework drops a reply whose property was never subscribed
void PluginApp::cdsGetPropertyAsync(BasicString<char>& name, const CdsDelegate& delegate) {
    assert(subscriptions == expected);
    if (expected == 1) assert(!strcmp(name.data(), "driving.speedActual"));
    unsigned i = 0;
    while (i < subscriptions && strcmp(properties[i].name, name.data())) ++i;
    assert(i < subscriptions && properties[i].handler.object == delegate.object);
    properties[i].handler = delegate;     // as libAppFramework.A.so: one handler for each property, the last one given
    ++properties[i].gets;
    if (!strcmp(name.data(), "engine.RPMSpeed")) ++requests;
    if (!strcmp(name.data(), "driving.speedActual")) ++speedRequests;
}
void PluginApp::cdsAddPropertyChangedEventHandler(BasicString<char>& name, unsigned ms, const CdsDelegate& delegate) {
    assert(subscriptions < 12);
    Property& prop = properties[subscriptions];
    snprintf(prop.name, sizeof prop.name, "%s", name.data());
    prop.handler = delegate;
    prop.interval_ms = ms;
    prop.gets = 0;
    if (!strcmp(name.data(), "engine.RPMSpeed")) rpm = delegate;
    if (!strcmp(name.data(), "driving.speedActual")) road = delegate;
    ++subscriptions;
}
static void setFocus(bool active) {
    assert(focus.function(focus.object, Parcel(active)));
}
static void dispatch() {
    for (unsigned i = 0; i < 200 && !queue.load(); ++i) usleep(10000);
    Runnable* task = queue.exchange(0);
    assert(task);
    task->run();
}
}

namespace wrapper_page {
static unsigned readers, programs;
static pid_t reader_pid = 9;      // what a start gives, and whether that process is there
static bool reader_alive;
// the page ties its proofs to the library file it was loaded from
static void library(const char* contents) {
    unlink(files.library);
    const int fd = open(files.library, O_WRONLY | O_CREAT | O_EXCL, 0644);
    assert(fd >= 0 && write(fd, contents, strlen(contents)) == ssize_t(strlen(contents)) && !close(fd));
}
static pid_t launch(const char* program) {
    ++(program == files.reader ? readers : programs);
    return reader_pid;
}
static bool alive(pid_t) { return reader_alive; }
}

namespace bmw {
static unsigned calls, rejected, id, models[258];
static bool blur;
static unsigned rejectModel;
ImageID::ImageID(unsigned value) { id = value; }
bool PluginApp::updateModel(unsigned model, const ImageID&) {
    assert(model >= 32 && model <= 257);
    ++calls;
    if (blur) setFocus(false);
    if (model == rejectModel) return false;
    if (rejected) return --rejected, false;
    models[model] = id;
    return true;
}
void PluginApp::addHandler(unsigned action, const FocusHandler& flag) {
    if (action < 1000) action_handlers[action] = flag;
    if (action == 21) refresh = flag;
    if (action == 451) row_press = flag;
}
static char heading_text[200];   // the fault list's heading (model 62)
static char model_texts[1000][200];   // every text model below 1000, as last set
static int model_bools[1000];         // every bool model below 1000: -1 never set, else 0 or 1
static unsigned bool_updates;
bool PluginApp::updateModel(unsigned model, const char* text) {
    if (model == 62) snprintf(heading_text, sizeof heading_text, "%s", text);
    if (model < 1000) snprintf(model_texts[model], sizeof model_texts[model], "%s", text);
    return true;
}
bool PluginApp::updateModel(unsigned model, bool value) {
    ++bool_updates;
    if (model < 1000) model_bools[model] = value ? 1 : 0;
    return true;
}
// a state comes into view, or an action is pressed, as iDrive tells the page
inline void shown(unsigned state) {
    assert(state < 100 && state_handlers[state].function);
    assert(state_handlers[state].function(state_handlers[state].object, Parcel(true)));
}
inline void pressAction(unsigned action) {
    assert(action < 1000 && action_handlers[action].function);
    assert(action_handlers[action].function(action_handlers[action].object, Parcel(true)));
}
bool PluginApp::updateModel(unsigned, const DataTableBase&) { ++table_updates; return true; }
// the last value of each component's property 3 (visible): -1 never set, else 0 or 1
static struct Visible { int at[200]; Visible() { for (unsigned i = 0; i < 200; ++i) at[i] = -1; } } visible;
void PluginApp::setProperty(unsigned component, unsigned property, const Parcel& value) {
    bool on = false;
    if (property == 3 && component < 200 && value.readBool(on)) visible.at[component] = on;
}
void PluginApp::triggerEvent(unsigned) {}
void PluginApp::triggerEvent(unsigned, const Parcel&) {}
static inline void sample(int value, bool speed = false) {
    char text[64];
    unsigned short payload[64] = {};
    snprintf(text, sizeof text, speed ? "{\"speedActual\":%d}" : "{\"RPMSpeed\":%d}", value);
    for (unsigned i = 0; text[i]; ++i) payload[i] = text[i];
    BasicString<unsigned short> str(payload);
    CdsDelegate handler = speed ? road : rpm;
    handler.function(handler.object, str);
}
}
#endif
