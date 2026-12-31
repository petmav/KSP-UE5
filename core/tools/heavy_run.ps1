# One heavy run at a time on this PC (user, 2026-12-30): builds, test suites and Unreal starts side by side have reset the machine several times.
# Dot-source this file and call Enter-HeavyRun 'label' before the work, Exit-HeavyRun after it. run_tests.ps1 (not with -Ci) and the scripts in
# ue5\Scripts do so themselves. What it does:
#   * waits for its turn (a mutex shared by all worktrees; a killed process gives it back), then for enough free memory, and for enough that can
#     still be committed (a game running beside it takes a lot of that). First come, first served: a waiting run leaves a ticket in
#     %LOCALAPPDATA%\ksp-heavy-queue, and only the oldest ticket of a living process tries the mutex;
#   * puts this process and everything it starts into a job object: at most 32 GB together (less when little can be committed), 16 of the 32
#     threads, below-normal priority;
#   * tells CMake, Ninja and ctest to start fewer processes;
#   * notes start, end and peak memory in %LOCALAPPDATA%\ksp-heavy-run.log, written through to the disk: after a reset its last line without
#     an end is what was running.
# Other limits: KSP_HEAVY_MAX_GB (32), KSP_HEAVY_MIN_FREE_GB (24), KSP_HEAVY_MIN_COMMIT_GB (14), KSP_HEAVY_THREADS (16), KSP_HEAVY_JOBS (8).
# KSP_HEAVY_OFF=1 switches it off.
if (-not ('KspHeavy.Job' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
namespace KspHeavy {
    public static class Job {
        [StructLayout(LayoutKind.Sequential)] struct Basic {
            public long PerProcessUserTimeLimit, PerJobUserTimeLimit; public uint LimitFlags; public UIntPtr MinimumWorkingSetSize, MaximumWorkingSetSize;
            public uint ActiveProcessLimit; public UIntPtr Affinity; public uint PriorityClass, SchedulingClass;
        }
        [StructLayout(LayoutKind.Sequential)] struct Io { public ulong A, B, C, D, E, F; }
        [StructLayout(LayoutKind.Sequential)] struct Extended {
            public Basic Basic; public Io Io; public UIntPtr ProcessMemoryLimit, JobMemoryLimit, PeakProcessMemoryUsed, PeakJobMemoryUsed;
        }
        [StructLayout(LayoutKind.Sequential)] struct MemoryStatus {
            public uint Length, Load; public ulong TotalPhys, AvailPhys, TotalPage, AvailPage, TotalVirtual, AvailVirtual, AvailExtended;
        }
        [DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr attributes, string name);
        [DllImport("kernel32", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int kind, ref Extended info, int size);
        [DllImport("kernel32", SetLastError = true)] static extern bool QueryInformationJobObject(IntPtr job, int kind, ref Extended info, int size, IntPtr got);
        [DllImport("kernel32", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
        [DllImport("kernel32")] static extern IntPtr GetCurrentProcess();
        [DllImport("kernel32", SetLastError = true)] static extern bool GlobalMemoryStatusEx(ref MemoryStatus status);
        static IntPtr job = IntPtr.Zero;
        const int ExtendedLimit = 9;
        public static double FreeGb() {
            var m = new MemoryStatus(); m.Length = (uint)Marshal.SizeOf(m);
            if (!GlobalMemoryStatusEx(ref m)) throw new Win32Exception();
            return m.AvailPhys / 1073741824.0;
        }
        // What Windows can still promise to programs (memory and page file together); a game holds far more of it than it uses.
        public static double FreeCommitGb() {
            var m = new MemoryStatus(); m.Length = (uint)Marshal.SizeOf(m);
            if (!GlobalMemoryStatusEx(ref m)) throw new Win32Exception();
            return m.AvailPage / 1073741824.0;
        }
        public static void Limit(double maxGb, int threads) {
            if (job == IntPtr.Zero) {
                job = CreateJobObject(IntPtr.Zero, null);
                if (job == IntPtr.Zero) throw new Win32Exception();
                if (!AssignProcessToJobObject(job, GetCurrentProcess())) throw new Win32Exception();
            }
            var e = new Extended();
            if (maxGb > 0) { e.Basic.LimitFlags |= 0x200; e.JobMemoryLimit = (UIntPtr)(ulong)(maxGb * 1073741824.0); }
            if (threads > 0) {
                e.Basic.LimitFlags |= 0x20; e.Basic.PriorityClass = 0x4000;   // below normal
                if (threads < Environment.ProcessorCount && threads < 64) { e.Basic.LimitFlags |= 0x10; e.Basic.Affinity = (UIntPtr)((1UL << threads) - 1); }
            }
            if (!SetInformationJobObject(job, ExtendedLimit, ref e, Marshal.SizeOf(e))) throw new Win32Exception();
        }
        public static double PeakGb() {
            var e = new Extended();
            return job != IntPtr.Zero && QueryInformationJobObject(job, ExtendedLimit, ref e, Marshal.SizeOf(e), IntPtr.Zero) ? e.PeakJobMemoryUsed.ToUInt64() / 1073741824.0 : 0;
        }
    }
}
'@
}

function Get-HeavySetting([string]$Name, [double]$Default) {
    $v = [Environment]::GetEnvironmentVariable($Name)
    if ($v) { [double]::Parse($v, [Globalization.CultureInfo]::InvariantCulture) } else { $Default }
}

function Write-HeavyLog([string]$Text) {
    $path = Join-Path $env:LOCALAPPDATA 'ksp-heavy-run.log'
    $bytes = [Text.Encoding]::UTF8.GetBytes(('{0:yyyy-MM-dd HH:mm:ss}  pid {1,-6} {2}' -f (Get-Date), $PID, $Text) + "`r`n")
    try {
        $f = New-Object IO.FileStream($path, [IO.FileMode]::Append, [IO.FileAccess]::Write, [IO.FileShare]::ReadWrite, 4096, [IO.FileOptions]::WriteThrough)
        try { $f.Write($bytes, 0, $bytes.Length); $f.Flush($true) } finally { $f.Dispose() }
    } catch { Write-Host "heavy run: the log cannot be written: $($_.Exception.Message)" }
}

# The oldest ticket (file name: time, process id) whose process still runs; the tickets of ended processes are removed.
# The oldest ticket whose writer still lives. Windows gives process ids out again: a process that started after the ticket was written is not its
# writer (2026-12-31: a killed run's id went to the next waiting run, which then waited for itself, and everybody behind it).
function Get-FirstHeavyTicket([string]$Folder) {
    foreach ($t in @([IO.Directory]::GetFiles($Folder) | Sort-Object)) {
        $owner = 0; $ticks = [long]0
        $name = [IO.Path]::GetFileName($t) -split '-'
        if (-not [int]::TryParse($name[-1], [ref]$owner) -or -not [long]::TryParse($name[0], [ref]$ticks)) { continue }
        $process = Get-Process -Id $owner -ErrorAction SilentlyContinue
        $started = $null
        if ($process) { try { $started = $process.StartTime.ToUniversalTime().Ticks } catch { } }   # not readable: not one of ours
        if ($null -ne $started -and $started -le $ticks) { return $t }
        try { [IO.File]::Delete($t) } catch { }
    }
    return $null
}

function Enter-HeavyRun([string]$Label) {
    # KSP_HEAVY_TURN: a script started by one that has the turn
    if ($env:KSP_HEAVY_OFF -eq '1' -or $env:KSP_HEAVY_TURN) { return }
    $mutex = New-Object Threading.Mutex($false, 'Global\KspHeavyRun')
    $wait = [Diagnostics.Stopwatch]::StartNew()
    $told = -1
    $folder = Join-Path $env:LOCALAPPDATA 'ksp-heavy-queue'
    [void][IO.Directory]::CreateDirectory($folder)
    $ticket = Join-Path $folder ('{0:D19}-{1}' -f [DateTime]::UtcNow.Ticks, $PID)
    [IO.File]::WriteAllText($ticket, $Label)
    while ($true) {
        $first = Get-FirstHeavyTicket $folder
        if ($null -eq $first -or $first -eq $ticket) {
            try { if ($mutex.WaitOne(2000)) { break } } catch [Threading.AbandonedMutexException] { break }
        } else { Start-Sleep -Milliseconds 700 }
        $m = [int][Math]::Floor($wait.Elapsed.TotalMinutes / 5)
        if ($m -ne $told) { $told = $m; Write-Host ("heavy run: waiting for the turn ({0:N0} s): {1}" -f $wait.Elapsed.TotalSeconds, $Label) }
    }
    try { [IO.File]::Delete($ticket) } catch { }
    $script:HeavyMutex = $mutex
    $need = Get-HeavySetting 'KSP_HEAVY_MIN_FREE_GB' 24
    $told = $false
    $needCommit = Get-HeavySetting 'KSP_HEAVY_MIN_COMMIT_GB' 14
    while ([KspHeavy.Job]::FreeGb() -lt $need -or [KspHeavy.Job]::FreeCommitGb() -lt $needCommit) {
        if (-not $told) {
            $told = $true
            Write-Host ("heavy run: waiting for {0:N0} GB of free memory ({1:N0} GB now) and {2:N0} GB that can be committed ({3:N0} GB now)" -f `
                $need, [KspHeavy.Job]::FreeGb(), $needCommit, [KspHeavy.Job]::FreeCommitGb())
        }
        Start-Sleep -Seconds 5
    }
    # The run fails before the programs of the user do: 4 GB of what can be committed stay out of its reach.
    $cap = [Math]::Min((Get-HeavySetting 'KSP_HEAVY_MAX_GB' 32), [Math]::Max(8, [KspHeavy.Job]::FreeCommitGb() - 4))
    [KspHeavy.Job]::Limit($cap, [int](Get-HeavySetting 'KSP_HEAVY_THREADS' 16))
    $jobs = [string][int](Get-HeavySetting 'KSP_HEAVY_JOBS' 8)
    $script:HeavySaved = @{}
    foreach ($kv in @(@('KSP_HEAVY_TURN', [string]$PID), @('CMAKE_BUILD_PARALLEL_LEVEL', $jobs), @('CTEST_PARALLEL_LEVEL', $jobs))) {
        $script:HeavySaved[$kv[0]] = [Environment]::GetEnvironmentVariable($kv[0])
        [Environment]::SetEnvironmentVariable($kv[0], $kv[1], 'Process')
    }
    $script:HeavyLabel = $Label
    $script:HeavyWatch = [Diagnostics.Stopwatch]::StartNew()
    Write-HeavyLog ("start  {0}  (waited {1:N0} s, {2:N0} GB free, {3:N0} GB to commit, cap {4:N0} GB)" -f $Label, $wait.Elapsed.TotalSeconds, [KspHeavy.Job]::FreeGb(), [KspHeavy.Job]::FreeCommitGb(), $cap)
}

function Exit-HeavyRun {
    if (-not $script:HeavyMutex) { return }
    Write-HeavyLog ("end    {0}  ({1:N0} s, peak {2:N1} GB)" -f $script:HeavyLabel, $script:HeavyWatch.Elapsed.TotalSeconds, [KspHeavy.Job]::PeakGb())
    foreach ($k in $script:HeavySaved.Keys) { [Environment]::SetEnvironmentVariable($k, $script:HeavySaved[$k], 'Process') }
    [KspHeavy.Job]::Limit(0, 0)
    $script:HeavyMutex.ReleaseMutex()
    $script:HeavyMutex.Dispose()
    $script:HeavyMutex = $null
}
