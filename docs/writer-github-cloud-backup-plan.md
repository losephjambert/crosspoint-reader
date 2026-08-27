# Writer GitHub Cloud Backup Plan

- Status: **Implemented and software-verified on `feature/writer-cloud-backup`; hardware acceptance pending**
- Target: Xteink X4 Writer mode
- Provider: GitHub private repository
- Last reviewed: 2026-08-25

## Outcome

Writer drafts must survive total loss of the X4 and its microSD card. Version 1 will make the latest successfully backed-up
Writer session available in a private GitHub repository and will restore that snapshot onto a replacement X4 with a new
card.

This is **Cloud Backup**, not synchronization:

- The X4 is the source of truth during normal use.
- GitHub receives one immutable snapshot commit when a changed Writer session closes.
- GitHub edits never merge into local drafts.
- A cloud failure never blocks a local save or prevents the X4 from sleeping.
- Restore is an explicit disaster-recovery operation, not an automatic pull.

The feature is not complete until the original device and card can be treated as destroyed and every draft in the latest
successfully backed-up snapshot can be recovered on replacement hardware.

## Product contract

### Session definition

A Writer session starts when the user opens Writer from Home. Moving among **Drafts**, **Keyboard**, pairing, and the
editor remains in the same session. Returning from the editor to Drafts does not close it.

A session closes when either of these happens:

1. The user leaves Writer for Reader/Home.
2. The device enters manual or automatic sleep while a Writer activity is active.

The editor already prevents inactivity sleep, so automatic sleep will normally close a session from the Drafts library.
A manual power-button sleep can close a session from any Writer screen.

At most one backup commit is created for a session, and only if its latest local snapshot differs from the last successful
backup. Several failed sessions may collapse into one later recovery commit containing the latest local state; v1 does not
promise a cloud version for a session whose backup failed.

### Required behavior

- Save the open draft locally before staging any cloud work.
- Mark cloud work durably before restarting or sleeping.
- Upload only created, changed, renamed, or removed drafts.
- Publish all changes from a session with one non-force branch update and one commit.
- Keep pending changes after Wi-Fi, authentication, GitHub, power, or storage failures.
- Retry on the next session close or when the user selects **Back up now**.
- If a backup cannot finish within its time budget, continue to Home or sleep with a visible pending status.
- Never infer that an empty/new/corrupt card means every remote draft should be deleted.
- Restore only after validating the complete remote snapshot.
- Never overwrite existing local drafts during an ordinary restore.

### Non-goals for v1

- Bidirectional sync, conflict merging, or treating GitHub edits as normal Writer input.
- Multiple X4s actively writing the same backup branch.
- Google Docs, Drive, Dropbox, WebDAV, or a provider abstraction.
- Creating GitHub repositories from the X4.
- Browsing or restoring older Git history from the X4.
- End-to-end encryption. Draft contents and filenames are readable by GitHub and anyone with access to the private repo.
- Guaranteed cloud backup after an ungraceful power loss during an open session. Local autosave and a durable pending bit
  limit the loss; cloud upload still happens at the next deliberate session close or manual retry.

## Decisions

| Area | Decision |
| --- | --- |
| User-facing name | Cloud Backup; never label the v1 behavior Sync |
| Destination | A dedicated, initialized, private GitHub repository selected by the user |
| GitHub identity | A project-managed public GitHub App using device flow |
| App permissions | Repository Metadata: read; Repository Contents: read/write; no account, organization, or webhook permissions |
| Remote location | Branch `xteink-writer-backup`, managed folder `Writer/` |
| Commit model | At most one commit per changed, successfully backed-up session |
| Conflict model | Never force-push; stop if the managed remote snapshot changed unexpectedly |
| Local secrets | Refresh token in an NVS namespace; access token only in RAM |
| Local non-secrets | Versioned, atomic status, manifest, and operation journal under `/.writer/` on the microSD card |
| Network boundary | Reboot into a dedicated backup activity before HTTPS work when a backup is required |
| TLS | ESP-IDF HTTP client with CA-bundle and hostname verification; no insecure TLS mode |
| Restore | Latest valid backup snapshot into an empty `/Writer`, with staged and resumable writes |

## Why this architecture

Three implementation shapes were considered:

1. **Upload directly while leaving Writer.** This is smaller, but the real X4 has already shown NimBLE teardown corruption
   and per-session leaks. TLS also needs a large contiguous heap. Running BLE and Wi-Fi/TLS in the same process state makes
   the most important reliability path depend on the least reliable heap state.
2. **Durably queue the close, reboot, then back up.** This adds a visible transition but gives HTTPS a clean heap, survives
   a power loss between local save and upload, and reuses Writer's existing restart boundary. This is the selected design.
