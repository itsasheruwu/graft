# Codex usage and banked resets on Windows

The earlier statement that Codex resets have no supported integration is outdated. Current [official OpenAI App Server documentation](https://learn.chatgpt.com/docs/app-server#8-earned-rate-limit-resets-chatgpt) documents `account/rateLimits/read` and `account/rateLimitResetCredit/consume`. The installed desktop CLI 0.177.1 and npm CLI 0.180.0 both expose credit IDs and expiry timestamps in their generated App Server schemas. The CLI also exposes a user-operated [usage menu](https://learn.chatgpt.com/docs/cli/slash-commands#view-account-usage-with-usage).

## What Graft implements

`CodexIntegration.cpp` launches the installed official CLI as a short-lived, hidden stdio App Server. It initializes the connection and uses only the two account operations above. Graft does not open an auth file, transfer a token, implement sign-in, start an agent turn, run a command, enable a daemon, or expose a listening network port. The official CLI owns its existing authentication.

The subprocess has a kill-on-close Windows job and an explicit inherited-handle list. Replies and requests are bounded; stderr is discarded rather than persisted with potentially sensitive diagnostics. The UI receives quota windows, available reset count, credit expiration times, display status and a one-way account binding. Unknown quota/count values remain unavailable.

## Confirmation and recovery

- Each manual reset requires confirmation. Disable automatic use before a manual attempt.
- Graft checks for a current five-hour or weekly core window and an available reset. Codex decides whether a reset applies at the current usage level.
- Before dispatch, the UI persists one attempt ID and a SHA256 binding of the documented account ID. A missing account ID disables consumption; users can use Codex's own usage menu instead.
- Pending attempts block new ones. Reconciliation checks the same account and reuses the same attempt ID, even when usage has changed. It never silently switches to another account.
- A confirmed reset remains successful if the following usage refresh fails. A definitive request rejection differs from an uncertain transport outcome.

## Automatic use

**Auto-use Codex resets** defaults off. Enabling it prompts for permission to redeem eligible expiring credits without further prompts for the currently signed-in account. Graft checks roughly once a minute while running, checks on resume and schedules a check near the five-minute mark. Quit Graft to stop checks.

Only a credit explicitly reported as available with a known ID and expiration time is considered. A quota window reset date never substitutes for a credit expiration. Graft checks the account, exact credit, expiration and opt-in again before dispatch. Automatic use has no percentage cutoff or quota-window requirement. Missing credit details, an account change or an outstanding manual attempt prevents automatic use.

The local ledger stores a hashed account/credit key, expiration, request ID and completion flag. Graft persists the request ID before calling Codex and reuses it after uncertain outcomes. Disabling stops future dispatches. It cannot recall a request already sent.

## Verification

Tests use simulated App Server responses. They cover credits at 65% remaining, server rejection at 100% remaining, missing data, confirmation, account changes, duplicate prevention, reconciliation and interrupted requests. No live credit was redeemed.
