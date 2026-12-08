# Security Policy

## Supported versions

Security fixes are applied to the latest hardware-tested stage on the `main` branch.

## Reporting a vulnerability

Do not publish credentials, private topic names, signed image URLs, device identifiers, or exploit details in a public issue. Use a private GitHub security advisory when available, or contact the repository owner privately.

A useful report includes:

- affected version or commit;
- impact;
- reproduction steps without real credentials;
- relevant serial output after sanitization;
- a proposed mitigation, when known.

## Secrets that must never be committed

- `SmartDoorbell/Secrets.h`;
- Wi-Fi SSID and password;
- private ntfy topic names;
- real device and channel identifiers;
- private IP addresses or network topology;
- photographs from the installation;
- unsanitized serial logs or API responses;
- the OTA signing private key (kept outside the repository, see `docs/OTA.md`);
- built firmware images, which embed `Secrets.h`;
- log lines sent to the function (`timbre_registros`), which can contain
  network details: they stay in the private backend.

`Secrets.example.h` must contain placeholders only.

## If a secret is committed

1. Revoke or rotate it immediately.
2. Remove it from the complete Git history, not only from the latest commit.
3. Check forks, releases, build artifacts, issues, and pull requests.
4. Review `.gitignore` and the publication workflow.
5. Assume the old credential is compromised even after history cleanup.

## Device security model

The firmware makes outbound HTTPS connections only. It does not expose a web server, open router ports, or disable TLS verification in production. Updates are pulled, never pushed, and installed only with a valid RSA-2048 signature and a higher build number. Notification and update failures must not disable local bell detection.

## Privacy

Doorbell events may reveal presence and routines. Keep topic identifiers private, minimize data retention, and do not publish real event logs.