3. **Send drafts through a project-hosted broker.** A broker could hide GitHub complexity, but it creates a central store,
   privacy obligation, operating cost, outage domain, and service credential. It is unnecessary for the first provider.

The selected flow is:

```text
Writer session
  -> atomic local save
  -> mark pending + write close operation journal
  -> reboot (BLE and fragmented heap are gone)
  -> connect to a saved Wi-Fi network
  -> refresh GitHub token
  -> compare local and remote manifests
  -> upload changed blobs
  -> create tree + commit
  -> update backup branch, force=false
  -> atomically record success and clear operation
  -> silent restart to Home OR deep sleep
```

If there are no local changes, the coordinator clears the close without Wi-Fi or a reboot. If backup is not configured,
Writer preserves today's local-only exit and sleep behavior.

## Current code constraints

The implementation must work with these existing seams rather than bypass them:

- `WriterEditorActivity::onExit()` saves a dirty draft. `handleHomeGesture()` also saves before leaving Writer.
- `WriterDocumentStore` caps documents at 64 and each document at 32 KiB. A full snapshot is therefore at most 2 MiB.
- Draft saves already use temporary and backup files; cloud state needs the same atomic/recovery discipline.
- `WriterEditorActivity` and keyboard pairing prevent automatic sleep. `WriterLibraryActivity` does not.
- `WriterMode::exitToReader()` restarts after BLE starts because in-process NimBLE teardown has shown corruption and leaks.
- `enterDeepSleep()` currently commits to sleep before the outgoing activity exits. Writer must intercept the close before
  that point; relying only on `onExit()` would save locally and then turn Wi-Fi off without backing up.
- Silent restart targets live in RTC memory and do not survive power loss. The cloud operation journal must live on SD and
  be checked during boot after storage initialization.
- The existing wolfSSL HTTP wrapper supports the needed verbs, but current callers disable verification and the wrapper
  does not perform hostname verification. It is not acceptable for bearer-token traffic. The existing ESP-IDF HTTP path
  already supports the certificate bundle and hostname checks and is the v1 transport.
- The current firmware image is 5,850,832 bytes in a 6,553,600-byte app slot, leaving about 703 KiB. Flash headroom is a
  release constraint, not an afterthought.
- NVS is only 20 KiB and is shared with other firmware state. Token storage must be bounded and use one short namespace.
- The public settings screen already supports device-only actions in the System category. QR rendering and saved Wi-Fi
  connection flows also already exist.

## User experience

### Discoverability

Keep Writer's two tabs exactly **Drafts | Keyboard**.

Add a `Cloud backup` row beneath `New draft` in the Drafts tab. Its subtitle is one of:

- `Set up`
- `Backed up`
- `Backup pending`
- `No Wi-Fi — backup pending`
- `Reconnect GitHub`
- `Cloud copy changed — review required`

Selecting the row opens Cloud Backup settings. Add the same destination under **Settings > System > Writer cloud
backup**, because disaster recovery must be reachable even when Writer has no local drafts. Document-row indexes and the
long-press rename path must be updated and tested after inserting the new row.

### First-time setup

1. Explain in one screen: `Back up Writer drafts to a private GitHub repository.` Also state that GitHub can read the
   unencrypted files, that the selected repository should be dedicated to this device, and that the operator of the
   project GitHub App is part of the trust model. Link to the self-owned App instructions for users who do not accept that
   trust.
2. Connect to Wi-Fi using the existing selector if no saved network is available.
3. Show a QR code for the project's GitHub App installation page. Ask the user to grant access to exactly one private,
   initialized repository. If they need a repository, show a QR link/instruction to create one as **Private** with an
   initial README; the X4 does not request Repository Administration permission and cannot create it.
4. Start GitHub device flow. Display the QR for `https://github.com/login/device` and the eight-character user code. Poll
   only at GitHub's returned interval, honor `slow_down`, stop on cancel or expiry, and never print either token.
5. List the app installations available to the user, then list repositories for the chosen installation. Show only private,
   non-archived repositories where the user can push. Persist the immutable repository ID as well as owner/name.
6. Inspect `xteink-writer-backup`:
   - If it does not exist, offer `Back up this X4` and run the initial backup.
   - If it contains a valid Writer manifest and `/Writer` is empty, recommend `Restore cloud backup`.
   - If it contains a backup and local drafts also exist without a matching local manifest, do not guess. Offer Restore
     only after the user makes `/Writer` empty, or the explicit advanced action `Use this X4 as source`.

Setup is not reported complete until repository validation and either the initial backup or restore succeeds. A failed
initial upload retains the authorization and shows `Backup pending`.

