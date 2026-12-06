# Using this template

1. Create a repository from the template:

   ```bash
   gh repo create MY-PROJECT --template OWNER/project-template --public --clone
   cd MY-PROJECT
   ```

2. Replace the placeholders:

   - `README.md`: project name, one-line description, Status table, Install, Limitations.
   - `.github/CODEOWNERS`: replace `@OWNER` with your GitHub user or team.
   - `.github/labels.yml`: rename the `area:*` labels to match the project.
   - `scripts/ci.sh`: remove the TODO block and add the real build and test commands.
   - `LICENSE.TODO`: choose a license, write `LICENSE`, delete `LICENSE.TODO`.

3. Push once, then configure the repository:

   ```bash
   git push -u origin main
   ./scripts/bootstrap.sh OWNER/MY-PROJECT            # dry run
   ./scripts/bootstrap.sh OWNER/MY-PROJECT --apply    # change settings
   ```

   `--apply` enables squash-only merge, deletes the branch on merge, turns on secret scanning,
   push protection and Dependabot security updates, creates rulesets for `main` and `v*` tags,
   creates the `v0.1.0` and `v1.0` milestones, and syncs labels.

4. Pick the CI to keep. `scripts/ci.sh` runs on every push and pull request and is the check that
   `main` requires. Add stack-specific workflows (path-filtered) beside it rather than replacing it.

5. Open the first issue and milestone. Use the issue forms; the PR template links issues with `Closes #`.

## Notes

- Rulesets on a private repository require GitHub Pro (or Team/Enterprise).
- Secret scanning on a private repository may require GitHub Advanced Security.
- `scripts/bootstrap.sh` changes settings only with `--apply`; the dry run prints commands and calls no API.
- The release workflow runs on a `v*` tag; `workflow_dispatch` is a dry run that does not publish.
