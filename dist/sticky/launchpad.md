# Agent Jam for Claude Code

Agent Jam for Claude Code, by ALXV Labs, on Seeed Studio's reTerminal Sticky (V1.0 or V2.0, one image): your Claude Code sessions and sub-agents, your plan's usage, and Claude's permission requests and questions to answer on the e-paper screen — over the USB-C cable, or over Wi-Fi once paired — with Claude's mascot and its 8-bit sounds. It needs the agent bridge, a Claude Code plugin, on your Mac: [alxv2016/alxvlabs-agent-bridge](https://github.com/alxv2016/alxvlabs-agent-bridge).

Use Chrome or Edge on a computer: the page talks to the reTerminal Sticky over Web Serial. Click Connect, pick the reTerminal Sticky's port, the WCH one (`cu.wchusbserial…` on a Mac), and wait for it to restart into Agent Jam. Its USB-C goes through a WCH CH343P USB-serial chip; if no port appears, install WCH's CH34x driver.

This one-click flash erases the whole reTerminal Sticky first: its Wi-Fi network and password, the bridge's pairing and its settings (Sound, Invert screen, Auto sleep, the time zone) go, so set up Wi-Fi and pair with the bridge again after. To update and keep them, write the three files on Launchpad's DIY page, which erases nothing: [the steps](https://github.com/alxv2016/agent-jam-sticky/blob/main/dist/README.md).

Version dffbf43, ESP-IDF v6.1.1.
