# Original project request

> Archived request. Hardware choices, suggested paths and permissions reflect the initial discussion. See the [initial plan](INITIAL-PLAN.md) and [current setup guide](../SETUP.md).

I want you to create a firmware for esp32 to monitor redodo bluetooth batteries (12.8v, 100Ah, RG24 model). Before starting let's discuss the design and create the plan.

Functional requirement:

- the firmware should expose simple HTTP server, that:
  - shows the overview, listing connected batteries with their charge state
  - the charge state should ideally be showed on load, but if polling the batteries takes time, it could be a button "Refresh" that polls the batteries and update charge states on the page
  - there should be an option to add a new battery
  - clicking on the connected batteries should show all available attributes
  - the pages can be either separate or single page app - what's easier to implement
- The initial version of the firmware should have only the page, however there is a future plan to poll the connected batteries periodically and send updates to the MQTT server. So the architecture of the server should be ready for this.

1) Hardware: I have ESP32 TTGO T8 v1.8 board. It has usb port so it is convenient to test things there - this would be the first board. However, then the formware will be flashed to M5Stack Stamp Pico v1.0 (which supposedly has the same chip - please check). Potentially, I might then flash it to M5Stack C3 - however I don't have this chip phisically yet, so it is in future, can be a next stage, just let me know if this will require some rework.

2) Software: Let's discuss what fits the task better: micropython or C++. One of the nice to have features would be to be able to update the firmware over the air. However, if implemented, this feature must be protected with some kind of password.

3) Development environment. Also suggest what dev environment would be more efficient. You're current in Windows 11. Options are: use Arduino IDE, Use platform IO, use ESP IDF installation on this machine or in a docker container. Let's discuss this as nothing of that is installed right now. My preference would be to keep the dev environment easily recreatable.

Other notes:

- ESP32 TTGO T8 v1.8 is now connected to COM4
- I would like that as the first stage of the plan would be some kind of quick test to flash something like ping/pong on the ESP32 and test if you can read the serial for debug
- In general, the debug output on serial should be infromative and clear, to see the state and issues
- I also do have a couple of redodo batteries nearby, so we can test the connection quickly (however, when we come to that, suggest how to initiate the connection with them properly)
- document the results in README.md for user facing docs and `docs/NOTES.md` for durable architecture notes
- the app should support at least 10 batteries (although now just 5 are available)
- the pages will be oped with iphone and with a regular laptop browser
- the device will live in a home network, so the pages should not be protected by passwords (except the OTA update)

Anyway let's discuss and plan this first. Ask me any additional questions until we reach the common understanding. The result of the final deisgn and decisions should be saved as `docs/PLAN.md`.