### Normal session close

When a changed session closes, render `Backing up Writer…` with a stage and document count. The Back button means
`Continue; back up later`. It cancels network work, keeps the pending state, and performs the requested Home/sleep action.

Automatic close uses saved Wi-Fi only; it must not open an interactive network picker while the device is trying to sleep.
The automatic total budget is 120 seconds, with shorter per-connect and per-request deadlines. Initial backup and manual
`Back up now` may use a five-minute total budget but remain cancellable.

Backup, device-authorization, and restore activities prevent the generic inactivity-sleep handler while their state machines
run; their own deadlines remain authoritative. A manual power-button sleep during backup cancels network work, preserves
pending state, and sleeps. During restore it preserves the restore journal before sleeping so the next wake can resume.

### Recovery and conflict copy

The settings screen provides:

- `Back up now`
- `Restore cloud backup`
- `Change repository`
- `Disconnect GitHub`
- last outcome and a short actionable reason

If the backup branch moved and its managed snapshot is not the one recorded locally, normal backup stops. Copy says
`Cloud copy changed. Writer did not overwrite it.` The advanced `Use this X4 as source` action requires a two-step
confirmation and creates a normal descendant commit from the current remote head; it still never force-pushes and Git
history retains the earlier cloud state.

`Disconnect GitHub` submits the stored refresh token to GitHub's unauthenticated credential-revocation endpoint when
online, then always removes the local token and repository selection. It never deletes the GitHub repository or its files.
It also shows a QR/instruction for GitHub's **Authorized GitHub Apps** page when the user wants to revoke the entire App
authorization or uninstall it. The device must not use the App-owner revocation API, which requires a client secret.

## Local data model

### Non-secret backup state and manifest

Store the small `/.writer/cloud-backup.json` with atomic `.tmp`/`.bak` recovery. Writer's Drafts UI reads only this file,
so showing a status never parses the larger per-file manifest while BLE has reduced the available heap:

```json
{
  "schema": 1,
  "provider": "github",
  "repository": {
    "id": 123456,
    "owner": "owner",
    "name": "my-writer-backup",
    "branch": "xteink-writer-backup"
  },
  "lastSuccessfulCommit": "40-hex-character-sha",
  "pendingChanges": true,
  "lastResult": "no_wifi"
}
```

Store per-file ancestry separately in atomic `/.writer/cloud-manifest.json`:

```json
{
  "schema": 1,
  "commit": "40-hex-character-sha",
  "files": [
    {
      "name": "Draft-001.md",
      "bytes": 1234,
      "sha256": "64-hex-character-hash",
      "blobSha": "40-hex-character-sha"
    }
  ]
}
```

Rules:

- Never write access tokens, refresh tokens, device codes, draft text, URLs containing credentials, or raw server bodies.
- Reject unknown future schemas without modifying remote data.
- Bound strings, array count, file size, and JSON depth before assigning to C++ strings.
- Treat absent or corrupt state as **unknown ancestry**, not as an empty snapshot. Unknown ancestry cannot issue deletions or
  replace an existing remote Writer manifest without explicit user recovery.
- `pendingChanges` becomes true after every successful create, save, or rename. Repeated saves need not rewrite an already
  true bit.
- Compute SHA-256 by streaming files after the clean reboot. Do not hold a full snapshot in RAM.
- After a remote ref update, write the new local manifest first and the small success state second, then clear the operation
  journal. A power loss between those writes is reconciled against the remote commit before another upload.

### Operation journal

Store the small atomic `/.writer/cloud-operation.json` separately:

```json
{
  "schema": 1,
  "operation": "backup",
  "postAction": "sleep",
  "closeReason": "manual_sleep"
}
```

The journal remains `backup` throughout all network stages. Clear it only after success or a recorded terminal attempt.
If power is lost while it exists, boot resumes the operation. A failed/cancelled attempt clears the operation but leaves
`pendingChanges=true`, avoiding a Wi-Fi retry loop on every ordinary boot.

Restore uses `operation=restore`, the selected remote commit, and a bounded list/bitmap of staged files so interruption and
promotion can resume idempotently.

### Token store

Use an NVS `Preferences` namespace such as `wr_cloud`:

- Persist the refresh token only.
- Keep the eight-hour user access token in RAM for the current network operation.
- Refresh at the beginning of each later backup/restore, because the X4 has no dependable wall clock.
- GitHub rotates refresh tokens. Persist the newly returned refresh token before making content calls. If that NVS write
  fails, do not continue as if credentials are durable.
- A power loss after GitHub invalidates the old refresh token but before the new token is stored can require device-flow
  authorization again. This must be recoverable and clearly reported, not hidden.
