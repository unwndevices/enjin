#include "../../include/enjin2/scripting/lua_platform.hpp"
#include "../../include/enjin2/core/psram.h"
#include <cstring>

#ifdef VCV_RACK
    #include <fstream>
#endif

#ifdef ESP32
    #include "esp_system.h"
    #include "esp_heap_caps.h"
    #include "esp_spiffs.h"
    #include "esp_vfs.h"
#endif

namespace enjin2 {

//==============================================================================
// LuaPlatform Implementation
//==============================================================================

lua_State* LuaPlatform::createState(lua_Alloc allocator, void* ud) {
#ifdef VCV_RACK
    // Desktop: Use standard Lua state creation
    if (allocator) {
        return lua_newstate(allocator, ud);
    } else {
        return luaL_newstate();
    }
    
#elif defined(ESP32)
    // ESP32: keep the Lua heap in PSRAM. Internal DMA-capable memory is shared
    // by FreeRTOS, BLE, TinyUSB and display DMA, and a VM reset otherwise has
    // too little contiguous headroom once those subsystems are running.
    if (!allocator) {
        allocator = [](void* ud, void* ptr, size_t osize, size_t nsize) -> void* {
            if (nsize == 0) {
                psramFree(ptr);
                return nullptr;
            }
            return ptr ? psramRealloc(ptr, nsize) : psramAlloc(nsize);
        };
    }
    
    lua_State* L = lua_newstate(allocator, ud);
    if (L) {
        configureESP32Memory(L);
    }
    return L;
#endif
}

void LuaPlatform::openLibraries(lua_State* L) {
    if (!L) return;
    
#ifdef VCV_RACK
    openDesktopLibraries(L);
#elif defined(ESP32)
    openEmbeddedLibraries(L);
#endif
    
    // Configure security restrictions after opening libraries
    configureSecurityRestrictions(L);
}

void LuaPlatform::configureSecurityRestrictions(lua_State* L) {
    if (!L) return;

    // One sandbox on every platform (Tomodachi ADR-0012, #251): a script runs
    // the same on the desktop/web build as on the device, so nothing it can
    // reach differs by host. No file or OS access, no debug library, no module
    // system: the host installs whatever module loader it allows (Tomodachi's
    // applet-scoped `require`).
    for (const char* name : LuaPlatformConfig::SANDBOXED_GLOBALS) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
}

size_t LuaPlatform::getMemoryUsage(lua_State* L) {
    if (!L) return 0;
    
#ifdef VCV_RACK
    // Desktop: Use Lua's built-in memory reporting
    return lua_gc(L, LUA_GCCOUNT, 0) * 1024 + lua_gc(L, LUA_GCCOUNTB, 0);
    
#elif defined(ESP32)
    // ESP32: Combine Lua memory with ESP32 heap info
    size_t lua_memory = lua_gc(L, LUA_GCCOUNT, 0) * 1024 + lua_gc(L, LUA_GCCOUNTB, 0);
    
    // Add ESP32 heap information for debugging
    multi_heap_info_t info;
    heap_caps_get_info(&info, MALLOC_CAP_8BIT);
    
    // Return Lua memory usage (ESP32 heap info available separately)
    return lua_memory;
#endif
}

void LuaPlatform::tuneGarbageCollector(lua_State* L) {
    if (!L) return;

    // The collector runs in slices, the same on every host (Tomodachi #693):
    // no frame pays for a whole collection. Lua 5.4's incremental step does
    // (2^stepsize / 16) * stepmul units of work (about one table slot or one
    // swept object each) and runs every 2^stepsize bytes allocated; its
    // default (stepsize 13, 8 KB) with stepmul 400 covered a whole cycle over
    // the applets' 130 to 500 KB heaps, and the device paid it in one frame
    // (Grid 35 ms, Lira 18, Marble Maze 10: the #684 profile).
    //
    // - stepsize 9: a step every 512 bytes allocated, of 512 units of work
    //   (well under 1 ms on the device over Grid's heap, where a whole cycle
    //   is about 30k units and took 35 ms).
    // - stepmul 16: the collector's speed against allocation, one unit a
    //   byte, so a frame pays for what it allocates: Grid's 0.4 to 1 KB a
    //   frame, a cycle over 40 to 50 frames instead of one. The slower the
    //   collector, the more the heap grows during a cycle: 3 to 4 % past the
    //   pause's threshold over the shipped applets (host runs of Grid, Lira
    //   and Marble Maze).
    // - pause 120: a cycle starts when the heap is 1.2x what the last one left,
    //   as before.
    // The indivisible parts (the atomic phase, one table's traversal) are
    // under 1 % of a cycle over those applets' heaps.
    int pause = 120;
#ifdef ESP32
    // Little left in the 8-bit heaps (the Lua heap is in PSRAM): collect
    // without a pause, still in slices.
    if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < 100 * 1024) pause = 100;
#endif
    lua_gc(L, LUA_GCINC, pause, 16, 9);
}

