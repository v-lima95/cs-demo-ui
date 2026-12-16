#include "library.h"

#include "log.h"

#include <dlfcn.h>

void* GetLibAddress(void* lib, const char* name) {
    return dlsym(lib, name);
}

char* GetLastErrorString() {
    return dlerror();
}

void* LoadLib(const char* path) {
    return dlopen(path, RTLD_NOW);
}

void* GetLoadedLibInterface(const char* libName, const char* interfaceName, bool logFailures) {
    void* lib = dlopen(libName, RTLD_NOW | RTLD_NOLOAD);
    if (lib == NULL) {
        if (logFailures) {
            Log("Lib %s not loaded", libName);
        }
        return NULL;
    }

    CreateInterfaceFn createInterface = (CreateInterfaceFn)GetLibAddress(lib, "CreateInterface");
    if (createInterface == NULL) {
        if (logFailures) {
            Log("CreateInterface not found in %s", libName);
        }
        return NULL;
    }

    void* result = createInterface(interfaceName, NULL);
    if (result == NULL && logFailures) {
        Log("Interface %s not found in %s", interfaceName, libName);
    }

    return result;
}

void* FindInterface(const char* libName, const char* interfaceName, CreateInterfaceFn factory) {
    void* result = GetLoadedLibInterface(libName, interfaceName, false);
    if (result != NULL) {
        return result;
    }

    return factory != NULL ? factory(interfaceName, NULL) : NULL;
}