- A refresh token expires after six months under GitHub's current policy. Active use rotates it; a device unused for that
  long may show `Reconnect GitHub` on its next backup.
- Enforce token length bounds and never assume the token has a fixed length or format.

The X4 build does not currently enable NVS/flash encryption and has no secure enclave. A physical attacker with flash-read
access may recover the refresh token. That residual risk is mitigated by using a dedicated repository and an App with only
Contents access, but it is not eliminated. Burning encryption eFuses is outside v1 because it would materially change the
device's open-source flashing and recovery model.

## Remote format

The selected private repository is dedicated to Writer backup. The app manages only branch `xteink-writer-backup` and the
`Writer/` folder on that branch.

Each successful commit contains the current set of Markdown files plus `Writer/.xteink-backup.json`:

```json
{
  "schema": 1,
  "format": "xteink-writer-backup",
  "files": [
    {
      "name": "Draft-001.md",
      "bytes": 1234,
      "sha256": "64-hex-character-hash"
    }
  ]
}
```

The remote manifest and files are part of the same Git tree and therefore become visible atomically when the branch moves.
No client timestamp is required; GitHub records the commit time. The commit message is stable and content-free, for example
`Writer backup (3 drafts)`.

Renames and future deletions are represented in the latest tree; older content remains in Git history. Users must understand
that deleting a local draft does not purge it from GitHub history.

## GitHub App and API contract

### Open-source installer model

The project publishes one GitHub App whose public client ID and install URL are compiled into official firmware. A client
ID is an identifier, not a secret. No client secret or App private key is shipped, and the project operates no token broker.
However, the GitHub App owner could generate a private key and act through installations with the permissions users already
granted. The official App is therefore a trust relationship, not merely a public identifier.

Forks can register their own GitHub App and override the client ID/install URL through a gitignored
`platformio.local.ini`. Documentation must cover:

- enabling device flow;
- enabling expiring user access tokens;
- Contents read/write and Metadata read only;
- no webhooks;
- public installation with user-selected repositories;
- updating the compiled client ID without committing a secret.

The project-owned App remains an availability dependency: deleting it will require users to reconnect through another App,
but it cannot delete the repository merely by disappearing. GitHub prompts installation owners before newly requested App
permissions take effect.

Official-App governance is part of the release contract:

- own it from a project organization protected by phishing-resistant MFA and a minimal administrator list;
- keep webhooks disabled and keep no active App private keys;
- publish the App's requested permissions and repository-selection policy;
- document permission/configuration changes and an owner-account compromise response;
- continue to support a self-owned App client ID/install URL in reproducible community builds.

A dedicated repository matters here: Contents permission is repository-wide, not folder-scoped. It prevents the official
App, a stolen device token, or a compromised App owner from reaching unrelated repositories, but they could still read or
modify the Writer backup repository. V1 has no cryptographic mechanism that lets a replacement device distinguish such a
maliciously rewritten snapshot from an authentic one.

### Device authorization

Use the documented sequence:

1. `POST https://github.com/login/device/code` with the App client ID and JSON response media type.
2. Render GitHub's `verification_uri` and `user_code`; never trust a response-supplied URI outside the exact allowed GitHub
   origin.
3. Poll `POST https://github.com/login/oauth/access_token` with the required device grant, respecting `interval`, expiry,
   `authorization_pending`, and `slow_down`.
4. Store the refresh token and use the returned user access token in `Authorization: Bearer …`.
5. Enumerate `GET /user/installations`, then `GET /user/installations/{id}/repositories` and select a repository.

Send device codes and refresh tokens as form-encoded POST bodies, never as URL strings that ordinary request logging might
capture. The transport's redaction tests cover OAuth and credential-revocation request bodies as well as REST headers.

Every JSON GitHub REST request sets `Accept: application/vnd.github+json`, `X-GitHub-Api-Version: 2026-03-10`, a bounded
User Agent, and a bearer token where required. Restore file GETs use `application/vnd.github.raw+json` at an immutable
commit SHA so file bytes can stream directly from `api.github.com` without a redirect or base64 response wrapper.

### One-commit backup transaction

1. Read the backup branch ref. If absent, read the initialized repository's default-branch ref and create
   `refs/heads/xteink-writer-backup` at that commit.
2. Read the head commit and root tree, then only the managed `Writer` subtree. Do not recursively download an arbitrary
   repository tree. On first use, refuse an existing `Writer/` subtree that lacks a valid Writer manifest; do not claim or
   overwrite an unrelated folder merely because the backup branch was just created.
