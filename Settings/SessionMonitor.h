#pragma once
#include "Common.h"

/** Detects sessions that ended without a clean shutdown and keeps the data needed to diagnose them.

    This is the safety net behind CrashHandler: it also covers crashes where no handler can run
    (stack overflow, the process being killed, a plugin replacing the exception filter).

      begin()  - call first thing at startup, BEFORE the new log file is created.
                 If a lock file from the previous run is still there, that run did not exit cleanly:
                 if the crash handler wrote a report we point to it, otherwise we write unclean_*.txt
                 containing the last heartbeat and the tail of the previous log.
      end()    - call on clean shutdown (removes the lock file).
      writeHeartbeat() - call every few seconds with a description of the current state. */
namespace SessionMonitor
{
    /** Returns a user-facing message if the previous session did not end cleanly, else an empty string. */
    String begin();
    void end();
    void writeHeartbeat (const String&);

    /** The message returned by begin(); shown in the UI once the window exists. */
    const String& getPreviousSessionMessage();
}
