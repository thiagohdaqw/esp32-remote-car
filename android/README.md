# Car Remote

Android app that drives the ESP32 car in this repository over Bluetooth Classic (serial port, SPP).

## Build and install

Flash the car first (`idf.py flash` in the folder above). Then, with USB debugging enabled on the phone:

```bash
cd android
./gradlew assembleDebug
~/Android/Sdk/platform-tools/adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Without a cable, copy the APK to the phone and open it (allow installing unknown apps).

## Use

1. Turn the car on. **Lift the wheels off the ground for the first test.**
2. Tap **Connect**. The first time, the app finds **ESP32 Car** and asks to pair: accept.
3. Drive with the left slider (up is forward) and steer with the right one. The further
   from the middle, the faster or sharper. Both can be used together.

The sliders spring back to the middle. The car stops when you release them, leave the app or lose the connection.

If it is not found, press reset on the car: it sleeps after 3 minutes without a
controller or phone.

**Logs** shows the app's latest events between the sliders: searching, connecting, errors and
each new command sent. They are also in `adb logcat -s CarRemote`.

## Protocol

The app sends `drive,steer\n` every 50 ms, both from -100 to 100 (positive is forward and right).
The car stops after 500 ms without a command.
