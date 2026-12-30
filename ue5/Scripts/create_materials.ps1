# Generates the shell's master materials (Content/Ksp/Materials) with the KspCreateMaterials commandlet.
# -SceneLight: the part masters also get the unfinished scene light (ksp.Light 1, WP-UE-11e). Never commit masters made with it: they fail
# KspUe5.Parts.ShaderFormula. Commit only the materials you changed: every run writes all files anew.
param([switch]$SceneLight)
. "$PSScriptRoot\common.ps1"
Enter-HeavyRun "unreal create_materials"
$sw = [Diagnostics.Stopwatch]::StartNew()
& $EditorCmd $Uproject -run=KspCreateMaterials $(if ($SceneLight) { '-SceneLight' }) -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern 'KspCreateMaterials|Error|error' | Select-Object -Last 30
$rc = $LASTEXITCODE
if ($rc -eq 0) {
    # the editor screen's materials (WP-UE-41), after the masters: they use T_KspWhite
    & $EditorCmd $Uproject -run=KspCreateEditorMaterials -unattended -nopause -nullrhi -NoSound -stdout -FullStdOutLogOutput | Select-String -Pattern 'KspCreateEditorMaterials|Error|error' | Select-Object -Last 15
    $rc = $LASTEXITCODE
}
Write-Timing 'commandlet KspCreateMaterials' $sw.Elapsed.TotalSeconds "rc=$rc"
Exit-HeavyRun
exit $rc
