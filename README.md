### Night Time System

*System description*
- This is supposed to be best possible night time enforcer. It is or will become high consequence and habit forming
- Multiple light sensor modules are placed around the house, and 1 main module is in your bedroom.

- The user should be in bed with all lights off at their chosen time, they push an attached button to signal this. 
    - If the button hasn't been pushed by the chosen time then main module will ping the light sensors around the house on if they see light. It also dings once to signal the countdown has started. it does this every 15 minutes for 30 minutes (so twice). If they see light it implies the user is still up, so it blasts a siren for a few seconds, a spends $5 from a isolated fund the user funds on something the user absolutly hates, something they'll lay in bed thinking about. this could be an "anti-charity" / "anti-donation".
    - If the user does click the button then 10 minutes later then main module will ping the light sensors like previously described and do the same action. it does this 1 time.
    
- modules are powered by a usb cable connected to an outlet
- Each light sensor runs a tiny web server. Main module sends get requests to each (unless you have a better design for this)
- Main module knows the time by a ntp time sync. So it asks the server what time is it.
- The error light only comes on for system errors and it blinks. It doesn't come on with the buzzer

*light sensor module*
- Light sensor: WWZMDiB 5MM LDR Light Sensor 5516 Photoresistor LM393 3 Pin 3.3-5V
- Wifi chip: Hosyond D1 Mini NodeMcu ESP8266 ESP-12F Wifi Module
- Error light: 3mm or 5mm LED Diode (I have both)
- breadboard

*main module*
- breadboard
- Wifi chip: Hosyond D1 Mini NodeMcu ESP8266 ESP-12F Wifi Module
- Speaker: SFM-27 DC 3-24V Alarm Siren Electronic Piezo Active Buzzer
- error light: 3mm or 5mm LED Diode (I have both)
- screw terminal button that I'm using 22 gauge 2 conductor electrical wire for that goes from the board to the button

*Additional Tech*
- Plug distraction devices like the tv or monitors into kasa smart plugs to turn them off 20 minutes before bed
- Use a smart light bulb to slowly dim the hour before bed

### Alarm Clock System

*System Description*
- An alarm goes off from a module mounted above your headboard. You have a time limit to get up and press buttons in both corners of your bedroom. If you fail, a well secured servo motor tips a small cup of water on your mattress. This is a huge pain to deal clean, but it's far enough away from you that you can't get wet so you can sleep knowing it's turned on. If you succeed, a x-minute countdown starts. You have to walk outside and somewhere reasonably far away (around the side of your house) to press a 3rd button connected to wifi. Fail that, and it texts your friends calling you out (or can do other shame actions). Succeed, and more servo motors activate and they turn on your Keurig and brew a cup of coffee or tea.


Bedroom module
- mp3 player: ESP8266 NodeMCU 
- clock: DS3231 RTC module + CR2032 battery
- speaker: DFPlayer Mini + small speaker + micro SD card
- water tipper: SG90 servo
- 2x screw terminal buttons (22 awg wire going from breadboard to button)
    - or you can make wifi modules or something else. this wire is really thin and cheap so you can wrap it around the room underneath things
- breadboard

Kureg
- Keurig lid: MG90S servo
- Keurig brew button: SG90 servo

Outside button
- IP65 water proof push button (for outside)
- Weatherproof outdoor project box
- Silicone sealant
- breadboard
- battery system