3. Validate the remote manifest and ancestry:
   - If remote head equals `lastSuccessfulCommit`, continue.
   - If heads differ but the remote managed snapshot equals the locally recorded last-successful manifest, accept the new
     head as a safe base: only paths outside Writer changed.
   - If heads differ and the remote files/manifest already equal the desired local snapshot, treat a prior branch update as
     successful and repair local state without another commit.
   - Otherwise the remote managed snapshot changed unexpectedly; stop with `remote_changed`.
4. Stream and SHA-256 each local file. Compare against local/remote manifests and build a change set.
5. For each created or changed file, stream a base64 Git blob request. Keep only one 32 KiB file and small encoding/parser
   buffers in flight; preferably avoid even the full-file allocation by using `esp_http_client_open()` plus chunked writes
   with a three-byte base64 carry.
6. Create the remote manifest blob.
7. Create a Git tree using the current root as `base_tree`. Add changed paths and use `sha: null` only for files proven to
   have existed in the last known valid managed manifest and now absent locally.
8. Create one commit whose parent is the current branch head.
9. Update `refs/heads/xteink-writer-backup` with `force=false`.
10. If the reference raced, fetch the new head and retry the compare-and-commit transaction once. Never force-push.
11. Confirm the returned/current ref points at the new commit, then atomically write the local manifest and clear pending
    state. Unreferenced blobs/trees/commits from a failed race are harmless Git objects.

The Git Data endpoints support GitHub App user access tokens and require only Contents write permission. Creating the tree,
commit, and non-force reference update gives the session one atomic visible commit instead of one commit per file.

## HTTP and parser requirements

Implement a small `GitHubHttpTransport` directly over ESP-IDF `esp_http_client`:

- `crt_bundle_attach = esp_crt_bundle_attach`; leave insecure TLS disabled.
- Allow only `https://github.com` for OAuth and `https://api.github.com` for REST. Build URLs from validated owner/repo IDs
  and percent-encoded path segments; never follow a response to an arbitrary host with the Authorization header.
- Verify hostname as part of ESP-TLS. Add a hardware negative test proving a valid-but-wrong certificate is rejected.
- Use fixed per-stage deadlines, response-byte caps, and cancellation callbacks.
- Stream request and response bodies. The 64-file snapshot and 2 MiB total must never be assembled in RAM.
- Treat short writes, short reads, malformed chunking, missing fields, duplicates, oversized fields, invalid UTF-8 filenames,
  and JSON nesting beyond the expected schema as failures.
- Redact Authorization, access/refresh/device tokens, draft contents, and complete response bodies from all log levels.
- Parse and persist only actionable error categories plus safe HTTP status/rate-limit metadata.
- Reuse one verified keep-alive connection per origin during a transaction where the IDF client proves the socket clean.

Do not reuse `SecureHttpClient::setInsecure()`. A future hardening of that shared wrapper is valuable but is not a dependency
for this feature.

## Restore design

Restore is a state machine, not a loop that writes server filenames directly into `/Writer`.

1. Authorize the replacement X4, select the repository, and resolve `xteink-writer-backup` to one immutable commit SHA.
2. Fetch and validate `Writer/.xteink-backup.json` as a raw Contents response from that commit, capped at 24 KiB (or a
   smaller value proven sufficient by the final serialized schema).
3. Reject the whole snapshot unless all of these hold:
   - exact supported schema/format;
   - at most 64 files;
   - every name is one path segment, non-hidden, `.md`, at most the existing 120-byte stem limit, and valid under
     `WriterFilename` rules;
   - no `.`/`..`, slash, backslash, control character, FAT-reserved name, duplicate, or case-insensitive collision;
   - every file is at most 32 KiB and declared total is at most 2 MiB;
   - every size and SHA-256 value is syntactically valid.
4. Require `/Writer` to contain no user documents. Hidden stale Writer temp/backup files are reconciled or rejected; they
   are never silently overwritten by remote input.
5. Preflight SD free space for the staged snapshot plus promotion overhead.
6. Cross-check each file's tree blob ID, then download its validated path from the raw Contents endpoint with `ref` fixed to
   the immutable commit SHA into `/.writer/restore.tmp/`, one file at a time. Enforce the declared size while streaming,
   compute SHA-256, flush/close, reopen to verify size, and compare hash before marking the file staged.
7. After all files validate, promote them into `/Writer`. Persist progress after each atomic rename so power loss resumes
   safely. Existing identical promoted files are accepted; a different file aborts without overwrite.
8. Write local backup state with the restored commit and hashes, clear the restore journal/staging directory, and show a
   list count before opening Drafts.

The device restores only the latest branch snapshot in v1. Older commits remain accessible through GitHub's web UI and can
be restored manually by a computer, but the X4 does not expose a history browser.

## Failure and recovery matrix

