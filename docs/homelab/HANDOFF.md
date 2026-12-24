# Homelab handoff and operations

Read [STATUS.md](STATUS.md) for the last known live state. This document records the existing deployment layout and how to operate or migrate it. Commands containing angle-bracket placeholders must be filled in privately. Do not store the completed private settings or actual management addresses in Git.

## Architecture and ports

```mermaid
flowchart LR
    B[Browser / control room] -->|HTTPS 443| F[Tailscale Funnel]
    H[Home CYD] -->|HTTPS 443| F
    R[Away CYD] -->|HTTPS 443| F
    F -->|VM port 8080| N[NGINX web container :80]
    N -->|Private Docker network :8000| P[Flask / Gunicorn portal]
    P --> D[(Persistent photos and catalogue)]
    P --> O[(Private signed firmware files)]
```

Everything server-side runs in Ubuntu VM 101 on the Proxmox node. Tailscale runs on the VM. The portal creates and serves frames; the ESP32s fetch them independently, display them and retain an offline snapshot. The enclosure is physical hardware only. No cloud photo storage, SD card or TV-side Tailscale client is required.

| Port | Service / access |
| --- | --- |
| TCP 8006 | Proxmox management UI on the physical host; management access only |
| TCP 22 | Ubuntu VM OpenSSH for administration and SCP; keep private |
| TCP 443 | Public Tailscale Funnel HTTPS endpoint for the web portal and devices |
| TCP 8080 | VM host port published by Compose to NGINX container port 80 (`8080:80` was shown in production). Verify bind scope/firewall when migrating. Use HTTPS for authenticated traffic. |
| TCP 8000 | Gunicorn inside the portal container and private Docker network; never publish this directly. The app trusts authenticated proxy headers. |

The existing setup uses a single NGINX server block and Funnel HTTPS termination. Do not expose SSH, Proxmox management, or the private Flask port through Funnel/router port forwarding. NGINX verifies the device's Basic Auth identity, replaces `X-Mini-TV-User` with that identity, and strips the upstream Authorization header. Browser login uses a separate portal password and Flask session/CSRF protection.

## Paths and configuration

| Location | Purpose |
| --- | --- |
| `/opt/mini-tv/app/compose.yaml` | Live Compose definition (`portal` and `web`); portal ran with UID:GID `1000:1000`, restart `unless-stopped`, port 8000 exposed internally, and `no-new-privileges` |
| `/opt/mini-tv/app/portal/` | Live build context: `app.py`, `Dockerfile`, `requirements.txt`, `templates/` and `static/` (including `chantilly-scrolls.png`) |
| `/opt/mini-tv/app/config/default.conf` | Active NGINX server block; compare with repo `homelab/portal/nginx-default.conf` |
| `/opt/mini-tv/app/secrets/portal.env` | Private runtime env file loaded by Compose; contains `PORTAL_SECRET_KEY`, `ADMIN_PASSWORD_HASH`, `DEVICE_HEARTBEATS_ENABLED=true`, and possibly branding/path variables |
| `/opt/mini-tv/app/secrets/htpasswd` | Expected host-side NGINX password-hash file; verify actual mount in Compose. Container reads `/etc/nginx/secrets/htpasswd`. Separate `tv-local` and `tv-remote` accounts. |
| `/opt/mini-tv/data/public/images/` | Persistent photo directory, mounted at `/data` in portal and served through authenticated NGINX `/images/`. Contains `playlist.json`, `<photo-id>.png`, `current.png`, `.devices.json` and lock state. |
| `/opt/mini-tv/data/private/firmware/` | Private per-device OTA release directories, mounted read-only at `/firmware` in portal. Never place these under NGINX's public image root. |
| Ubuntu user's home directory | Historical source/Compose/photo backups and uploaded `chantilly-scrolls-update.tar.gz`; exact filenames have timestamps |

