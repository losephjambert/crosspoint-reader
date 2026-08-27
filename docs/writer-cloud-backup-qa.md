# Writer Cloud Backup Hardware QA

This is the release gate for GitHub Cloud Backup. Run it on recoverable X4 hardware with a disposable, dedicated private
repository. A green firmware build is not a substitute for the replacement-device drill.

## Record before testing

- Firmware commit and `.pio/build/default/firmware.bin` SHA-256
- X4 hardware/firmware recovery status
- SD card model, size, and filesystem
- GitHub App slug, client ID, exact permissions, and repository-selection policy
- Dedicated repository owner/name/ID
- Battery percentage and whether USB power is connected

Never paste device codes, access tokens, refresh tokens, draft contents, or HTTP response bodies into this record.

## Software gate

```bash
cmake -S test -B build/test
cmake --build build/test --parallel
ctest --test-dir build/test --output-on-failure
pio check -e default
pio run -e default
git diff --check
```

Record the app-partition percentage. It must remain below 95%.

## Authorization and initial backup

- Install the App on exactly one initialized private test repository.
- Complete device flow from the X4; confirm polling does not exceed GitHub's displayed interval.
- Confirm public, archived, and read-only repositories are absent from the picker.
- Select the repository and complete initial backup.
- Verify branch `xteink-writer-backup` contains only the repository base plus `Writer/` and
  `Writer/.xteink-backup.json` as designed.
- Search serial output and SD contents for `ghu_`, `ghr_`, the device code, and unique draft phrases. Tokens and draft text
  must not appear outside `/Writer` and the intended GitHub snapshot.

## Snapshot semantics

- Back up empty, UTF-8-named, ordinary, and exactly 32 KiB drafts, up to 64 total.
- Confirm one changed session creates one commit, even after several saves and renames.
- Confirm one edited draft uploads one draft blob plus the manifest and still creates only one commit.
- Close an unchanged session; confirm no reboot into backup, Wi-Fi connection, or new commit.
- Delete/rename test content through supported Writer actions when available and confirm only the current tree changes;
  history remains intact.
- Record request count, elapsed time, battery before/after, minimum free heap, and maximum allocatable block.

## Session close and failure behavior

- Close to Home before BLE starts and after BLE typing.
- Manually sleep from the editor and from Drafts; automatically sleep from Drafts.
- During backup press Back and, separately, request sleep. Local drafts must remain safe and status must remain pending.
- Test no saved Wi-Fi, wrong Wi-Fi password, GitHub unavailable, rate limit, revoked token, App uninstall, repository
  permission removal, and branch protection.
- Automatic close must never open an interactive Wi-Fi picker and must still reach its original Home/sleep action.
- Confirm low-battery automatic work is skipped at 5% or below without USB power.

## Conflict safety

- Modify `Writer/` through GitHub, then change a local draft. Normal backup must stop without moving the branch.
- Confirm **Use this X4 as source** needs two confirmations, uses a non-force descendant commit, and leaves the displaced
  cloud state in history.
- Delete the backup branch after a prior success. The X4 must not silently recreate it.
- Rename or transfer the repository without changing its ID; confirm the X4 resolves the canonical owner/name.
- Replace access with a different repository at the old name; the immutable repository ID must prevent accidental use.

## Power-loss fault matrix

Repeat with power removed at each boundary, then reboot and record the observed recovery:

- Before and after local operation-journal write
- Before and after each blob upload
- After tree creation
- After commit creation but before ref update
- After ref update but before local manifest write
- Between local manifest and state writes
- During atomic state `.tmp`/`.bak` rotation
- During restore download, hash verification, journal update, promotion, and final state adoption

No interruption may force-push, duplicate a visible session commit, overwrite a different local file, or interpret missing
local state as permission to delete the remote snapshot.

## TLS negative test

Route test DNS/network traffic to a controlled server presenting a CA-valid certificate for the wrong hostname. Requests
to both `github.com` and `api.github.com` must fail hostname verification. Confirm there is no insecure retry, redirect
follow, bearer-token transmission, or sensitive log output.

## Replacement-device acceptance drill

1. Record every filename, byte count, and SHA-256 value in the latest remote manifest.
2. Remove the original X4 and card from the test. Do not copy their state or NVS.
3. Insert a fresh writable card into a replacement or factory-reset recoverable X4 running the same firmware.
4. Authorize the App and select the existing repository.
5. Confirm initial upload refuses the non-empty cloud snapshot.
6. Start Restore, interrupt it once during download and once during promotion, and allow it to resume.
7. Verify every restored filename, byte count, and SHA-256 value against the remote manifest.
8. Confirm restore refuses a non-empty `/Writer`, a hidden stale file, an unsafe remote name, a bad size/hash, and an
   insufficient-space card without overwriting local data.

Only a byte-for-byte pass makes the feature release-ready.
