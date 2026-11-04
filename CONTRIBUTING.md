# How we work on Wyrd Hands

Two people, three platform branches. Read this once; the pull request template repeats the checklist.

## Branches
- `windows-main`, `linux-main`, `android-main` are the release lines. Each is protected: changes arrive by pull request with one approval, and force-push and deletion are blocked.
- `main` is frozen (read-only archive of the old history). Never push or open a pull request against it.
- Make a topic branch from the platform branch you are changing: `KAN-42-short-name` (or `yourname/KAN-42-short-name`).
- **Commit to the right platform.** A change only one platform needs goes to that platform's branch only. A change to shared code (anything under `Source/`, `Content/`, `Config/` that every platform uses) must land on all three branches: open one pull request per platform branch, with the same commits. Do not mix platform-only and shared changes in one commit.

## Commits
- First word is the Jira key: `KAN-42 feat(android): short subject`. Types: feat, fix, refactor, build, docs, chore. Scopes: win, linux, android, ui, core, event, brand, tools.
- Body is bullets of what changed and why. Never put Jira commands (`#done`, `#time`) in a message.
- The `.githooks/commit-msg` hook checks this. Turn it on once per clone: `git config core.hooksPath .githooks`

## Before you commit: build and test
- Compile the editor target for your platform (`Build.bat WyrdHandsEditor Win64 Development -Project=...\WyrdHands.uproject -WaitMutex`) with no editor or game open, one build at a time.
- Run the game and look at the change working (screenshot the game window). For Android and Linux, test on that platform or say plainly that you could not.
- Do not commit generated or local-only files: videos, raw audio backups, Saved, Intermediate, FileOpenOrder, IDE files. `.gitignore` covers them; if something new appears, add it to `.gitignore` instead of committing it.

## Jira (project KAN)
- **Ticket first.** Every change has a KAN ticket before the first commit. If none exists, create it: type Feature for something a player sees, Task for everything else (a bug fix is a Task with the label `bugfix`). Pick the epic and the platform labels (`platform-all`, `platform-windows`, `platform-linux`, `platform-android`).
- **Assign it to yourself** when you start. Use the same key in the branch name, every commit and the pull request title.
- **Status is moved by the person doing the work:**
  - Idea: not accepted yet.
  - To Do: accepted, nobody working on it.
  - In Progress: you created the branch.
  - Testing: the pull request is open and you built and ran it.
  - Done: merged into every platform branch the ticket lists.
- Link the pull request in a ticket comment. Do not use Jira commands in commit messages (`#done`, `#time`): move the status in Jira by hand.
- A change that turns out bigger than its ticket gets a new ticket; do not widen the old one.
- Anything you notice but do not fix now becomes a To Do ticket with the label `open-item`.

## Reviewing
- Open the pull request when the build and test are done. `.github/CODEOWNERS` requests the other person as reviewer automatically, so they are notified by GitHub. Also say in the pull request which platform branches the change is for and what you tested.
- The reviewer checks: right platform branch, Jira key in every commit, build and test noted, no generated files, no secrets.