The live photo mount is `data/public/images`, not the generic `data/photos` example in the top-level README. The catalogue stores resized 320 × 240 PNGs, not full-resolution originals. `current.png` is a compatibility copy of the first catalogue image. The `playlist.json` revision changes on catalogue edits. Preserve IDs, ordering and dotfiles when migrating.

### Private configuration and credentials

Passwords and key values are deliberately absent. The Ubuntu SSH account password is stored in Bitwarden and was reset through the Proxmox QEMU Guest Agent during the border deployment. Separate Bitwarden entries existed for the portal administrator and the two device accounts. Check the vault for the current credentials. Keep Proxmox and Tailscale administrator access available for recovery.

The Windows private project copy is a sibling directory named `mini-tv-private` under the original `Documents/Codex` workspace (renamed from an earlier pre-public-release backup). It contains personalized branding and embedded photo source plus:

- `firmware/include/secrets.h`: home and destination Wi-Fi settings, server hostname, device password fields. `TV_SERVER_PASSWORD` is the remote device password and `TV_LOCAL_SERVER_PASSWORD` is its home counterpart in the private home-target configuration.
- `firmware/keys/ota-private.pem`: existing OTA signing private key. Preserve this in encrypted offline/private storage; do not place it on the server, in a public repository or in CI logs.
- `firmware/include/ota_public_key.h`: matching verification key compiled into the devices. Keep the existing signing identity for updates to already-flashed units.
- `firmware/releases/` and compiled `.pio/` binaries: may contain Wi-Fi and device credentials. Treat as private release material. Personal originals and `photo_rgb565.h` are also private.

The public repository has example credentials, generic branding, and compile-only configurations. The `.gitignore` excludes secrets and many generated files. It is not a substitute for checking staged files. The private project has `cyd_st7789_home` for the Home TV and `cyd_st7789` for the Away TV; confirm the private version before building. The public checkout may not have the home-specific target or the personal customization.

## Routine administration

Open Windows PowerShell and connect with `ssh <ubuntu-user>@<vm-lan-ip>`. Use the VM's current address from Proxmox or the router. Once the SSH shell is open, run Linux commands there:

```bash
cd /opt/mini-tv/app
docker compose ps
docker compose config --images
docker compose logs --tail 100 portal web
tailscale status
tailscale funnel status
```

Do not share unrestricted Compose config output or environment dumps; they can include credentials. `docker compose config --quiet` validates without printing the rendered environment.

Restart the portal or proxy when required:

```bash
cd /opt/mini-tv/app
docker compose restart portal
docker compose exec web nginx -t && docker compose exec web nginx -s reload
```

After recreating the portal container, reload NGINX so its upstream address is refreshed. A running VM can be configured to start on boot in Proxmox; check that and the Tailscale service at migration. Compose's existing `unless-stopped` policies bring the containers back with Docker unless they were explicitly stopped.

To recover a forgotten Ubuntu password, log into the Proxmox node's **Shell** as an authorized administrator (not the VM Console) and, if the guest agent is available, use:

```bash
qm guest cmd 101 ping
qm guest passwd 101 <ubuntu-user>
```

Use a new generated password at the interactive prompt and update the vault. If VM ID changes during migration, substitute the new ID. The prior password reset succeeded without reinstalling Ubuntu.

## Deploy a portal update

The last release used a source patch and static artwork transfer because the public repo and private deployed source have different branding. For future deployments, compare the installed source to the intended version and transfer only reviewed source/assets or a complete matching **private** build context. A package can be copied with PowerShell `scp <local-package> <ubuntu-user>@<vm-lan-ip>:`. No secrets or firmware binaries belong in a portal source archive. The local `firmware/tools/package_server.py` builds a source-only archive; its hard-coded 2.2.0 filename is historical and does not identify the currently deployed lace build.

Before replacing files, back up the current source and Compose configuration. Before any photo migration, also back up the catalogue and images. Pause catalogue edits during backup/migration. These example commands create private archives on the VM; copy them to encrypted storage off the VM as well.

