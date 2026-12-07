# Noethric Windows SDK installer

The default downloadable setup executable is a custom native NSIS wizard, not the stock CPack NSIS screen. The UI uses the Noqeriweb favicon, Noethric publisher information, black/yellow accent, a welcome page, folder selection, a progress page and a completion page with an SDK terminal launcher. It installs offline per-user without elevation, does not change the global or persistent user PATH, and can create a Start menu terminal shortcut. The terminal sets PATH for that session. It refuses a nonempty destination or an already registered installation; uninstall first for an upgrade. Uninstall removes only enumerated packaged files, leaving unrelated user data in place. MSI remains the existing enterprise deployment alternative.

Build from an already tested staging directory using PowerShell 7 and NSIS 3.x:
```powershell
./scripts/installer/build-windows.ps1 -Stage stage -Output artifacts/noqeri-sdk-0.1.5.6-windows-x86_64-setup.exe -Version 0.1.5.6 -Target windows-x86_64
```

The full distribution pipeline silently installs the exact staged SDK, compares SHA-256 of installed files, executes the installed compiler, verifies Noethric registration and checks uninstall preserves unrelated data. Official tagged setups remain subject to the existing Authenticode signing, malware checks, provenance and release manifest gates. The NSIS generated uninstaller is covered by the signed outer setup but is not independently Authenticode-signed. Visual publisher metadata does not establish trusted certificate identity. Interactive visual inspection remains a separate manual acceptance check.
