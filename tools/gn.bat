@echo off
rem Raya: runs tools\gn.ray on the bootstrap Raya (tools\sdks\dart-sdk), as tools/gn does on macOS and Linux.
"%~dp0sdks\dart-sdk\bin\raya.exe" --packages="%~dp0empty_package_config.json" "%~dp0gn.ray" %*
