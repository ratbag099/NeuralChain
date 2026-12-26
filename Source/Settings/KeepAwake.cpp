#include "Settings/KeepAwake.h"

#ifdef _WIN32
 // no JUCE header here: its names and the ones of windows.h do not mix
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>

void KeepAwake::set (bool on)
{
    ::SetThreadExecutionState (on ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) : ES_CONTINUOUS);
}

#else
 #include "Common.h"

void KeepAwake::set (bool on)
{
    Desktop::getInstance().setScreenSaverEnabled (! on);
}
#endif
