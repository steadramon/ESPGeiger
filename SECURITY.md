# Security Policy

## Reporting a problem

Please don't open a public issue for a security problem. Use
[Report a vulnerability](https://github.com/steadramon/ESPGeiger/security/advisories/new)
on GitHub, which only the maintainer sees.

Include:
- the version and build, for example v0.15.0 esp32_pulse
- what an attacker can do, and from where (same network, WiFi range, a server the device talks to)
- steps or a script to reproduce it
- the crash details, if it crashes

ESPGeiger is a one-person project, so a reply can take a few days. Please give me
time to get a fix out before you publish. You'll be credited in the release notes
unless you'd rather not be.

Test on your own devices only, not other people's stations or the live
espgeiger.com servers.

## Supported versions

Only the latest release gets fixes. See [Updating](https://docs.espgeiger.com/install/ota).

## Known limits

ESPGeiger is made for a trusted local network and should not be port-forwarded.
Plain HTTP, uploaded firmware not being checked for who made it and access by
someone holding the device are known. The full list is in
[Network and security](https://docs.espgeiger.com/install/setup#network-and-security).