//==============================================================================
// Platform-specific Library Management
//==============================================================================

#ifdef VCV_RACK
void LuaPlatform::openDesktopLibraries(lua_State* L) {
    // Desktop: Open all standard libraries
    luaL_openlibs(L);
}
#endif

#ifdef ESP32
void LuaPlatform::openEmbeddedLibraries(lua_State* L) {
    // Open all standard Lua libraries; configureSecurityRestrictions() then
    // removes the sandboxed ones (LuaPlatformConfig::SANDBOXED_GLOBALS).
    luaL_openlibs(L);
}

void LuaPlatform::configureESP32Memory(lua_State* L) {
    // Configure Lua for ESP32 memory constraints
    
    // Set reasonable stack size limit
    lua_checkstack(L, LuaPlatformConfig::STACK_SIZE / 8);  // Rough estimate
    
    // Configure GC for ESP32
    tuneGarbageCollector(L);
}
#endif

//==============================================================================
// LuaFileSystem Implementation
//==============================================================================

bool LuaFileSystem::isFileIOSupported() {
    return LuaPlatformConfig::ENABLE_FILE_IO;
}

bool LuaFileSystem::readScriptFile(const std::string& filename, std::string& content) {
#ifdef VCV_RACK
    return readDesktopFile(filename, content);
#elif defined(ESP32)
    return readESP32File(filename, content);
#else
    return false;
#endif
}

std::vector<std::string> LuaFileSystem::listScriptFiles(const std::string& path) {
    std::vector<std::string> files;
    
    if (!isFileIOSupported()) {
        return files;
    }
    
#ifdef VCV_RACK
    // Desktop implementation would use standard filesystem APIs
    // For now, return empty vector - implement as needed
    
#elif defined(ESP32)
    // ESP32 SPIFFS implementation
    // For now, return empty vector - implement as needed
#endif
    
    return files;
}

//==============================================================================
// Platform-specific File I/O
//==============================================================================

#ifdef VCV_RACK
bool LuaFileSystem::readDesktopFile(const std::string& filename, std::string& content) {
    std::ifstream file(filename);
    if (!file.is_open()) {
        return false;
    }
    
    content.assign((std::istreambuf_iterator<char>(file)),
                   std::istreambuf_iterator<char>());
    file.close();
    return true;
}
#endif

#ifdef ESP32
bool LuaFileSystem::readESP32File(const std::string& filename, std::string& content) {
    // ESP32 SPIFFS/LittleFS implementation
    FILE* file = fopen(filename.c_str(), "r");
    if (!file) {
        return false;
    }
    
    // Get file size
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    if (size <= 0) {
        fclose(file);
        return false;
    }
    
    // Read file content
    content.resize(size);
    size_t bytes_read = fread(&content[0], 1, size, file);
    fclose(file);
    
    if (bytes_read != static_cast<size_t>(size)) {
        content.clear();
        return false;
    }
    
    return true;
}
#endif

} // namespace enjin2
