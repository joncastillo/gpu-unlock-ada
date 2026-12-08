param([string]$Gcc='gcc',[string]$Python='python',[string]$VcVars64,
 [string]$CaptureA='E:\AD104-PROBE\CAP0005.JSON',[string]$CaptureB='E:\AD104-PROBE\CAP0006.JSON')
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
 New-Item -ItemType Directory -Path build -Force | Out-Null
 & $Python tools/make_asus_fixture.py $CaptureA $CaptureB --out build/asus-fixture
 if($LASTEXITCODE -ne 0){throw 'ASUS capture fixture generation failed'}
 $flags=@('-std=c11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-misleading-indentation',
  '-D__KERNEL__','-DGU_UEFI_PORT','-DGU_ASUS_AD102_PROFILE','-DGU_ASUS_RELEASE_CANARY','-DGU_ENTRY_LATCHED_SS1_FULL',
  '-Icompat','-Ivendor/edk2/Include','-Ivendor/edk2/Include/X64','-ffreestanding','-fno-builtin','-fno-stack-protector',
  '-mno-stack-arg-probe','-mno-red-zone','-fshort-wchar','-fstack-usage')
 $sources=[ordered]@{
  asus_app='asus_app.c';asus_boot_io='asus_boot_io.c';asus_release='asus_release.c';port='port.c';
  asus_canary_compat='asus_canary_compat.c';checks='checks.c';asus_profile='asus_profile.c';sha256='sha256.c';
  runtime='runtime.c';format='format.c';vendor_vbios_610='vendor/vbios_610.c'
 }
 foreach($entry in $sources.GetEnumerator()) {
  & $Gcc @flags -c $entry.Value -o ('build/'+$entry.Key+'.o')
  if($LASTEXITCODE -ne 0){throw "Compile failed: $($entry.Value)"}
 }
 $hostFlags=@('-std=c11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-misleading-indentation',
  '-D_CRT_SECURE_NO_WARNINGS','-D__KERNEL__','-DGU_UEFI_PORT','-DGU_ASUS_AD102_PROFILE','-DGU_ASUS_RELEASE_CANARY',
  '-DGU_ENTRY_LATCHED_SS1_FULL','-Icompat','-Ivendor/edk2/Include','-Ivendor/edk2/Include/X64')
 & $Gcc @hostFlags tests/test_asus_canary.c sha256.c format.c -o build/test-asus-canary.exe
 if($LASTEXITCODE -ne 0){throw 'ASUS canary host-test compile failed'}
 & .\build\test-asus-canary.exe build/asus-fixture
 if($LASTEXITCODE -ne 0){throw 'ASUS canary host replay failed'}
 $vcvars=$VcVars64
 if(!$vcvars){
  $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
  if(!(Test-Path -LiteralPath $vswhere)){throw 'Pass -VcVars64 with the MSVC x64 setup script'}
  $vcvars=@(& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Auxiliary\Build\vcvars64.bat') | Select-Object -First 1
 }
 if(!$vcvars -or !(Test-Path -LiteralPath $vcvars)){throw 'MSVC x64 tools not found'}
 if($vcvars -match '["&|<>%^!\r\n]' -or $PSScriptRoot -match '["&|<>%^!\r\n]'){throw 'Unsupported command-shell path characters'}
 $objects=@($sources.Keys | ForEach-Object {'build\'+$_.ToString()+'.o'})
 $lines=@('@echo off',('call "'+$vcvars+'" >nul'),'if errorlevel 1 exit /b 1',('cd /d "'+$PSScriptRoot+'"'),
  ('link /nologo /subsystem:efi_application /entry:UefiMain /machine:x64 /nodefaultlib /incremental:no /fixed:no /dynamicbase:no /nxcompat:no /brepro /out:build\ASUS-4090-RELEASE-CANARY.EFI '+($objects -join ' ')),
  'exit /b %errorlevel%')
 Set-Content -LiteralPath build/link-asus-canary.cmd -Value $lines -Encoding ascii
 & $env:ComSpec /d /c ('"'+(Join-Path $PSScriptRoot 'build\link-asus-canary.cmd')+'"')
 if($LASTEXITCODE -ne 0){throw 'EFI link failed'}
 & $Python tools/verify_asus_canary.py
 if($LASTEXITCODE -ne 0){throw 'Canary verification failed'}
 $hashes=[ordered]@{}
 foreach($path in @($sources.Values)+@('Build-Asus-Canary.ps1','local/asus_boot_profile.h','port.h','profile.h','msi_release.h','boot_io.h')) {
  $hashes[$path]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
 }
 $binary='build/ASUS-4090-RELEASE-CANARY.EFI'
 [ordered]@{version='0.1.0';mode='asus-z790i-release-canary';binary='ASUS-4090-RELEASE-CANARY.EFI';
  sha256=(Get-FileHash -LiteralPath $binary).Hash.ToLowerInvariant();gpu_write_capability=$false;
  driver_release_capability=$true;pci_decode_restore_capability=$true;unlock_attempted=$false;
  target='10de:2684/1043:889a at 0000:01:00.0';source_hashes=$hashes;utc=[DateTime]::UtcNow.ToString('o')} |
  ConvertTo-Json -Depth 5 | Set-Content -LiteralPath build/asus-canary-manifest.json -Encoding utf8
 Write-Output (Join-Path $PSScriptRoot $binary)
} finally {Pop-Location}
