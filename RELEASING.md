# Releasing

Versions are `major.minor.patch`, followed by a suffix when the build isn't a release.

## What the numbers mean

The plugin SDK has the version of the player it comes with, so one version describes both.

The major number changes when the plugin interface or a file format changes in a way that older or
newer plugins and files can't cope with. A plugin built for another major version doesn't load, and
a settings file may need to move.

The minor number changes when the player gains features, including new plugin messages, functions
and roles. Each side leaves out what it doesn't know, so plugins keep working in both directions.

The patch number changes when a release only fixes bugs. Nothing in the plugin interface or in any
file format changes.

A plugin built for one minor version therefore works with every later minor version of the same
major version. A plugin that uses something added in a later minor version works with an earlier
player too, without the added part.

Before 1.0, the plugin interface may still change in a minor version. The release notes say when it
does, and plugins need a rebuild then. Version 1.0 is the first to keep the promise in the table.

## Kinds of build

| Version        | Kind                  | Published                            |
| -------------- | --------------------- | ------------------------------------ |
| `0.5.0-dev`    | In development        | Never                                |
| `0.5.0-beta.1` | Beta                  | As a pre-release                     |
| `0.5.0-rc.1`   | Release candidate     | As a pre-release                     |
| `0.5.0`        | Release               | As the latest release                |

`version.txt` holds the version of the build in the working tree. Between releases it is the next
version with `-dev`. A `-dev` build shows the commit it was configured at, such as `0.5.0-dev+abc1234`,
and makes no zip, so a build in development can't end up on the releases page.

## Making a release or a prerelease

1. Set `version.txt` to the exact version, such as `0.5.0` or `0.5.0-rc.1`.
2. Build the distribution and run the tests.

   ```powershell
   cmake --preset dist
   cmake --build --preset dist
   cmake --build build\dist
   ctest --test-dir build\dist
   ```

3. Commit `version.txt`, tag the commit `v` followed by the version, such as `v0.5.0-rc.1`, and push the tag.
4. On GitHub, make a release from the tag and attach `build/dist/tegumediaplayer-<version>.zip`.
   For a beta or a release candidate, check "Set as a pre-release".
5. Set `version.txt` to the next version with `-dev`, such as `0.6.0-dev`, and commit it.

The plugin SDK has its own zips from the `sdk` preset, `build/sdk/tegumediaplayer-sdk-<version>.zip`
and the same name ending in `-without-player`. Attach them to a release the same way.

## Update check

The player asks GitHub for the latest release, which never is a pre-release. A build tells the user
only when that release is newer than itself, so a release candidate is told about its release, and a
`-dev` build is told about a release of its own numbers or later.
