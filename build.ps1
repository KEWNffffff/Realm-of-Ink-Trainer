param(
    [switch]$BuildTests
)

$ErrorActionPreference = "Stop"

Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force -Path "build" | Out-Null

    $parentDir = Split-Path -Parent $PSScriptRoot
    $outExe = Join-Path $parentDir "Realm of Ink Lock HP Trainer.exe"

    Write-Host "[1/2] Compiling resource.rc..."
    & windres -c 65001 "src/app/resource.rc" -O coff -o "build/resource.res"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[2/2] Building Realm of Ink Lock HP Trainer.exe..."
    & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
        -municode -mwindows -static -static-libgcc -static-libstdc++ `
        "src/app/main.cpp" "src/ui/trainer_window.cpp" "src/core/aob_scanner.cpp" "src/core/process_patcher.cpp" "src/core/settings.cpp" `
        "build/resource.res" -o $outExe `
        -luser32 -lgdi32 -ldwmapi -lmsimg32 -lcomctl32 -lpsapi -lshell32 -ladvapi32
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "Built: $outExe"

    if ($BuildTests) {
        Write-Host "[Tests 1/3] Building build/mock_game_dll.dll..."
        & g++ -std=c++17 -O2 -Wall -Wextra -shared -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
            -static -static-libgcc -static-libstdc++ `
            "tests/mock_game_dll.cpp" -o "build/mock_game_dll.dll"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "[Tests 2/3] Building build/mock_target.exe..."
        & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
            -municode -static -static-libgcc -static-libstdc++ `
            "tests/mock_target.cpp" -o "build/mock_target.exe"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "[Tests 3/3] Building build/test_core.exe..."
        & g++ -std=c++17 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8 `
            -static -static-libgcc -static-libstdc++ `
            "tests/test_core.cpp" "src/core/aob_scanner.cpp" "src/core/process_patcher.cpp" "src/core/settings.cpp" `
            -o "build/test_core.exe" -lpsapi -ladvapi32
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "Built test binaries in: $PSScriptRoot\build"
    }
}
finally {
    Pop-Location
}
