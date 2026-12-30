# Generates the shell's master materials (Content/Ksp/Materials) with the KspCreateMaterials commandlet.
# Commit only the materials you changed: every run writes all files anew.
# -Only <commandlet> runs that one alone (e.g. -Only KspCreateInteriorMaterials, WP-UE-66).
param([string]$Only = '')
. "$PSScriptRoot\common.ps1"
Enter-HeavyRun "unreal create_materials"
$sw = [Diagnostics.Stopwatch]::StartNew()
if ($Only) {
    & $EditorCmd $Uproject "-run=$Only" -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern "$Only|Error|error" | Select-Object -Last 15
    $rc = $LASTEXITCODE
    Write-Timing "commandlet $Only" $sw.Elapsed.TotalSeconds "rc=$rc"
    Exit-HeavyRun
    exit $rc
}
& $EditorCmd $Uproject -run=KspCreateMaterials -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern 'KspCreateMaterials|Error|error' | Select-Object -Last 30
$rc = $LASTEXITCODE
if ($rc -eq 0) {
    # the editor screen's materials (WP-UE-41), after the masters: they use T_KspWhite
    & $EditorCmd $Uproject -run=KspCreateEditorMaterials -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern 'KspCreateEditorMaterials|Error|error' | Select-Object -Last 15
    $rc = $LASTEXITCODE
}
if ($rc -eq 0) {
    # the cockpit view's overlay (WP-UE-66)
    & $EditorCmd $Uproject -run=KspCreateInteriorMaterials -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern 'KspCreateInteriorMaterials|Error|error' | Select-Object -Last 15
    $rc = $LASTEXITCODE
}
Write-Timing 'commandlet KspCreateMaterials' $sw.Elapsed.TotalSeconds "rc=$rc"
Exit-HeavyRun
exit $rc
