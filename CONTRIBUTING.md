# Contributing to MAKO

Thank you for contributing to MAKO. Contributions should preserve MAKO's open-source licensing, upstream lineage, protected-input boundary, and evidence-driven engineering workflow.

## Contribution license

Unless a contribution explicitly identifies compatible third-party material and its license, submitting a contribution to MAKO means that you license it under GPL-3.0-or-later, the same outbound license used by the project. You represent that you have the right to submit the contribution under those terms and that it does not knowingly include material you are not permitted to distribute.

Existing third-party notices remain applicable to inherited code. Do not remove or replace copyright, license, authorship, or attribution records. Identify newly incorporated third-party material in `THIRD_PARTY_NOTICES.md` and include its required license text in the relevant package.

## Protected and proprietary inputs

Never commit or attach `Lossless.dll`, extracted Lossless Scaling models or shaders, licensed application files, credentials, game assets, ROMs, crash dumps containing private data, or other protected binary payloads. MAKO's tests use synthetic unlicensed fixtures. Run `./scripts/check-protected-inputs.sh` before submitting changes that affect packaging, model inspection, shaders, or test data; it scans the staged files, and the pre-commit hook from `just install-hooks` runs it automatically. If you change the scanner, also run `./scripts/test-protected-inputs.sh`.

## Visual and generated material

For artwork, icons, screenshots, audio, generated media, and other non-code contributions, record the creator, source, creation method, modifications, and license in `ASSET_PROVENANCE.md`. Disclose AI-assisted creation and any input assets. Do not submit third-party marks or source material without permission or a documented legal basis.

Generated files must be updated through their owning generator. Do not edit generated configuration bindings, localization bundles, embedded SPIR-V, or build outputs independently.

## Contributor gallery

The README gallery is generated from commit authors and `Co-authored-by` trailers on the current branch. After adding contributor work, add any new commit author or co-author name under its GitHub login in `scripts/contributors.json`, then run `python3 scripts/update-contributors.py` and include the README update. Multiple commit names can point to one account. The optional `additional_logins` list credits contributors who are not represented in Git history. Run `python3 scripts/update-contributors.py --check` to verify freshness; do not edit the generated gallery directly.

Use an email address the co-author has linked to their GitHub account, such as their GitHub-provided `noreply` address, so GitHub can attribute the commit. [GitHub co-author attribution](https://docs.github.com/en/pull-requests/how-tos/commit-changes/creating-a-commit-with-multiple-authors)

AI co-author trailers do not identify human GitHub accounts for the gallery. For any such trailers retained in Git history, register their exact name and email in `nonhuman_coauthors`; other unmapped authors and co-authors still fail the freshness check.

Profile pictures use each contributor's GitHub avatar. To refresh cached pictures, increase `avatar_revision` in `scripts/contributors.json` (for example, to today's date as `YYYYMMDD`) and regenerate the gallery. Keep this revision fixed between refreshes so freshness checks remain deterministic.

## Validation

Follow [AGENTS.md](AGENTS.md) and [TESTING.md](TESTING.md) for architecture, formatting, test selection, package verification, and real-hardware evidence. A contribution should state what passed and what was not tested without presenting skipped hardware coverage as evidence.

## Inactive bug reports

The [MAKO Cleaner workflow](.github/workflows/close-inactive-issues.yml) closes open issues labeled `bug` after more than seven days without activity. It leaves unlabeled issues, other issue categories, and pull requests untouched. Issues labeled `enhancement` or `question` are exempt even when they also carry `bug`; labels and activity are checked again before closure.
