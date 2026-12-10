# Instructions for coding agents

> **UE 5.9 is the main line (the owner, 3 Dec 2026). On the PC it is branch `ue59`, worktree `C:\Dev\SRW-ue59`.**
> Read `Docs/UE59/AUDIT.md` first.
> - The project is on Unreal Engine 5.9 (`EngineAssociation` 5.9). UE 5.8 is retired and uninstalled on the PC.
>   Assets saved in 5.9 cannot be opened by 5.8.
> - On the PC, `ue59` takes the place of `windows` in the procedures below. `windows` and `C:\Dev\SovereignRealms`
>   are the old 5.8 line, kept as an archive: don't build, commit or open them in 5.9.
> - `ue59` is on GitHub (`origin/ue59`), and `dev` was fast-forwarded to it on 3 Dec 2026, so `dev` is now a 5.9
>   branch. `main` is still the old 5.8 line until the owner asks to promote. The Mac must run UE 5.9 before it
>   syncs with `dev`.
> - Build:
>   `powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\SR-batch-1201\sr_build59.ps1 -Root C:\Dev\SRW-ue59`
>   (the shared build lock, 5.9's Build.bat). Add `-Package Development` for a packaged build in `Builds\Windows\`.
> - Run:
>   `"C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" C:\Dev\SRW-ue59\SovereignRealms.uproject <map> -game`.
>   `Tools/vl_env.py` and `Tools/windows/_env.ps1` find 5.9 from the `.uproject`.
> - The new world's groundwork is under `/Game/UE59` (`Tools/ue59/groundwork.py`).
> - The new world itself is the Valley, `/Game/Maps/L_Valley` (map key `valley`): `Docs/UE59/VALLEY.md`. Rebuild it with
>   `sh Tools/ue59/valley_rebuild.sh` (the 5.9 editor open); pictures and the smoke check: `Tools/valley_shots.py`.

Sovereign Realms is an Unreal Engine 5.9 game developed by one person on two machines, a Mac and a Windows PC.
`README.md` describes the project, the setup and the *Development workflow*. This file turns that workflow into
procedures an agent follows when the owner says something short like "push to dev".

## Branches

| Branch | Who uses it |
| --- | --- |
| `mac` | the Mac only. It is the Mac's working branch, local (a backup copy on GitHub is optional) |
| `ue59` | the Windows PC only. It is the PC's working branch since UE 5.9 (worktree `C:\Dev\SRW-ue59`; also on GitHub as `origin/ue59`) |
| `windows` | nobody. The PC's old UE 5.8 working branch, kept as an archive: never build, commit, merge or open it in 5.9 |
| `dev` | both machines. It is the shared integration branch on GitHub |
| `main` | production. It is updated only by *Promote to main* below |

### Which machine am I on?

Work this out before any git operation. Never guess from a branch name.

- `uname -s` prints `Darwin`: this is the Mac, and the working branch is **`mac`**.
- `uname -s` prints something starting with `MINGW`, `MSYS` or `CYGWIN`, or `$env:OS` / `%OS%` is `Windows_NT`: this
  is the PC, and the working branch is **`ue59`** (not `windows`, the archived 5.8 line).
- Anything else: stop and ask the owner.

### Hard rules

- **Never touch the other machine's branch.** On the Mac, do not check out, commit to, merge from, merge into, rebase,
  push, delete or reset `ue59` (or the archived `windows`). On the PC, the same applies to `mac`. The other machine's
  work reaches you only through `dev`. (Reading a commit of it for the compile check of *Push to dev* step 3,
  `--rev <sha>`, checks nothing out and is allowed.)
- Commit only on this machine's working branch. Never commit directly on `dev` or `main`: they move only by merging.
- Never force-push, and never rewrite history that has been pushed (no `--force`, `reset --hard` to an older commit of
  a pushed branch, or rebase of `dev` or `main`).
- Never update `main` unless the owner explicitly asks for it (see *Promote to main*).
- Push the working branch only when the owner asks for a backup.
- If this machine's working branch does not exist yet, create it from the latest `dev`:
  `git fetch origin && git checkout -b <mine> origin/dev`. If `origin/<mine>` exists (an earlier backup), use
  `git checkout -b <mine> origin/<mine>` instead, then sync it with *Sync with dev*.

`<mine>` below means `mac` or `ue59`, whichever this machine is.

## "Sync with dev" / "pull dev" / "get the latest"

Bring the other machine's work into this machine's branch. Do this without being asked at the start of a work session
and as the first part of *Push to dev*.

1. Find `<mine>`, then run `git checkout <mine>`.
2. Uncommitted changes: if they are the work in progress, commit them on `<mine>` first, or stash them and restore them
   after step 4. If it is unclear what they are, ask.
3. Run `git fetch origin`, then check whether `dev` has anything new: `git log --oneline <mine>..origin/dev`.
   - If nothing is listed, the branch is already up to date. Say so and stop here.
   - If commits are listed, tell the owner what came in (the commits, and the main files touched:
     `git diff --stat <mine>...origin/dev`).
4. Merge `origin/dev` into `<mine>`: `git merge origin/dev`.
   - Conflicts in text files (code, config, docs): resolve them so both sides' intent survives, build, and explain
     what was resolved.
   - Conflicts in binary files (`.uasset`, `.umap`, images, sounds): they cannot be merged. Stop and ask the owner
     which side to keep.
5. Also move the local `dev` up to date: `git branch -f dev origin/dev`. This is only safe when the local `dev` has
   nothing that `origin/dev` lacks, so first check that `git log --oneline origin/dev..dev` is empty. If it is not
   empty, stop and report.
6. If the merge brought in changes to `Source/`, `Config/` or `*.uproject`, compile the editor target before carrying
   on. On the Mac: `sh Tools/mac/editor.sh build` (the editor must be closed; its exit code is the compiler's). If the
   editor is open, do not quit it: `sh Tools/mac/compile_check.sh` compiles a temporary copy of `Source/`, `Config/`
   and `SovereignRealms.uproject` (the editor and the game targets) and deletes it, touching nothing of the live
   project. On Windows: the build command of this file's header (`sr_build59.ps1`), or
   `Tools\windows\compile_check.ps1`, the same temporary-copy compile with MSVC.

## "Push to dev"

Integrate this machine's work into `dev` and publish it so the other machine can pull it. The owner does not need to
say anything about pulling first. Always check for new work on `dev` yourself.

1. Run *Sync with dev* steps 1 to 6 above. These commit any pending work on `<mine>` and merge any new `dev` commits
   into `<mine>`.
2. If `git log --oneline origin/dev..<mine>` lists nothing, there is nothing to push. Say so and stop.
3. Make sure it builds, **with both compilers**. If anything under `Source/`, `Config/` or `*.uproject` changed since
   `origin/dev` (`git diff --stat origin/dev..<mine> -- Source Config '*.uproject'`), the candidate commit
   (`git rev-parse --short <mine>`) must compile with Clang on the Mac and with MSVC on the PC before `dev` moves:
   code that one compiler takes can fail on the other (a local shadowing a field stopped the Mac build of a `dev`
   that the PC had pushed, on 4 Dec 2026).
   - This machine: the compile from step 6 of *Sync* must have passed on exactly that commit. For the committed
     state alone, whatever is in the working tree: `sh Tools/mac/compile_check.sh --rev <mine>` (the PC:
     `Tools\windows\compile_check.ps1 -Rev <mine>`). Both build the editor and the game targets; add `--no-unity` /
     `-NoUnity` when files were added or includes changed.
   - The other machine: publish the candidate without moving `dev` (`git push origin <mine>`, the working branch's
     backup; allowed here without being asked), and have the other machine run its compile check on that commit:
     `git fetch origin`, then `compile_check.ps1 -Rev <sha>` on the PC or `sh Tools/mac/compile_check.sh --rev <sha>`
     on the Mac. That reads the commit's files into a temporary folder; it does not check out or merge the other
     machine's branch. The PC is a linked environment of the Mac's agent, and the reverse: delegate the step there.
   - If the other machine cannot be reached, stop and tell the owner; do not advance `dev` on one compiler alone
     unless the owner says so.
   Do not push a `dev` that does not compile on both.
4. Update `dev` with a fast-forward only. `<mine>` already contains `origin/dev`, so this cannot create a merge commit:

   ```sh
   git checkout dev
   git merge --ff-only origin/dev
   git merge --ff-only <mine>
   ```

   If either `--ff-only` refuses, something moved meanwhile. Go back to `<mine>` and run *Sync with dev* again. Do not
   fall back to an ordinary merge on `dev`.
5. Push: `git push origin dev`. This also uploads the Git LFS files and can take a long time for big asset changes.
   - If it is rejected as non-fast-forward, someone pushed meanwhile. Run `git checkout <mine>`, then *Sync with dev*,
     then repeat from step 4.
   - If the connection drops during the LFS upload, run `git lfs push origin dev` (it skips what is already there),
     then `git push origin dev` again.
   - If it fails on the LFS quota, stop and tell the owner. Never move LFS files into ordinary git to get around it.
6. Run `git checkout <mine>` and report:
   - what came in from `dev` (if anything);
   - what went out: the commits;
   - the new `dev` commit (`git rev-parse --short dev`), which the other machine will get at its next sync.

## "Promote to main" / "push to main"

Only when the owner asks for it explicitly. `main` must end up on a `dev` commit that was tested on both macOS and
Windows.

1. Run `git fetch origin` and confirm `origin/dev` is the commit the owner tested on both machines. Show
   `git rev-parse --short origin/dev` and ask if that has not been said. If anything was merged into `dev` after the
   tests, it has to be tested again on both machines first.
2. Update `main` with a fast-forward only, to exactly that commit:

   ```sh
   git checkout main
   git merge --ff-only origin/main
   git merge --ff-only origin/dev
   git push origin main
   git checkout <mine>
   ```

   If the `--ff-only` refuses, `main` has commits that `dev` lacks. Stop and report. The fix is to merge `main` into
   `dev` through a working branch and test that commit on both machines again.

## Adding or redesigning a troop, ship or building

The in-game Stats screen (Settings > STATS) must show every one, with its numbers and a picture of how it looks now
(the owner, 10 Dec 2026: "the stats page needs to be updated whenever we add a new troop"). In the same piece of
work that adds or redesigns one:

1. Its card in `Source/SovereignRealms/VLHUDStats.cpp` (`Troops()` or `Buildings()`), every number read from the
   rules (`VLRules`, `VLBuild::Specs`, `UVLHarbours::Offers`, its class's defaults), never typed in.
2. Its clean render: `Tools/blender/render_clean.py` (a new one: a line in `ITEMS`), `-- <Name> Enemy_<Name>`.
3. Its cell: its name at the END of `CELLS` in `Tools/codex_atlas.py` and of `ECell` in `VLHUDStats.cpp`; then
   `python Tools/codex_atlas.py` and the import (`ONLY=['T_UI_CodexPortraits']`, README: Stats).
4. `python Tools/check_stats.py` must pass. Both compile checks run it, so a unit without its card stops `dev`.

## Everything else

How to build, package, test and make art is in `README.md`.
