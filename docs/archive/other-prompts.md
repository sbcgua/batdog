# Other prompts drafts

## Docs

let's make an order in docs

- separate history of development into HISTORY.md
- README - used facing docs. It should contain overview of the project, how to setup it, how to use it, how to setup development environment. All that a user would need or a as starting point for a developer. How to use scripts. Remove phases and current status and infromation about the progress.
- NOTES - architercture durable notes. For an agent or a developer who comes which deep specific questions.
- document API

## Plan shift

Let's revise the plan.

For now I would switch to finetuning the solution on the existing hardware.

So, as the next phase, I'd like to finetue the UI/UX. Let's facilitate this by adding a nodejs dev server that pretends to be the device and can be used to serve  the same pages a the device will serve. The server should be ideally one file, no deps. It should "expose" 4 batteries: 1 idle 100% charge, 1 idle 50%, 1 discharging 80% and 1 charging 30% - to have some variaty. The server should not have any persistance, all batteries are disconnected on the re-run. The idea is to play with the UI/UX of the pages and finetune them, instead of flashing the device everytime. Prepare this plan point so that I can use another agent to work on this interactively.

After that, I'd probably switch to "Authenticated OTA after core monitoring" unless you see any obstacles. To have this feature onboard for later changes. Here is a question by the way: how this will simplify the development flow? Will we still need connection to COM, or it can be already done remotely?

Then after, let's do the "periodic monitoring and MQTT". And let's discuss this. How it should look like? The periodic monitoring should probably poll the batteries once per 5-10 min (should be configurable via the page), display the "last check" on the page, be tolerant to failures with some of batteries. The MQTT is a question - what would it simplify? At this very moment I don't clearly see the application. The idea is that I can: A) check the status remotely (but the page covers that) B) potentially integrate in Home assistant (but I don't have existing installation now and also I wonder if MQTT is the best way to integrate if both HA and the device are in the same local network).

Regarding the hardware - let's leave this part to the end. In the meantime, I've got the M5Stamp C3 physically. So, this is one option to continue (skipping the Pico). Another option I consider is LILYGO T-Display. The idea is to display quick stats of the connected batteries on the button click. I haven't decide yet, let's pospone this to the very end. Maybe we will implement both (and maybe also the Pico, though it will not be the main plan anymore).

===

offline mark
Discharge session (includes idle)
NTP to UI ??
mDNS
Review card values
refactoring?
docs: API
