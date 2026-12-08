param([string]$Gcc='gcc',[string]$Python='python',[string]$VcVars64,
 [string]$CaptureA='E:\AD104-PROBE\CAP0005.JSON',[string]$CaptureB='E:\AD104-PROBE\CAP0006.JSON',
 [string]$Assets='build\asus-assets',[string]$Memtest='build\memtest\memtest64.efi')
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
 & .\Build-Asus-Canary.ps1 -Gcc $Gcc -Python $Python -VcVars64 $VcVars64 -CaptureA $CaptureA -CaptureB $CaptureB
 if(!$?){throw 'Release-canary build/replay failed'}
 $flags=@('-std=c11','-O2','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-misleading-indentation',
  '-D__KERNEL__','-DGU_UEFI_PORT','-DGU_ASUS_AD102_PROFILE','-DGU_AD104_TRANSACTION','-DGU_ENTRY_LATCHED_SS1_FULL',
  '-Icompat','-Ivendor/edk2/Include','-Ivendor/edk2/Include/X64')
 $firmwareFlags=@($flags+@('-ffreestanding','-fno-builtin','-fno-stack-protector','-mno-stack-arg-probe','-mno-red-zone','-fshort-wchar','-fstack-usage'))
 $sources=[ordered]@{
  asus_app='asus_app.c';asus_boot_io='asus_boot_io.c';asus_release='asus_release.c';port='port.c';compat='compat.c';
  checks='checks.c';asus_profile='asus_profile.c';sha256='sha256.c';runtime='runtime.c';format='format.c';
  vendor_unlock_610='vendor/unlock_610.c';vendor_prep_610='vendor/prep_610.c';vendor_layout_610='vendor/layout_610.c';
  vendor_vbios_610='vendor/vbios_610.c';vendor_gfw_eval='vendor/gfw_eval.c'
 }
 foreach($entry in $sources.GetEnumerator()) {
  & $Gcc @firmwareFlags -c $entry.Value -o ('build/asus-unlock-'+$entry.Key+'.o')
  if($LASTEXITCODE -ne 0){throw "Compile failed: $($entry.Value)"}
 }
 $transactionSources=@('port.c','compat.c','checks.c','asus_profile.c','sha256.c','vendor/unlock_610.c',
  'vendor/prep_610.c','vendor/layout_610.c','vendor/vbios_610.c','vendor/gfw_eval.c')
 & $Gcc @flags -D_CRT_SECURE_NO_WARNINGS tests/test_efi_transaction.c @transactionSources -o build/test-asus-transaction.exe
 if($LASTEXITCODE -ne 0){throw 'ASUS transaction host-test compile failed'}
 & .\build\test-asus-transaction.exe build/asus-fixture/prom.bin $Assets build/asus-fixture/config.txt
 if($LASTEXITCODE -ne 0){throw 'ASUS transaction host replay failed'}
 & $Gcc @flags -D_CRT_SECURE_NO_WARNINGS tests/test_asus_boot_io.c sha256.c format.c -o build/test-asus-boot-io.exe
 if($LASTEXITCODE -ne 0){throw 'ASUS boot-choice host-test compile failed'}
 & .\build\test-asus-boot-io.exe 'C:\Windows\Boot\EFI\bootmgfw.efi' $Assets $Memtest
 if($LASTEXITCODE -ne 0){throw 'ASUS boot-choice host replay failed'}
 & $Gcc @flags -D_CRT_SECURE_NO_WARNINGS tests/test_asus_canary.c sha256.c format.c -o build/test-asus-release-unlock.exe
 if($LASTEXITCODE -ne 0){throw 'ASUS full release host-test compile failed'}
 & .\build\test-asus-release-unlock.exe build/asus-fixture
 if($LASTEXITCODE -ne 0){throw 'ASUS full release host replay failed'}
 $vcvars=$VcVars64
 if(!$vcvars){
  $vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
  if(!(Test-Path -LiteralPath $vswhere)){throw 'Pass -VcVars64 with the MSVC x64 setup script'}
  $vcvars=@(& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Auxiliary\Build\vcvars64.bat') | Select-Object -First 1
 }
 if(!$vcvars -or !(Test-Path -LiteralPath $vcvars)){throw 'MSVC x64 tools not found'}
 if($vcvars -match '["&|<>%^!\r\n]' -or $PSScriptRoot -match '["&|<>%^!\r\n]'){throw 'Unsupported command-shell path characters'}
 $objects=@($sources.Keys | ForEach-Object {'build\asus-unlock-'+$_.ToString()+'.o'})
 $lines=@('@echo off',('call "'+$vcvars+'" >nul'),'if errorlevel 1 exit /b 1',('cd /d "'+$PSScriptRoot+'"'),
  ('link /nologo /subsystem:efi_application /entry:UefiMain /machine:x64 /nodefaultlib /incremental:no /fixed:no /dynamicbase:no /nxcompat:no /brepro /out:build\ASUS-4090-UNLOCK-EXPERIMENTAL.EFI '+($objects -join ' ')),
  'exit /b %errorlevel%')
 Set-Content -LiteralPath build/link-asus-unlock.cmd -Value $lines -Encoding ascii
 & $env:ComSpec /d /c ('"'+(Join-Path $PSScriptRoot 'build\link-asus-unlock.cmd')+'"')
 if($LASTEXITCODE -ne 0){throw 'EFI link failed'}
 & $Python tools/verify_asus_unlock.py
 if($LASTEXITCODE -ne 0){throw 'Unlock verification failed'}
 $binary='build/ASUS-4090-UNLOCK-EXPERIMENTAL.EFI';$assetHashes=[ordered]@{}
 foreach($name in @('booter_load_ad102.bin','v67-ad102-610.43.03-four-plm.bin','gsp_ga10x.bin','gsp_boot_ad102.bin','gsp_boot_desc_ad102.bin')) {
  $assetHashes[$name]=(Get-FileHash -LiteralPath (Join-Path $Assets $name) -Algorithm SHA256).Hash.ToLowerInvariant()
 }
 $sourceHashes=[ordered]@{}
 foreach($path in @($sources.Values)+@('Build-Asus-Unlock.ps1','Build-Asus-Canary.ps1','port.h','profile.h','msi_release.h',
   'boot_io.h','local/asus_boot_profile.h','tests/test_efi_transaction.c','tests/test_asus_canary.c','tests/test_asus_boot_io.c',
   'tools/make_asus_fixture.py','tools/verify_asus_canary.py','tools/verify_asus_unlock.py')) {
  $sourceHashes[$path]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
 }
 $canaryLog='E:\AD102-ASUS\RUN0040.TXT'
 if(!(Test-Path -LiteralPath $canaryLog -PathType Leaf)){throw 'Successful release-canary log is missing'}
 [ordered]@{version='0.2.0';mode='asus-z790i-explicit-choice-unlock';binary='ASUS-4090-UNLOCK-EXPERIMENTAL.EFI';
  sha256=(Get-FileHash -LiteralPath $binary).Hash.ToLowerInvariant();gpu_write_capability=$true;automatic_unlock=$false;
  requires_key='U unlock, Enter stock, or M memory test';memtest='EFI/memtest/memtest64.efi (Memtest86+ 7.20)';memtest_sha256=(Get-FileHash -LiteralPath $Memtest -Algorithm SHA256).Hash.ToLowerInvariant();default='none; waits indefinitely for an explicit choice';hardware_tested=$false;release_canary_run='RUN0040 passed on BIOS 3301 and Windows returned (RUN0001 on the earlier BIOS)';
  release_canary_log_sha256=(Get-FileHash -LiteralPath $canaryLog -Algorithm SHA256).Hash.ToLowerInvariant();
  target='10de:2684/1043:889a at 0000:01:00.0';prom_sha256=(Get-FileHash build/asus-fixture/prom.bin).Hash.ToLowerInvariant();
  capture_sha256=@((Get-FileHash $CaptureA).Hash.ToLowerInvariant(),(Get-FileHash $CaptureB).Hash.ToLowerInvariant());
  asset_sha256=$assetHashes;source_sha256=$sourceHashes;utc=[DateTime]::UtcNow.ToString('o')} | ConvertTo-Json -Depth 5 |
  Set-Content -LiteralPath build/asus-unlock-manifest.json -Encoding utf8
 Write-Output (Join-Path $PSScriptRoot $binary)
} finally {Pop-Location}
