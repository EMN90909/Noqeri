import test from 'node:test'
import assert from 'node:assert/strict'
import { readFile } from 'node:fs/promises'

const read = file => readFile(new URL('../' + file, import.meta.url), 'utf8')

test('SDK patch version is 0.1.6.1; language compatibility remains 0.1.6', async () => {
  const checks = [
    ['CMakeLists.txt', /project\(noqeri VERSION 0\.1\.6\.1 LANGUAGES C CXX\)/],
    ['Include/noqeri/version.hpp', /NOQERI_COMPILER_VERSION = "0\.1\.6\.1"/],
    ['Include/noqeri/version.hpp', /NOQERI_LANGUAGE_VERSION = "0\.1\.6"/],
    ['project.nqon', /^version = "0\.1\.6\.1"$/m],
    ['Programs/version.noqeri', /nqLanguageVersionMinor\(\): int \{ return 1 \}/],
    ['Programs/version.noqeri', /nqLanguageVersionPatch\(\): int \{ return 6 \}/],
    ['scripts/qualify-release.mjs', /version: '0\.1\.6\.1'/],
    ['tests/release-qualification.test.mjs', /report\.version, '0\.1\.6\.1'/],
    ['Runtime/native/stash_pack.cpp', /m\.languageVersion\.empty\(\) \? "0\.1\.6"/],
    ['AndroidApp/app/build.gradle', /versionName '0\.1\.6'/],
    ['README.md', /Current hosted compiler: \x600\.1\.6\.1\x60/]
  ]
  for (const [file, pattern] of checks)
    assert.match(await read(file), pattern, 'incorrect active version in ' + file)
  // This is a trust artifact, not the active public toolchain version.
  const historicalDriver = await read('Compiler/selfhost/driver.noqeri')
  assert.match(historicalDriver, /nqCompilerVersionMinor\(\): int \{ return 7 \}/)
  assert.match(historicalDriver, /nqCompilerVersionPatch\(\): int \{ return 0 \}/)
})
