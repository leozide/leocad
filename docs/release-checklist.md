# New Release Checklist

> Commit relevant release changes after each related phase, keeping each commit limited to that phase and using a clear message. Suggested groups include minifig settings, CI/library links, and version/documentation updates. Keep this checklist uncommitted when it is being used as private working notes. Do not mark steps as completed in this file.

1. Update Minifig Wizard settings:
   - Go to [MLCad INI Download](https://www.ldraw.org/mlcad-ini-download.html) and download the latest ZIP file.
   - Unzip it and update `resources/minifig.ini` with the new `MLCad.ini`.
   - Keep the existing minifig sections; exclude unrelated sections such as `[SCAN_ORDER]` and `[LSYNTH]`.
   - Keep the version, support, and acknowledgements comments at the top; trim other comments and extra spaces.

2. Update color definitions:
   - Download [`LDConfig.ldr`](https://library.ldraw.org/library/official/LDConfig.ldr).
   - Copy it to `resources/ldconfig.ldr`.

3. Update `resources/ldraw.xml`

4. Update `resources/traintrack.json`

5. Update Parts Library:
   - Go to [LDraw library updates](https://library.ldraw.org/updates?latest) and download `complete.zip`.
   - Rename it to `library.bin`.
   - Zip `library.bin` as `Library-YY.MM.zip`, using the month and year shown on the updates page.
   - Verify the resulting ZIP contains the complete, valid `library.bin` and is not truncated.
   - Open the latest GitHub release in the default web browser and open the generated ZIP in the default file browser.
   - Manually upload the resulting ZIP to the latest GitHub release.
   - For AppVeyor packages, update `tools/setup/library-sources.json` with the LDraw release, the versioned `Library-YY.MM.zip` release asset URL and SHA-256, and the `leozide/shadow` commit and archive URL.
   - Compute Shadow's `files_sha256` from the files under `p/` and `parts/` and the root `LICENSE.md` and `README.md`. In path order, append each file's UTF-8 path relative to the repository root, a NUL byte, and the binary SHA-256 of its uncompressed contents. Hash that combined byte stream.
   - Update the library ZIP link in `.github/workflows/continuous.yml` to the old release.

6. Update the release version in the current `YY.MM` format:
   - `leocad.pro`
   - `common/lc_global.h`
   - `common/Info.plist`
   - `snapcraft.yaml`
   - `leocad.spec`
   - `PKGBUILD`
   - `tools/setup/org.leocad.LeoCAD.appdata.xml`
   - In `tools/setup/org.leocad.LeoCAD.appdata.xml`, add the new release entry; do not replace the existing release history.

7. Update translations

8. Update `docs/README.md` and `docs/leocad.1`

9. Configure the release build and artifacts:
   - Set skip_tags to false in `appveyor.yml`.
   - [Check the Python API and editor stub](python-architecture.md#regenerate-the-python-api) against the release bindings before tagging.
   - Verify the [package audit](python-dependencies.md#desktop-packages) for each Python-enabled build. AppVeyor audits packages but skips the installed-package tests.
   - Run the [local package tests](python-dependencies.md#local-package-tests) on offline desktops without a separate Python installation. Check Windows upgrade and uninstall, both macOS architectures and Linux relocation.
   - Confirm the examples and stub match the release, conflicting Python settings do not affect imports, missing runtime files fail as expected, and the console opens and closes normally.
   - Add a GitHub tag for the new release.
   - Rename the packages uploaded by AppVeyor.
   - Download and save Windows symbols.

10. Create release notes:
   - Check for changes with `git log vYY.MM..HEAD`.

11. Update the website:
   - Update the version history on the website.
   - Add the new version and parts to `updates.txt`.
   - Update download links.

12. Complete post-release CI cleanup:
   - Remove the build-on-tags setting from `appveyor.yml`.
   - Update the library ZIP link in `.github/workflows/continuous.yml` to the new release.

13. Update the [official Flathub LeoCAD repository](https://github.com/flathub/org.leocad.LeoCAD):
   - If you do not have write access, fork this official repository; do not use a fork of the generic `flathub/flathub` repository.
   - Update [`org.leocad.LeoCAD.json`](https://github.com/flathub/org.leocad.LeoCAD/blob/master/org.leocad.LeoCAD.json) to the new LeoCAD tag, commit, and library ZIP URL.
   - Update files under [`patches/`](https://github.com/flathub/org.leocad.LeoCAD/tree/master/patches) if required, then submit the Flathub changes.

14. Update the Homebrew cask:
   - Update [`Casks/l/leocad.rb`](https://github.com/Homebrew/homebrew-cask/blob/HEAD/Casks/l/leocad.rb) in the Homebrew cask repository.
   - Set the new version and SHA-256 for `LeoCAD-macOS-YY.MM.dmg`.
   - Resolve the current Gatekeeper issue if it still disables the cask.

15. Update the Windows package manager:
   - Update package ID `LeonardoZide.LeoCAD` in `microsoft/winget-pkgs`.
   - Use the [existing manifest folder](https://github.com/microsoft/winget-pkgs/tree/master/manifests/l/LeonardoZide/LeoCAD/25.09) as the template and add the new three-file manifest set under `manifests/l/LeonardoZide/LeoCAD/<version>/`.
   - Follow the [WinGet authoring instructions](https://github.com/microsoft/winget-pkgs/blob/master/doc/Authoring.md), validate the manifest, and submit a pull request.

16. Update Snapcraft on Linux:
   - Update `snapcraft.yaml` for the release: set `version` to `YY.MM` and pin the `leocad` source archive to the new `vYY.MM` tag instead of `master`.
   - Verify that `parse-info` matches the AppStream metadata filename installed by `leocad.pro` at that tag.
   - Run `snapcraft --use-lxd`.
   - Upload the resulting snap with `snapcraft upload --release=stable mysnap_latest_amd64.snap`.
