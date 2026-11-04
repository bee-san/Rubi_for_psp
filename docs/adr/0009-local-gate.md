# 0009: The merge gate is `tools/gate.sh`

**Context.** The repository starts private, and GitHub Actions do not run on the owner's private repositories
(billing; fleet rules 2026-10-13 08:35Z). The owner also prefers fast local gates to waiting for CI (Rubi for
Vita, 2026-10-26).

**Decision.** `tools/gate.sh` runs every lane on the exact head to merge: host tests (gcc and clang,
ASan/UBSan), the release and self-test PSP builds with their gates (pages vs the ledger, imports, stacks), the
ledger checker, and the PPSSPP-headless tests. A PR merges only on `GATE: PASS`, with the lines pasted into
its body. `.github/workflows/ci.yml` runs the same lanes and is kept working for when Actions run.

**Consequences.** Merges do not wait for CI. The gate must be reproducible: pinned toolchain and emulator,
fetched by scripts with sha256 checks.

**Alternatives.** Waiting for Actions (they do not run here).