| Failure | Required behavior |
| --- | --- |
| Local draft save fails | Do not stage cloud close; keep the editor/session visible with the storage error |
| State/journal write fails | Do not start the rebooted transaction; keep local draft, report local state error, then allow Home/sleep |
| No saved Wi-Fi connects | Keep pending, record `no_wifi`, and perform Home/sleep after the connection deadline |
| TLS/certificate error | Fail closed, keep pending, never retry insecurely |
| HTTP timeout/5xx | Keep pending; one bounded transient retry where safe |
| 401 or bad/expired refresh token | Keep pending, erase unusable token, show `Reconnect GitHub` |
| 403/404 repository access | Keep pending, show reselect/reinstall guidance; never reinterpret as an empty remote |
| 403/429 rate limit | Keep pending and persist safe retry metadata; do not burn battery in a retry loop |
| 409/422 ref race | Re-read and retry once; then show `Cloud copy changed` or pending failure |
| Remote branch deleted | Do not recreate automatically when prior state exists; require review |
| Remote managed files changed | Stop; never merge or overwrite without `Use this X4 as source` confirmation |
| Power loss before ref update | Operation journal resumes; remote visible snapshot is unchanged |
| Power loss after ref update, before local state | Compare remote manifest and local hashes, recognize success, and repair local state without duplicate commit |
| Empty/new/corrupt card | Never send deletions; direct the user to Restore or explicit source selection |
| Restore download interrupted | Resume staging from the immutable commit; do not expose unverified partial files |
| Restore promotion interrupted | Resume idempotent renames; never replace a different existing local file |
| User cancels | Close network work, retain pending, and perform the original Home/sleep action |
| Critical battery (known <=5%, no external power) | Skip automatic Wi-Fi, retain pending, and sleep; manual backup remains available after power is connected |

## Battery and power policy

Wi-Fi radio time and TLS/API work dominate this feature's marginal energy cost; e-ink progress refreshes are secondary.
The implementation should:

- avoid all network work for a no-op session;
- hash only when `pendingChanges` is true or local ancestry is uncertain;
- use saved-network connection deadlines and a hard overall close budget;
- reuse HTTPS connections;
- turn Wi-Fi fully off before Home restart or deep sleep;
- skip automatic work at a known critical battery level when no external power is present;
- expose serial timing, bytes, request count, heap floor, and battery-before/after metrics without content or secrets.

The clean-heap backup boundary deliberately costs a reboot when a changed session closes. For Home, a second silent restart
after network cleanup preserves Reader's heap; for sleep, deep sleep itself supplies the reset. Hardware measurement, not
assumption, decides whether the Home cleanup restart can later be removed.

## Proposed implementation seams

Names may change during implementation, but responsibilities should remain separated:

| Area | Proposed files/responsibility |
| --- | --- |
| Pure domain | `src/writer/WriterBackupTypes.*`, `WriterBackupPlanner.*`: manifests, validation, diff, states, error mapping |
| Durable state | `src/writer/WriterBackupStore.*`: atomic config/manifest/journal/recovery under `/.writer` |
| Secrets | `src/writer/GitHubTokenStore.*`: bounded NVS refresh-token lifecycle and wipe |
| HTTP | `src/network/GitHubHttpTransport.*`: verified, streaming, bounded IDF HTTP |
| GitHub protocol | `src/network/GitHubBackupClient.*`: device flow, repository discovery, Git objects, ref races |
| Lifecycle | `src/writer/WriterBackupCoordinator.*`, `WriterMode.*`, `ActivityManager.*`, `main.cpp`: session close and boot resume |
| UI | `WriterBackupSettingsActivity`, `GitHubDeviceAuthActivity`, `WriterBackupActivity`, `WriterRestoreActivity` |
| Storage hooks | `WriterDocumentStore.*`: streaming reads/hashes, mutation pending hook, shared filename validation |
| Strings/build | English translation source, generated i18n, `platformio.ini`, and fork configuration documentation |
| Tests | New host `writer_backup_core` suite plus transport fakes and hardware QA script/checklist |

Avoid a generic cloud-provider interface in v1. Keep pure backup planning independent from GitHub wire types, but introduce
another provider boundary only when a second provider has concrete requirements.

## Phased implementation plan

### Phase 0 — feasibility and security spike

- Prove an X4 can connect to `github.com` and `api.github.com` with ESP-IDF CA-bundle and hostname verification after the
  Writer reboot boundary.
- Prove streamed POST/PATCH/GET, cancellation, response caps, and a 32 KiB base64 blob without whole-snapshot buffering.
- Add a fake transport interface usable by host tests.
- Record firmware size, free heap, maximum allocatable block, handshake time, and flash margin.
- Fail the phase if TLS requires insecure mode, hostname validation cannot be demonstrated, or the projected final image
  cannot remain below 95% of the app partition.

