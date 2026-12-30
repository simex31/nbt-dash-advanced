// SPDX-License-Identifier: GPL-3.0-only
// the iDrive framework classes a page calls, as the head unit's framework libraries export them
#ifndef PLATFORM_IDRIVE_IDRIVE_FRAMEWORK_HPP
#define PLATFORM_IDRIVE_IDRIVE_FRAMEWORK_HPP
#include <stddef.h>

namespace bmw {
// the framework's allocator frees what its classes allocated (exported by libCoreFramework)
void bmw_free(void* memory);

class IDispatcher;
class Bundle;
class DataTableBase;   // platform/idrive/data_table.hpp

// a string object whose first word points at its characters
template<class Char> class BasicString {
public:
    BasicString(const Char* text);
    ~BasicString();
    const Char* data() const { return characters_; }
private:
    Char* characters_;
};

// The first word is a buffer the framework's constructor allocates with bmw_malloc. The libraries export no
// destructor: BMW's own libAppFramework frees that buffer itself after using a temporary Parcel, so this class does the
// same. Only a Parcel made here is destroyed here (the framework's own reach the handlers by reference); no copies, as
// two would free the same buffer.
class Parcel {
public:
    Parcel();
    explicit Parcel(bool value);
    ~Parcel() { if (storage_[0]) bmw_free(reinterpret_cast<void*>(static_cast<size_t>(storage_[0]))); }
    bool readBool(bool& value) const;
    bool readInt32(int& value) const;   // added by NBT Dash, 2026-12: the row of a pressed list entry
private:
    Parcel(const Parcel&);
    Parcel& operator=(const Parcel&);
    unsigned storage_[5];
};

// a callback as the framework stores it: the object, then a function called with that object
template<class Result, class Argument, class Unused1, class Unused2, class Unused3> struct Delegate {
    void* object;
    Result (*function)(void* object, Argument argument);
};
typedef Delegate<bool, const Parcel&, void, void, void> FocusHandler;
typedef Delegate<bool, const BasicString<unsigned short>&, void, void, void> CdsDelegate;

class ImageID {
public:
    explicit ImageID(unsigned id);
private:
    unsigned words_[2];
};

// work the framework runs later on the page's own thread (PluginApp::post)
class Runnable {
public:
    virtual ~Runnable() {}
    virtual void run() = 0;
};

class PluginApp {
public:
    PluginApp(IDispatcher& dispatcher, BasicString<char> name, const Bundle& parameters, const Bundle& configuration);
    ~PluginApp();
    bool start();
    void stop();
    void post(Runnable* work, unsigned delay_ms);
    void addHandler(unsigned component, unsigned event, const FocusHandler& handler);
    void addHandler(unsigned action, const FocusHandler& handler);
    void triggerEvent(unsigned event);
    void triggerEvent(unsigned event, const Parcel& argument);
    void setProperty(unsigned component, unsigned property, const Parcel& value);
    bool updateModel(unsigned model, const ImageID& image);
    bool updateModel(unsigned model, const char* text);
    bool updateModel(unsigned model, bool value);   // a checkbox's tick (myNBT-iD4-Apps 1.3.3's units settings)
    bool updateModel(unsigned model, const BasicString<unsigned short>& text);
    bool updateModel(unsigned model, const DataTableBase& table);   // a list's rows (added by NBT Dash, 2026-12)
    void cdsGetPropertyAsync(BasicString<char>& property, const CdsDelegate& handler);
    void cdsAddPropertyChangedEventHandler(BasicString<char>& property, unsigned interval_ms,
                                           const CdsDelegate& handler);
    void cdsRemovePropertyChangedEventHandler(BasicString<char>& property);
private:
    // room for the framework's own members, larger than the base class needs
    unsigned framework_[1024];
};
}
#endif
