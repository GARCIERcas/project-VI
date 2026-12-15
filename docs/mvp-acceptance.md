# Project VI MVP acceptance

Run the gate from the project directory:

- `python3 tests/test_mvp_gate.py --self-test` tests the gate on invented metadata only.
- `python3 tests/test_mvp_gate.py --evidence PATH` evaluates one local JSON record. Exit 0 means the supplied metadata clears both checks, 1 means evidence is incomplete or does not qualify, and 2 means the JSON could not be read or the CLI usage was invalid.

The gate does **not** operate a console, retrieve a title, execute an image, look up references, check signatures, or authenticate evidence. It does not award independent verification. An actual acceptance decision requires a human reviewer to verify the authorization, the evidence digest, and the observations. Do not copy synthetic unit-test values into an acceptance record.

## Evidence fields

The top-level object must contain `"schema_version": 2` and separate objects for the two stages.

| Stage key | Required values |
|---|---|
| `windows_synthetic` | `kind: "windows_x64"`, `synthetic: true`, `exit_observed: true`, `timeout_observed: true` |
| `authorized_title` | `kind: "authorized_xbox_title"`, `synthetic: false`, `frame_observed: true`, `input_response_observed: true`, nonblank `title_id`, `authorization_ref`, `review_ref` |

The title stage also requires integer `presented_game_frames` and
`measurement_duration_ms`. Count frames actually rendered by the game and
presented over one continuous interval of at least five seconds during the
same run as the input observation. Do not count repeated compositor
presentations or interpolated frames. The average must be at least 2 FPS.
The gate checks the recorded ratio; the reviewer must verify the recording.

Both stages require a nonblank `run_id` and the lowercase 64-character SHA-256 of their actual evidence in `evidence_sha256`. Keep underlying evidence in the authorized test environment; the JSON should carry reference identifiers, not credentials, console files, images, or private logs.

For Windows, run the self-owned native AMD64 worker and its timeout mode on Windows; a static PE probe, a cross-compiled binary, or unit tests on Linux do not qualify. For the title stage, record a real rendered frame and a subsequent observable response to deliberate input during the same authorized title execution. CI output, synthetic rendering, a title screenshot from another environment, or device enumeration must not substitute for either observation. If this evidence or authorization is unavailable, leave that stage absent and report it as blocked.
