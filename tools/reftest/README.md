# reftest: does the JNI layer leave references behind?

Calls the callbacks the core uses, many times on one thread that stays in
native code, as `carrier_run()` does, then counts the local references of that
thread. No network, no identity, nothing installed: it runs from
`/data/local/tmp` on a phone or emulator (arm64).

    ./run.sh <directory with the .so files of the AAR> [rounds]     # ADB=... for a special adb

The count must not grow with the rounds. 6.0.5-beagle12 leaves two references
per message (feedback#267).

Measured on a Nexus 6P (Android 8.1), 2026-12-24:

| | references left | per message at the end |
|---|---|---|
| 6.0.5-beagle12, 5,000 messages | 10,002 | 60 us |
| 6.0.5-beagle12, 20,000 messages | 40,002 | 252 us |
| fixed, 100,000 messages | 2 | 14 us |
| 6.0.5-beagle12, every callback 2,000 times | 34,002 | |
| fixed, every callback 10,000 times | 2 | |

The 2 are the test's own.
