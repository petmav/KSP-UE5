# Starts a sandbox flight in -game mode (uncooked, editor binaries): core launches the craft from the pad and the shell shows it.
# The craft is drawn with its own meshes and textures on Kerbin's terrain; the camera is KSP's (core's controllers): right drag, wheel, V, M.
#   .\fly.ps1                                      # stock Kerbal X on the LaunchPad, game data from decompiled\KSP-dev
#   .\fly.ps1 -Craft 'analysis\physics\craft\PhysProf-M2.craft'
#   .\fly.ps1 -Shot spike\shots\pad.png -ShotFrame 300    # screenshot at sim frame 300, then quit; '300;900' takes pad_300.png and pad_900.png
#   .\fly.ps1 -Keys '100:V,200:M'                        # camera: next mode, then the map
#   .\fly.ps1 -Keys '100:Z,100:T,110:SpaceBar'            # scripted key presses (sim frame : Unreal key name): throttle, SAS, stage
#   .\fly.ps1 -Menu                                       # start at the main menu (WP-UE-17): sandbox, resume quicksave, quit;
#                                                       # in flight F5 / F9 and Escape (pause menu)
#   .\fly.ps1 -Scatter 0.5                                # trees, grass and rocks (KSP's setting is off by default; its density is 0.5)
#   .\fly.ps1 -Editor VAB                                # the Vehicle Assembly Building (or SPH); with -Craft that craft is opened
#   .\fly.ps1 -Sound                                      # with sound (off by default); a session ends after -TimeoutMin (30) minutes
# Keys in a session without -Shot are yours: KSP's own bindings (Z / X throttle, Shift / Ctrl, T SAS, Space stage, W A S D Q E).
param([string]$Craft = 'harness\inputs\Ships\VAB\Kerbal X.craft', [string]$Site = 'LaunchPad', [string]$Shot = '', [string]$ShotFrame = '300',
      [string]$Keys = '', [string]$Scatter = '', [string]$Extra = '', [int]$TimeoutMin = 30, [switch]$Menu, [switch]$Sound, [Alias('Editor')][ValidateSet('', 'VAB', 'SPH')][string]$Building = '')
. "$PSScriptRoot\common.ps1"
if ($Shot) { Enter-HeavyRun "unreal fly $(Split-Path -Leaf $Craft)" }   # a flight by hand does not wait
$log = Join-Path $ProjRoot 'Saved\Logs\fly.log'
# the engine's empty map with the plain game mode (the project's default game mode is the scale spike's)
$a = @("`"$Uproject`"", '/Engine/Maps/Entry?game=/Script/Engine.GameModeBase', '-game', '-windowed', '-ResX=1280', '-ResY=720',
       '-nosplash', '-skipcompile', "-abslog=`"$log`"", "-KspSite=$Site")   # -skipcompile: a -Module build writes no KspUe5Editor.target, and the editor would ask about it
# the menu shell starts the craft from its sandbox entry; without -Menu the sim subsystem launches it at once
# ($Editor is common.ps1's: the engine's program)
$a += if ($Building) {
    @("-KspEditor=$Building") + $(if ($PSBoundParameters.ContainsKey('Craft')) { "-KspEditorCraft=`"$Craft`"" })
} elseif ($Menu) { @('-KspMenu', "-KspCraft=`"$Craft`"") } else { "-KspLaunch=`"$Craft`"" }
if ($Shot) {
    if (-not [IO.Path]::IsPathRooted($Shot)) { $Shot = Join-Path $ProjRoot $Shot }
    $a += @("-KspShot=`"$Shot`"", "-KspShotFrame=`"$ShotFrame`"", '-unattended')
}
if (-not $Sound) { $a += '-NoSound' }
# quoted: Start-Process joins the arguments with spaces, and a game folder's path may hold some
if ($Extra -notlike '*-KspGameRoot=*') { $a += @(Get-GameRootArgument | Where-Object { $_ } | ForEach-Object { $_ -replace '=(.*)$', '="$1"' }) }
if ($Keys) { $a += "-KspKeys=$Keys" }
if ($Scatter) { $a += "-KspScatter=$Scatter" }
if ($Extra) { $a += $Extra.Split(' ') }
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $Editor -ArgumentList $a -PassThru
if (-not $p.WaitForExit($TimeoutMin * 60 * 1000)) { Stop-Process -Id $p.Id -Force; Write-Host "FLY TIMEOUT after $TimeoutMin min" }
Select-String -Path $log -Pattern 'LogKspShell|LogKspCore: kspcore game|Fatal error|Unhandled Exception' | ForEach-Object { $_.Line } | Select-Object -Last 30
Write-Timing "fly $(Split-Path -Leaf $Craft)" $sw.Elapsed.TotalSeconds "exit=$($p.ExitCode)"
Exit-HeavyRun
