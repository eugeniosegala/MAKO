---
name: mako-maintenance-audit
description: Audit MAKO maintenance against MAINTENANCE.md. Research upstream releases and interface changes, run focused local checks, and identify required updates or missing validation. Use for project-wide, dependency-specific, or pre-release maintenance reviews.
---

# Audit MAKO maintenance

Use [MAINTENANCE.md](../../../MAINTENANCE.md) as the source of truth for what to review, when, and where each dependency, interface, or validation obligation is owned. Work from the current MAKO checkout under [AGENTS.md](../../../AGENTS.md). An audit produces findings and recommended actions. Apply fixes when the user also asks for them.

## Establish the baseline

- Identify the checked-out branch, commit, and worktree state. Read the maintenance checklist and [FOLLOW-UPS.md](../../../FOLLOW-UPS.md). For a named dependency, release channel, or component, include its dependent contracts. For a general audit, account for every checklist row, combining rows that share a review trigger or source.
- Open the linked version owners and any existing compatibility review or QA evidence. Use the last recorded review or the exact checked-in pin as the comparison point. State the window or versions compared and flag any missing baseline. For system-provided dependencies, identify the relevant shipped build or channel using package or runtime evidence.

## Check upstream

- Search online for in-scope upstream changes and open the primary sources. Start with the links in the checklist and owning guides, then use official release notes, package metadata, tagged source, or commit diffs for the deployed or proposed version. Check SteamOS and Steam client releases independently when their rows apply, and cover Stable plus relevant Beta or Preview announcements.
- Compare changes in the interfaces MAKO uses against the owning code, documented support and compatibility assumptions. For unclear or high-impact changes, inspect the relevant upstream diff at a resolved tag or commit. Use the owning guide's review procedure where one exists. A version gap is actionable when there is a concrete compatibility, support, or delivery reason to update.
- Check whether each in-scope follow-up trigger has actually occurred in its specified channel or build. Where sources are inaccessible or a package cannot be tied to a release, record the unresolved fact and continue with the available evidence.

## Run focused checks

- Select a small set of local read-only freshness and portable contract checks from the affected checklist rows and [TESTING.md](../../../TESTING.md). Run the best available checks for the highest-risk boundaries, including a baseline check for the requested scope when upstream research reveals no relevant change. Record each command, result, and any limiting prerequisite.
- Where a finding depends on actual runtime, package, or hardware behavior, use the owning validation path when the matching environment, inputs, and authorization are available. For a pre-release audit, use the applicable [candidate qualification guidance](../../../HOW_TO_RELEASE.md#qualify-the-candidate). Mark skipped or unavailable checks explicitly, with the exact build, platform, or test row still needed.

## Report findings

Lead with any required change and who or what owns it. For each action, cite the upstream version or commit and source, name MAKO's affected path or assumption, and give the smallest fix or validation that would resolve it. State which reviewed areas need no action, with the evidence that supports that call. Include test results and coverage gaps, and identify any tests that need a particular package or hardware setup. Keep dated findings in the report or the existing evidence owner when asked to record them. Update [MAINTENANCE.md](../../../MAINTENANCE.md) when a maintenance responsibility or review trigger changes.