### Phase 1 — local state and session model

- Implement versioned manifests, strict filename/schema validation, SHA-256 streaming, change planning, and atomic stores.
- Mark pending after successful Writer mutations.
- Implement operation-journal boot routing without network calls.
- Add the Cloud Backup status row and System settings action in an unconfigured/local-only state.
- Keep all existing Writer tests green, including renamed list indexes and the two-tab contract.

### Phase 2 — GitHub setup and token lifecycle

- Register/document the project GitHub App with the minimal permissions.
- Implement install guidance, device-code QR UI, polling, refresh rotation, repository discovery/filtering, NVS storage,
  disconnect/wipe, and redacted diagnostics.
- Validate only private, initialized, writable, non-archived repositories.
- Do not enable automatic session backup yet; expose setup status and a harmless repository validation action.

### Phase 3 — atomic upload and manual backup

- Implement branch creation, bounded tree reads, remote manifest checks, streaming blobs, tree/commit/ref transaction,
  idempotent recovery, and conflict refusal.
- Add `Back up now`, progress/cancel, no-op behavior, and initial backup.
- Fault-inject every boundary around ref publication and local success persistence.

### Phase 4 — close and sleep integration

- Route all Writer-to-Home exits through `WriterBackupCoordinator`.
- Add an ActivityManager Writer-session query/pre-close hook so `main.cpp` can stage a manual or automatic sleep before
  `deepSleepInProgress` is latched.
- Reboot into `WriterBackupActivity` only for configured, changed/pending sessions.
- Implement post-actions Home and sleep, deadlines, low-battery policy, saved-Wi-Fi-only automatic behavior, and retries.
- Prevent generic auto-sleep inside backup/restore state machines, define manual-sleep cancellation, and hand the consumed
  post-action back to `main.cpp` rather than recursively entering the Writer close hook.
- Test no recursive restart/sleep loops and ensure local save failure keeps the session visible.

### Phase 5 — disaster restore

- Implement remote detection, immutable-commit selection, strict manifest/path/size validation, staged download, hash checks,
  resumable promotion, and state adoption.
- Add explicit conflict/source-selection UX without automatic overwrite or merge.
- Perform the replacement-device/new-card acceptance drill before calling v1 complete.

### Phase 6 — hardening and release gate

- Complete host, firmware, static-analysis, flash-size, heap, battery, and hardware fault tests.
- Update Writer, installer, privacy, recovery, and forked-GitHub-App documentation.
- Run an independent security review focused on bearer-token handling, TLS, restore input, branch races, logs, and physical
  extraction. The present plan contains an in-thread threat analysis but is not an independent security approval.
- Do not flash or publish until the existing X4 recovery prerequisites and full firmware verification remain green.

## Test plan

### Host tests

- Manifest/state/journal round trip, migration, unknown schema, corrupt/truncated JSON, atomic recovery, and all bounds.
- Diff: create, update, rename, future delete, multiple changes, no-op, missing local state, and case-insensitive collisions.
- Session state machine: editor-to-library remains open; Home/manual sleep/auto sleep close; each post-action; cancel/timeout.
- GitHub parser: fragmented input, chunked input, malformed/oversized JSON, duplicate fields, missing fields, and long tokens.
- Device flow: pending, slow-down, expiry, denial, bad refresh, refresh rotation, NVS write failure, and redaction.
- Git transaction: new branch, changed blobs only, one commit, non-force update, one ref race, remote conflict, and idempotent
  success after local-state failure.
- Restore: traversal, hidden files, reserved names, over-count/size/total, hash mismatch, short read, insufficient SD,
  interruption at every stage, promotion collision, and successful resume.

### Firmware and hardware tests

- Standard host suite, static analysis, full X4 build, `git diff --check`, and app-partition margin.
- Real device-flow QR authorization and private-repository selection.
- Initial backup of 64 x 32 KiB drafts; measure time, request count, free heap, max alloc, battery, and cancellation.
- One edited draft uploads one draft blob plus manifest; several edits/renames create one session commit.
- An unchanged session performs no reboot, Wi-Fi connection, or commit.
- Home close after BLE use; Home close without BLE use; manual sleep from editor; auto sleep from Drafts.
- Wi-Fi absent, GitHub unavailable, token revoked, App uninstalled, repo permission removed, branch protection, and rate limit.
- Pull power before blob, after blob, after commit creation, after ref update, during local state write, during restore download,
  and during restore promotion.
