# Homelab status

Last observed deployment: December 5–6, 2026 (December 6 UTC in the server logs). This is a handoff from the project conversation and checked-in source, not a fresh inspection of production. See [HANDOFF.md](HANDOFF.md) for operating and migration instructions.

## Purpose and infrastructure

The homelab runs the personal Mini TV show: an authenticated photo catalogue and slideshow, with a web control room and two physical ESP32 CYD displays. Uploading, deleting or rearranging photos on the website changes the shared catalogue consumed by both displays. One TV is on the home LAN and the other is at a different house. Both use the public HTTPS endpoint, with separate device credentials.

| Component | Last known configuration |
| --- | --- |
| Physical host | Always-on Proxmox VE node; Intel Core i5-4570, 16 GB RAM; originally PVE 9.1.4, 100 GB `local` and approximately 362 GB `local-lvm` |
| VM | Proxmox VM **101**, Ubuntu Server (26.04.1 LTS was shown during installation), SSH access and QEMU Guest Agent |
| Deployment root | `/opt/mini-tv` inside the Ubuntu VM |
| Portal | Compose service `portal`, container `mini-tv-portal`, image **`mini-tv-portal:chantilly-black-1`** (rollback: `chantilly-1`); Python 3.13 base, Flask, Gunicorn and Pillow |
| Proxy | Compose service `web`, container `mini-tv-web`, image `nginx:1.30-alpine` in the last shown Compose file |
| Public access | Tailscale Funnel on HTTPS/443, forwarding to the VM's NGINX endpoint on port 8080; no purchased DNS domain was required |
| Devices | Home = `tv-local`; Away = `tv-remote`; separate Basic Auth identities, shared ordered photo catalogue |

Actual management IP addresses, machine DNS names and the personal Funnel URL are intentionally omitted from this public-capable repository. Obtain them from the Proxmox inventory, VM network configuration and `tailscale funnel status` on the VM.

## Last verified state

- The portal upgrade from `mini-tv-portal:2.2.0` to `mini-tv-portal:chantilly-1` was built on the VM, selected in Compose, and started successfully. NGINX configuration testing and reload passed.
- Chantilly Scrolls (bone-colored lace on walnut) now fills the side bars of newly uploaded vertical photos. The user verified the result on the portal. The one-off `restyle-portraits` command reported **45 existing portraits updated**. A photo/catalogue backup was made first. Detection uses centered solid-black side bars and is heuristic; some older images can be skipped. The border is part of the stored 320 × 240 PNG, not a TV overlay.
- Both device indicators were green in a portal screenshot. Green means a device checked in within 90 seconds; it does not by itself establish successful image download or display.
- The Away TV was reported to still show old borders. Its subsequent NGINX logs showed repeated successful `/device/next` responses (HTTP 200, 153,600 bytes) with changing cursors and a firmware user agent identifying 1.0.2. Changing cursors are consistent with the firmware accepting successive verified frames. Whether the exact same lace-converted portrait renders correctly on the physical Away TV remained unconfirmed.
- Firmware 1.0.2 was flashed via USB for both installations during earlier work. The Away TV had a corrected destination SSID and had subsequent successful server check-ins. The home/fallback Wi-Fi settings were temporarily disabled during troubleshooting; their final restoration was not recorded. Actual slide changes took roughly 10–23 seconds in observed use despite the five-second nominal interval.
- The portal source tests passed locally (17 tests including the lace conversion) before this release. The running private portal is personalized; the public repo has configurable generic branding. The live source and private development copy may differ from the public checkout.
- Ubuntu reported pending updates and a required restart in the last SSH-session screenshot. Current package/reboot state has not been checked.

- On 2026-12-25 the portal moved to `mini-tv-portal:chantilly-black-1` (black lace on charcoal). After a data backup, `restyle-portraits` converted 45 stored portraits; a comparison with the backup found no changed photo pixels. Backups are in the Ubuntu user's home directory only.

## Outstanding work, in priority order

1. Preserve the actual VM deployment and production data, including the Compose file, secrets and catalogue, in an encrypted backup before moving hosts. Verify restoration on the new setup.
2. Confirm the Away TV shows the same lace-converted portrait as the portal, and confirm both devices work from their intended networks after the move. If it fails, correlate the catalogue photo ID with the device download logs; see the handoff troubleshooting section.
3. Synchronize the current production code and private firmware configuration with a maintained private development copy. Do not overwrite personalized sources or credentials with the sanitized public checkout. The public checkout's lace changes were present locally at this handoff and should be preserved when transferring the repo.
4. Eliminate manual deployment steps: use SSH keys, versioned images, automated tests, backups for any data migrations, real portal readiness checks, and rollback to the previous working image. Start with a single-command deploy script, then optionally add a private GitHub Actions deployment over Tailscale. This automation was discussed but not implemented.
5. Make border styles a configurable portal feature if desired, so subsequent visual changes need no application rebuild. Retain originals where practical to support safe reprocessing.
6. Validate signed OTA updates and bootloader rollback on the physically accessible Home TV before deploying firmware unattended to the Away TV. Add a tested recovery path for destination Wi-Fi changes. OTA support exists in code but a successful physical OTA and rollback have not been established in this chat.
7. Review Ubuntu security updates, scheduled reboots, Proxmox host maintenance, Tailscale access policy, and backups. Rotate any credentials previously exposed in screenshots; verify the corresponding device configuration before revoking old device credentials.
