# Contributing

Start with a small, reproducible change. Document the Windows build, model family and relevant feature without serial numbers, IP addresses or private names. Follow [SECURITY.md](SECURITY.md) for sensitive reports.

Use C++20 with English identifiers. Follow JCDS with Russian comments explaining function purpose, units, ownership, failure modes and the reasons behind hardware-specific behavior. Keep network and DDC/CI work off the UI thread. Route commands through the device manager. Do not infer success from sending a request.

## Checks

Build with `build.cmd` and run `test.cmd` in a clean Windows x64 checkout. Tests in `tests/` use synthetic pairing data for offline DPAPI checks. The unqualified test script does not change monitor or TV settings. Hardware diagnostics, including `test.cmd --live`, are separate. Review each diagnostic and obtain the device owner's permission before running it. Do not publish raw diagnostic output.

## Release checklist

1. Update `installer/version.txt`, the change log and examples in both READMEs. Keep the existing AppId. Review the diff, staged file list, images and Git history for sensitive content.
2. Run the checks and `.\installer\BuildRelease.ps1`. For signing use the certificate store parameters described in [the packaging guide](installer/README.md). Never commit a certificate, private key or token.
3. Test install, start, upgrade, data retention and removal. Verify the SHA-256 of the versioned installer against `dist/SHA256SUMS.txt`. Review the executable payload separately.
4. After approval, push the reviewed commit on main. Wait for Windows CI. Create an annotated tag matching the version and push just that tag. Never move a published tag.
5. The tag workflow verifies the version and stores the two release files in the windows-x64 artifact. It has read-only repository access. Create a GitHub Release manually from the tag, attach the tested EXE and checksum from the **same build**, and describe device and signing limitations. Do not mix local and CI checksums.
6. Verify public access and hash a fresh download. Retain the previous verified installer for rollback.
