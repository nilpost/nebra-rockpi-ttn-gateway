# Security policy

## Supported versions

Only the current default branch and the documented v0.1.x deployment approach are supported.

## Reporting vulnerabilities

Report vulnerabilities privately through GitHub private vulnerability reporting or another private owner-approved channel. Do not disclose vulnerabilities through public GitHub issues. Redact gateway identifiers, network details, credentials, and radio captures.

## Security expectations

Use pinned and verified upstream sources, secure the host and SSH access, restrict device/config permissions, run daemons with least privilege and systemd sandboxing, keep local IPC private, and comply with regional radio rules.

# Security & Privacy Remediation Backlog

The standard scan found no validated vulnerabilities in the reviewed current-tree scope. The systemd services run with broad privileges, but no source-backed exploit path or vulnerable daemon implementation is present in this repository; service sandboxing remains a defense-in-depth hardening opportunity rather than a validated vulnerability.
