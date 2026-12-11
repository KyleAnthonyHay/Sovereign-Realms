# Instructions for coding agents

Sovereign Realms is a Windows-only Unreal Engine 5.9 C++ RTS, developed on one PC.
The working checkout is `C:\Dev\SRW-ue59`, normally on `ue59`. Read `Docs/UE59/AUDIT.md`
for migration history and `README.md` for setup, tools, gameplay and art workflows.
Mac support was retired on 11 Dec 2026; no Mac builds, optimisation or testing are required.

## Branches and local work

| Branch | Purpose |
| --- | --- |
| `ue59` | Normal working branch; `origin/ue59` is its published backup. |
| Task branches (for example `misc`) | Scoped changes based on the current working branch. |
| `dev` | Integration: advances by fast-forward to tested work. |
| `main` | Production: advances by fast-forward from tested `dev`, only on explicit promotion. |
| `windows` | Historical UE 5.8 archive. Never build, save assets, or develop there with 5.9. |

Never force-push or rewrite published history. Commit on `ue59` or a task branch, never directly on
`dev` or `main`. Pushing the working branch requires the owner's request, or is part of a requested integration.
Promoting to `main` requires the owner's explicit request. Do not change engine versions casually: assets saved
in 5.9 cannot be opened by 5.8. `C:\Dev\SovereignRealms` is the old 5.8 checkout.

The shared index may be stale after agent work with private indexes. Before checkout or merge, run
`git reset -q` (index only) and inspect `git status`. Preserve unrelated work; stage only the task's files.
Never commit `Source/SovereignRealms/VLOnlineKeys.h`, secrets, or tooling-generated `MI_Val2_water*` changes.
Commit messages end with `Co-Authored-By: GPT-6.1 Sol (OpenAI Codex) <noreply@openai.com>`.

## Build, package and run

Check for running `UnrealEditor.exe` or `SovereignRealms*.exe` before building. Do not close the owner's running
session without authorisation. If `C:\Dev\ThermalWatchdog\OVERHEAT.flag` exists, pause builds until it is gone.
Use the shared lock for all builds and packages:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\SR-batch-1201\sr_build59.ps1 -Root C:\Dev\SRW-ue59
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\SR-batch-1201\sr_build59.ps1 -Root C:\Dev\SRW-ue59 -Target SovereignRealms -Config Development
powershell -NoProfile -ExecutionPolicy Bypass -File C:\Dev\SR-batch-1201\sr_build59.ps1 -Root C:\Dev\SRW-pkg -Package Shipping
```

The default target is `SovereignRealmsEditor Win64 Development`. A Shipping package compiles the game target,
cooks, stages and packages in that checkout's `Builds\Windows\SovereignRealms`. Keep packaging in a separate,
detached `C:\Dev\SRW-pkg` checkout when the installed build must stay untouched. Confirm its ignored
`VLOnlineKeys.h` exists before packaging; without it online play is compiled out. Verify the expected product
ID exists as UTF-16 in the inner Shipping executable using `Contains()`, printing only the boolean.

Run 5.9's `C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe` with the `.uproject`
and `<map> -game`. `Tools/vl_env.py` and `Tools/windows/_env.ps1` resolve the engine from `EngineAssociation`.
`Tools/windows/compile_check.ps1 -Rev <sha> [-NoUnity]` is an optional source-only MSVC check; use the shared lock
to avoid concurrent builds. `python Tools/check_stats.py` must pass when integrating code or content changes.

For performance-sensitive changes use `Tools/perf_bench_ue59.py` or `Tools/perf_game.py`: fixed graphics preset,
verified output resolution, cap off, identical scenes/settings and three runs; compare medians and run-to-run noise.

## Sync with dev

1. Preserve pending work, then check out `ue59` (or continue the task branch).
2. `git fetch origin`, inspect `git log --oneline HEAD..origin/dev` and `git diff --stat HEAD...origin/dev`.
3. Merge new `origin/dev` commits into the working branch. Resolve text conflicts with both intents intact.
   Binary asset conflicts need the owner's choice; do not silently select a version.
4. If code, config or the project changed, build with MSVC and run the appropriate smoke checks.
5. Update local `dev` by fast-forward only; preserve any local-only commits. Never reset a branch backward.

## Push to dev

1. Sync first. Inspect the candidate changes against `origin/dev`.
2. Test the exact candidate commit on Windows. For source/config changes, compile Development and Shipping,
   run `Tools/check_stats.py`, and check the affected flows. No second-machine or Clang gate remains.
3. With a clean index and unrelated work preserved:

   ```powershell
   git checkout dev
   git merge --ff-only origin/dev
   git merge --ff-only <tested-working-branch>
   git push origin dev
   git checkout ue59
   ```

4. If fast-forward fails, integrate the missing commits on the working branch and retest. Never substitute an
   ordinary merge on `dev`. If a push is rejected, stop and report; never force-push or bypass an LFS quota.
5. Report what came in, what went out and the published SHA. Fast-forward `ue59` to integrated task work as needed.

## Promote to main

Only on the owner's explicit request. Fetch, confirm `origin/dev` is exactly the tested candidate, then:

```powershell
git checkout main
git merge --ff-only origin/main
git merge --ff-only origin/dev
git push origin main
git checkout ue59
```

If main has unique commits, stop and report: merge them into a working branch, test, then integrate again.
Any code/config/content changes after testing require retesting. Report final remote SHAs.

## Retiring task worktrees

Prove each branch tip is contained in the integrated candidate (`git merge-base --is-ancestor`) before deleting
it with `git branch -d`. Keep and list every unmerged branch. Preserve dirty/untracked work in an external archive
before removing a merged checkout. Inspect reparse points before recursive removal: worktrees can have a `Content`
junction to real shared game content. Unlink the junction itself first, without traversing its target. Never run
recursive delete or `git clean` through a junction. Never delete game assets as part of branch maintenance.
Do not remove `C:\Dev\SRW-ue59`, `C:\Dev\SRW-pkg`, `C:\Dev\SovereignRealms`, `C:\Dev\SRWaterDemo` or
`C:\Dev\SRCombatSim`. Keep portfolio/media and gameplay-proposal branches unless the owner explicitly requests otherwise.

## Adding or redesigning a troop, ship or building

The in-game Stats screen (Settings > STATS) must show every one with current numbers and a picture.
In the same change:

1. Update its card in `Source/SovereignRealms/VLHUDStats.cpp` (`Troops()` or `Buildings()`), with every number read
   from rules (`VLRules`, `VLBuild::Specs`, `UVLHarbours::Offers`, defaults), never duplicated literals.
2. Render it cleanly with `Tools/blender/render_clean.py` (add new names to `ITEMS`), `-- <Name> Enemy_<Name>`.
3. Append its cell to `CELLS` in `Tools/codex_atlas.py` and `ECell` in `VLHUDStats.cpp`; rebuild the atlas and
   import `ONLY=['T_UI_CodexPortraits']` as described in the README.
4. Run `python Tools/check_stats.py` successfully before integration.