- Change the managed folder through GitHub and prove the X4 refuses to overwrite it.
- Present a valid CA chain for the wrong host and prove TLS hostname validation fails.
- Authorize a replacement X4 with a new SD card and restore all files from the latest successful snapshot byte-for-byte.

## Definition of Done

All of the following must be true:

- The UI consistently says Cloud Backup and preserves **Drafts | Keyboard**.
- Session-close behavior matches the definition above for Home, manual sleep, and automatic sleep.
- Local saves remain atomic and independent of network availability.
- Changed sessions publish at most one non-force GitHub commit; no-op sessions use no network.
- Tokens never appear on SD, in the repository, UI, serial logs, crash diagnostics, or test snapshots.
- All GitHub traffic verifies CA chain and hostname and fails closed.
- Empty/corrupt/new local state cannot delete or overwrite an existing remote snapshot automatically.
- Backup/restore state survives power loss at every fault-injection boundary.
- Replacement-device restore reproduces every name, byte count, and SHA-256 hash in the latest successful remote manifest.
- Firmware remains below the agreed flash ceiling and hardware tests establish acceptable heap, duration, and battery cost.
- Security, implementation, tests, and user documentation have been independently reviewed before release.

## Disaster-recovery acceptance drill

1. Create and rename multiple drafts, including empty and 32 KiB files.
2. Close Writer and confirm one new backup commit and `Backed up` status.
3. Record the remote manifest's filenames, sizes, and SHA-256 values.
4. Remove the original X4 and SD card from the test; do not copy any local state or token.
5. Put a fresh writable SD card into a replacement/factory-reset X4 running the same firmware.
6. Install/authorize the GitHub App, select the existing private repository, and choose Restore.
7. Interrupt one restore attempt, reboot, and let it resume.
8. Open every restored draft and compare every filename, size, and SHA-256 value with the committed manifest.

Only a byte-for-byte pass counts. A GitHub commit without this demonstrated restore path is not a completed backup feature.

## Security review summary

The main trust boundaries are the untrusted network, GitHub responses/repository contents, removable FAT storage, NVS,
and the activity/reboot/sleep boundary. The highest-risk failures and planned controls are:

| Risk | Control | Residual risk |
| --- | --- | --- |
| Bearer token intercepted | CA-bundle + hostname verification, exact-host allowlist, no downgrade | Compromised CA/device firmware remains out of scope |
| Token extracted from stolen device | Refresh-only NVS storage, dedicated repo, minimal App permission, revocation | NVS is not encrypted; physical flash extraction remains possible |
| Malicious remote path/oversized content | Immutable commit, strict allowlist, byte/hash limits, staged restore | GitHub account compromise can alter the backup and cause restore refusal |
| Empty/corrupt card erases cloud | Unknown ancestry blocks deletes/replacement | User can explicitly choose the advanced source override |
| Concurrent/remote writer loses history | Parent check, non-force ref update, one retry, conflict stop | v1 intentionally does not merge multiple devices |
| Power loss creates ambiguous success | Durable journal, atomic state, remote equality reconciliation | Token refresh rotation can still require reauthorization |
| Logs leak drafts/tokens | Structured safe error categories and redaction tests | Hardware debug access can inspect live RAM |
| GitHub/private repo leaks plaintext | Clear setup disclosure, dedicated private repo | No end-to-end encryption in v1; GitHub and repo members can read drafts |
| Project App owner is compromised or abusive | Dedicated repo, minimal permission, no active App keys, MFA/admin governance, self-owned App option | App owner can generate a key and read/alter installed backup repos |
| Cloud deletion expectation is false | Document that Git history retains old blobs | Purging history requires a computer-side Git operation |

An independent security review remains a release requirement because this review was performed while authoring the design.

## Authoritative GitHub references

- [Generating a user access token for a GitHub App](https://docs.github.com/en/apps/creating-github-apps/authenticating-with-a-github-app/generating-a-user-access-token-for-a-github-app)
- [Refreshing user access tokens](https://docs.github.com/en/apps/creating-github-apps/authenticating-with-a-github-app/refreshing-user-access-tokens)
- [GitHub App installation endpoints](https://docs.github.com/en/rest/apps/installations)
- [Choosing GitHub App permissions](https://docs.github.com/en/apps/creating-github-apps/registering-a-github-app/choosing-permissions-for-a-github-app)
- [Revoking exposed credentials](https://docs.github.com/en/rest/credentials/revoke)
- [Repository contents and raw media](https://docs.github.com/en/rest/repos/contents)
- [Git blobs](https://docs.github.com/en/rest/git/blobs)
- [Git trees](https://docs.github.com/en/rest/git/trees)
- [Git commits](https://docs.github.com/en/rest/git/commits)
- [Git references](https://docs.github.com/en/rest/git/refs)
