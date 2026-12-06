# Contributing

## Commit convention

[Conventional Commits](https://www.conventionalcommits.org/): `type(scope): imperative summary`

- `type` (lowercase): `feat`, `fix`, `ci`, `build`, `docs`, `chore`, `refactor`, `perf`, `test`
- `scope` (optional): the area you touched, for example `api`, `ui`, `ci`
- subject: imperative mood, no trailing period, at most 72 characters
- body (optional): wrapped at 72 columns, explains why

Example: `fix(api): return 404 for a missing record instead of 500`

## Pull requests

- Title must follow Conventional Commits; the `pr-title` workflow checks every pull request.
- One branch per change. Do not merge `main` into your branch to resolve conflicts; rebase instead.
- Merge is squash-only, so the PR title becomes the commit on `main`.
- Fill the PR template: summary, `Closes #<issue>`, and how it was verified (CI run URL or test output).
- Never commit secrets, personal information, logs with identifiers, or third-party proprietary binaries.

## Issues and labels

- Every bug, feature and planned task gets an issue. A plan that is "for later" lives in an issue, not in chat.
- Labels: `bug`, `enhancement`, `documentation`, `chore`; `area:research`, `area:camera-hal`,
  `area:framework`, `area:tooling`, `area:ci`; plus `performance`, `good first issue`,
  `help wanted`, `blocked`.
- `.github/labels.yml` is the source of truth; `sync-labels` applies it on `main`.

## Release and versioning

- [Semantic Versioning](https://semver.org/): `0.x` is experimental and may break between minor versions;
  `1.0.0` is the first stable release.
- A release is a `v*` tag. Pushing it runs `release.yml`, which builds from that commit, writes
  `SHA256SUMS.txt`, and publishes a GitHub Release. Do not publish a release from a dirty tree.
- Run the workflow with `workflow_dispatch` first to check the build without publishing.

## License

Not chosen yet. Pick one before the first public release and record it here and in `LICENSE`; see
`LICENSE.TODO`. Keep the attribution and license of any upstream code you reuse in
"Credits & upstream licenses" in `README.md`.

## Setting up a new repository from this template

See [docs/USING-THIS-TEMPLATE.md](docs/USING-THIS-TEMPLATE.md).