```bash
cd /opt/mini-tv/app
umask 077
tar -czf "$HOME/mini-tv-app-before-$(date +%Y%m%d-%H%M%S).tar.gz" -C /opt/mini-tv app
tar -czf "$HOME/mini-tv-data-before-$(date +%Y%m%d-%H%M%S).tar.gz" -C /opt/mini-tv data
```

The app backup includes secrets and the data backup includes personal photos and potentially credential-bearing firmware. Protect both archives. Preserve data consistency by stopping catalogue writes while capturing them.

1. Stage the intended changes. For a patch use `git apply --check <patch>` from `/opt/mini-tv/app/portal` before `git apply <patch>`. Include new required static assets. Choose a fresh image tag for each release.
2. Build, then update only the `portal.image` field in the live Compose file to the new tag. Leave persistent mounts, account IDs, private env references, and proxy settings intact unless the release specifically requires changes.

   ```bash
   cd /opt/mini-tv/app
   docker build -t mini-tv-portal:<new-tag> ./portal
   docker compose config --quiet
   docker compose up -d --no-deps portal
   docker compose exec web nginx -t && docker compose exec web nginx -s reload
   docker compose ps
   ```

3. Check the actual `/admin/` login/portal over HTTPS, upload a disposable test photo, and verify at least one physical TV fetches it. `/health` at the NGINX edge returns a static success response even if Flask is unavailable; it alone is insufficient. Check logs for errors.
4. For rollback, restore the previous Compose image reference and recreate the portal, then test/reload NGINX again. Keep the previous image. If the release altered persistent images or catalogue data, reverting the image alone does not undo those modifications. Restore a data backup only after preserving any newer changes and assessing the data loss impact.

The Chantilly conversion was a separate one-time data operation after deployment of `chantilly-1`. It should only be run after a fresh data backup and in a portal build containing the command:

```bash
docker compose exec portal python -m flask --app app restyle-portraits
```

It fills detectable black side bars in legacy centered vertical images and refreshes the compatibility photo. The original run updated 45 images. New portrait uploads are handled automatically by `process_image()`. The command also replaces the old brown Chantilly border with the black-on-charcoal one, without changing the photo; that needs one more run after the black lace build is deployed. Pictures with nonstandard padding or ambiguous black edges may need manual re-upload from originals. Changing the embedded startup image requires a separate firmware change.

## Device protocol and troubleshooting

The public Funnel URL ends in `.ts.net`; use its actual value from `tailscale funnel status`. The control room is `/admin/`. The browser's slideshow and each TV have independent cursors, so the displays are not frame-synchronized.

- `POST /device/heartbeat` updates last-seen every ~30 seconds. The portal marks a device online if it checked in within 90 seconds.
- `GET /device/next?after=<photo-id>` returns the next 320 × 240 frame (153,600 bytes, big-endian RGB565) with `X-Photo-ID` and `X-Frame-SHA256`. The firmware verifies the complete frame, updates its cursor and renders it. 204 is normal for empty catalogue or a sole unchanged image. Polling is nominally five seconds, subject to network/TLS time.
- `GET /device/firmware/manifest.txt` and `GET /device/firmware/<sha256>.bin` are scoped to the authenticated device's private release directory.

To diagnose the Away TV, inspect the proxy access log:

```bash
cd /opt/mini-tv/app
docker compose logs --since 10m --tail 500 web | grep -F 'tv-remote' | grep -F '/device/next' | tail -n 8
```

HTTP 200 with 153600 bytes and advancing `after=` IDs is evidence of downloads and accepted frames; it does not prove a particular physical screen looks correct. HTTP 401 suggests missing or incorrect device authentication; 403/503 can indicate rejected identity or disabled device endpoints. No matching log entry is inconclusive if the log format omits identity. Check both heartbeat and frame requests, and the portal's stored PNG for the specific photo ID. Compare the same photo in the catalogue and on the device. Avoid exposing personal IPs or photo filenames when sharing logs.

