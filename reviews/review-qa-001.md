# Writer GitHub Cloud Backup — Final PR QA

- Date: 2026-08-27
- Branch: `feature/writer-cloud-backup`
- Target: `main` in `losephjambert/crosspoint-reader`
- PR verdict: **accepted with tracked follow-ups**
- Device-release verdict: **blocked pending the hardware acceptance drill**

## Scope

This review covers the optional GitHub Cloud Backup implementation for Writer: first-time authorization, repository
selection, session-close backup, conflict refusal and source override, resumable disaster-recovery restore, local journals
and manifests, settings/status UI, documentation, and host/build evidence.

This is a fork-only feature. CrossPoint's upstream `SCOPE.md` explicitly excludes writing tools and new external network
connectors, so this branch must not be proposed to `crosspoint-reader/crosspoint-reader`.

## Gate summary

### Design — accepted with tracked follow-ups

Evidence inspected:

- `WriterLibraryActivity`, `WriterBackupSettingsActivity`, `GitHubDeviceAuthActivity`, and `WriterBackupActivity`
- Writer product/behavior documentation and every user-visible English cloud-backup string
- Empty/unconfigured, authorization, repository selection, connecting, running, success, pending, authentication failure,
  remote-conflict, local-storage failure, cancel, sleep, restore-pause, and retry paths

The first-time flow now discloses on-device that GitHub can read unencrypted draft names/text, that the GitHub App operator
is in the trust boundary, and that the repository should be dedicated. `Continue · back up later` now completes the
requested Home transition after cancellation, while interrupted restores keep a paused resumable journal.

No X4 screenshots or live cloud-flow recording exist for this implementation. Copy fit, button behavior, and e-paper
transition quality therefore remain part of hardware QA.

### Security — accepted with tracked follow-ups

Evidence inspected:

- Exact-origin URL policy and tests for `github.com` OAuth endpoints and `api.github.com`
- ESP-IDF CA-bundle TLS configuration, hostname checking, redirect refusal, response limits, and bearer-token policy
- GitHub user-token refresh rotation, NVS refresh-token storage, RAM-only access tokens, bounded JSON parsing, immutable
  repository IDs, path/name validation, non-force ref updates, conflict refusal, and restore hash/size checks
- GitHub's current official documentation for API version `2026-03-10`, GitHub App device flow/refresh tokens, and the
  unauthenticated credential-revocation endpoint
- Repository scan for credential/private-key patterns; matches were limited to fake test values and QA instructions.
  `platformio.local.ini` is gitignored.

Accepted residual risks are documented: draft contents are not end-to-end encrypted, physical flash extraction may reveal
the refresh token because flash encryption is not enabled, and App/repository configuration is part of the trust boundary.
Wrong-host TLS rejection, token/log leakage checks, revocation, permission removal, and hostile remote snapshots still need
the hardware/network negative tests in `docs/writer-cloud-backup-qa.md`.

### Performance — accepted with tracked follow-ups

Evidence inspected:

- Firmware build size: 6,100,255 of 6,553,600 app bytes (**93.1%**, below the 95% gate)
- Reported static RAM: 58,484 of 327,680 bytes (**17.8%**)
- Pre-commit candidate firmware binary: 6,114,512 bytes; SHA-256
  `9297a5f2c6d6490ebb5747a3aa75f9ad8af43678d6b89919e3450dafc85e7112`
- Bounded 64-file/32-KiB-per-file snapshot model, changed-file upload plan, one commit per successful changed session,
  bounded automatic/manual time budgets, and clean-reboot boundary before Wi-Fi/TLS

Flash headroom is narrow but within the documented PR gate. Minimum heap, maximum allocatable block, request count,
maximum-size upload/restore time, and battery cost have not been measured on hardware and remain release follow-ups.

### Code and test — accepted with tracked follow-ups

Exact passing evidence:

```text
.venv/bin/cmake -S test -B build/test
.venv/bin/cmake --build build/test --parallel
.venv/bin/ctest --test-dir build/test --output-on-failure  # 196/196 passed
.venv/bin/pio check -e default                             # no defects
.venv/bin/pio run -e default                               # success
git diff --check                                            # clean
```

Host tests cover snapshot/change/conflict decisions, strict state/manifest/operation parsing, paused restore journals,
SHA-256, Base64, device-flow/repository parsing, URL origin policy, and unsafe filename/token bounds. The full firmware
build compiles the ESP-IDF transport and activity integration.

The host suite does not execute SD/NVS atomic recovery, FreeRTOS cancellation, ESP-IDF TLS, live GitHub Git Data calls, or
replacement-device restore. These are explicit proof gaps, not implied passes, and are tracked in the hardware checklist.

## Issues found and disposition

1. **Resolved:** Canceling a running backup required a second Back press to leave. Completion now records the pending
   result, clears only the backup operation journal, and performs the requested Home action.
2. **Resolved:** Abandoning a restore could discard a partially promoted restore journal. Restore operations now persist a
   paused bit; boot skips paused work, and selecting Restore again resumes it.
3. **Resolved:** First-time setup did not present the documented privacy/trust warning on-device. Connect now requires an
   explicit confirmation before GitHub device authorization.
4. **Tracked release blocker:** Real GitHub authorization, failure injection, power cuts, TLS negative testing, maximum
   snapshot behavior, battery/heap measurement, and byte-for-byte replacement-device recovery are unverified.

## Documentation freshness

`docs/writer-deck.md`, `docs/writer-github-cloud-backup-plan.md`, and `docs/writer-cloud-backup-qa.md` match the implemented
one-way backup model, setup requirements, privacy boundary, pause/resume behavior, remaining proof gaps, and self-owned
GitHub App configuration.

## Review limitations

This repository was not bootstrapped as a `workstream-messages/v1` phased workstream and has no `workflow.md`, `PRD.md`,
or `messages/` record. The gate review was therefore run in degraded mode from the implementation diff, product plan,
tests, build artifacts, official GitHub documentation, and existing Writer hardware notes. No independent reviewer or new
visual/hardware evidence was available; the verdict is PR-ready, not device-release-ready.