The devices require 2.4 GHz Wi-Fi, compatible security (WPA2 was used), exact case-sensitive SSID/password, Internet access and valid HTTPS time/certificates. The remote firmware tries destination Wi-Fi first, then the configured home fallback. USB serial recovery works on the known-good desktop using the CH340 interface and 115200 baud; use `platformio device list` to find the actual COM port (historically COM3). Windows on ARM driver matching caused problems on the laptop; the earlier downloaded CH343 packages did not establish a usable CH340 COM port. Use the working desktop for recovery if necessary.

## Firmware release workflow

The device-side signed update mechanism already checks for releases approximately every ten minutes when online. Work privately with the existing signing key and the correct per-device PlatformIO target. Confirm the running release and hardware marker, increase the numeric version in `firmware/include/firmware_version.h`, build, and use the signing tool:

```text
python tools/release.py package --binary <built-firmware.bin> --device tv-remote --version <new-numeric-version>
```

Run from the private `firmware` directory. Use `tv-local` for the Home TV and its matching build environment. Upload the digest-named binary to `/opt/mini-tv/data/private/firmware/<device>/` first, then publish the signed `manifest.txt` last with an atomic rename in that directory. The manifest binds the device identity, hardware/partition layout, version, size and digest to the ECDSA P-256 signature. Do not initialize a replacement signing identity for deployed units. See [device protocol](../../homelab/portal/DEVICE_PROTOCOL.md) and [firmware deployment](../../firmware/DEPLOYMENT.md).

Test OTA/rollback with the Home TV and USB recovery available before relying on it at the remote location. The application includes rollback/self-test logic, but bootloader support and physical rollback behavior must be validated. OTA cannot rescue a device that cannot connect to any known network. Wi-Fi or TLS changes need special attention before releasing remotely.

## Moving to a new setup

1. Inventory the old VM (Compose services, mounts, container tags, Tailscale/Funnel status, firewall, running OS version and storage capacity). Back up VM 101 through Proxmox and export encrypted application/data backups. Securely record the current hostname/addresses separately.
2. Restore the VM or provision an Ubuntu VM with adequate storage, Docker Engine and Compose plugin, OpenSSH, Guest Agent and Tailscale. Prefer a VM restore for preserving the running configuration. If recreating from source, separately preserve the private production source, env/password files, all application data and the existing OTA identity.
3. Restore `/opt/mini-tv`, including the exact active Compose file, NGINX block, photo directory and private firmware tree. Ensure host UID/GID permissions match the configured portal account; do not loosen secret permissions to resolve mount issues. Rebuild or transfer the actual deployed image if it is not available from a registry. A generic public source checkout alone will not restore the personalized live portal.
4. Restore or re-establish Tailscale identity and Funnel deliberately. Avoid running two VMs with the same restored Tailscale identity simultaneously. Preserve the HTTPS hostname if possible, because the currently flashed TVs store it. If it must change, plan authenticated firmware updates while the old endpoint still works or arrange USB access to each device. Update any LAN address reservation and SSH client references for the new VM.
5. Start Compose, verify NGINX, verify authenticated HTTPS and both TV accounts, test new uploads/deletions/reordering with disposable photos, confirm existing lace portraits and firmware release access, and verify recovery after VM and TV restart. Keep the old deployment/backups until the new setup passes verification.

## Planned automation

The proposed next improvement is a one-command deployment using SSH keys and an explicit release tag: test source, stage it, build/pull the exact image, validate config, migrate data only when necessary, recreate the portal, reload proxy, test real application readiness, and on failure restore the previous image. A private GitHub Actions workflow can later build/test and publish an image, with a narrowly scoped Tailscale connection to deploy it. Keep personal source, data, compiled firmware credentials and the OTA signing key private. Avoid attaching a privileged runner to the public repo. This deployment pipeline is a recommendation, not installed infrastructure.

Separately, Ubuntu unattended security updates and scheduled maintenance reboots, Proxmox host maintenance, and encrypted backups should be checked on the replacement system. Add portal-selectable borders as a future feature if styling changes become frequent.
