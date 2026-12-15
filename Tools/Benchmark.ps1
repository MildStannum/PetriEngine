<#
.SYNOPSIS
Runs the benchmark scenes of the sample, with one build or with two in turns, or compares two results.

.DESCRIPTION
Build Projects/Sample/Sample.sln first. Every round runs all scenes once, so that a change of the computer during the
measurement reaches all of them. The results go to a new directory in Projects/Sample/Saved/Benchmarks.

Times differ between two runs of the same build, because of other programs on the GPU, such as a video in a browser, and
because a laptop changes its clocks with the load. To compare two builds, run them in turns with -OtherProgram. Build
the other one in its own directory, because shaders compile from the sources of the build:
    git worktree add <directory> <commit>
    Copy what the scenes need and git ignores, such as Projects/Sample/Content.
    Build Projects/Sample/Sample.sln there, and run it once to fill its shader cache.
    A scene that the other build does not have fails, so pick the scenes of both with -Scenes.
A change is the one from this build to the other. Each round compares the two runs next to each other, and a range of the
changes of all rounds with 0 in it is no difference. With three rounds, one value of four that did not change still has
the same sign in all, so use five rounds or more. Rounds in which other programs used much of the GPU do not count.
-Before and -After compare two results of different times, where only the CPU scopes mean something.

The results also have how much of the GPU other programs used during each run and, if there is an nvidia-smi, the state
of the GPU during the measured frames. The script warns about programs that change the times, and never ends a process.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1 -Scenes Boxes1000 -EditorScenes None -Rounds 5

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1 -OtherProgram <Sample.exe> -OtherName Before -Rounds 5

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1 -Before <directory> -After <directory>
#>
param(
    # Separated by commas. "None" runs nothing.
    [string[]]$Scenes = 'Default,DefaultNoTaa,Boxes1000,Boxes10000,Boxes10000Moving,Boxes10000Inside,Materials1000,Lights256,Skinned50,Skinned50Paused',

    # The ones that also run in the editor.
    [string[]]$EditorScenes = 'Default,Boxes1000',
    [int]$Rounds = 3,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',

    # The Sample.exe of another build, which runs in turns with the one of this repository.
    [string]$OtherProgram,

    # For the tables and the files.
    [string]$Name = 'This',
    [string]$OtherName = 'Other',

    # Result directories. With these, nothing is measured.
    [string]$Before,
    [string]$After
)

$ErrorActionPreference = 'Stop'
$SummaryName = 'Summary.json'

# Percent. Windows itself uses some.
$OtherUseLimit = 5

# With less, the range of the changes says little.
$WantedPairs = 5
$FrameValue = 'Frame median'
$OtherUseValue = 'State GPU use of other programs (%)'

function Get-Median([double[]]$Values)
{
    $Sorted = @($Values | Sort-Object)
    $Middle = [int][math]::Floor($Sorted.Count / 2)
    if ($Sorted.Count % 2 -eq 1)
    {
        return $Sorted[$Middle]
    }
    return ($Sorted[$Middle - 1] + $Sorted[$Middle]) / 2
}

function Split-Names([string[]]$Text)
{
    return @($Text -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -and $_ -ne 'None' })
}

# What can change the times: compilers and Unreal in any case, build servers only while they work.
function Get-Disturbance
{
    $Always = 'UnrealEditor*', 'ShaderCompileWorker*', 'UnrealBuildTool*', 'cl', 'link', 'clang*'
    $WhenBusy = 'MSBuild', 'dotnet'
    $BusySeconds = 0.1

    $Names = @(Get-Process -Name $Always -ErrorAction SilentlyContinue | ForEach-Object { $_.ProcessName })
    $Earlier = @{}
    Get-Process -Name $WhenBusy -ErrorAction SilentlyContinue | ForEach-Object { $Earlier[$_.Id] = $_.CPU }
    $Cpu = Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'"
    Start-Sleep -Seconds 1
    $Names += @(Get-Process -Name $WhenBusy -ErrorAction SilentlyContinue |
        Where-Object { $Earlier.ContainsKey($_.Id) -and $_.CPU - $Earlier[$_.Id] -gt $BusySeconds } |
        ForEach-Object { $_.ProcessName })
    return [pscustomobject]@{
        Time = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
        CpuPercent = [int]$Cpu.PercentProcessorTime
        Processes = @($Names | Sort-Object -Unique)
    }
}

function Write-Disturbance($Disturbance)
{
    Write-Host ('{0}  CPU {1}%' -f $Disturbance.Time, $Disturbance.CpuPercent)
    if ($Disturbance.Processes.Count -gt 0)
    {
        Write-Warning ('These programs change the times: ' + ($Disturbance.Processes -join ', '))
    }
}

# The values of one result file, by name, in milliseconds.
function Get-ResultValues($Result)
{
    $Values = [ordered]@{ $FrameValue = [double]$Result.FrameMilliseconds.Median }

    # Until the end of the first frame. Older builds do not have it.
    if ($null -ne $Result.StartupMilliseconds)
    {
        $Values['Startup'] = [double]$Result.StartupMilliseconds
    }
    foreach ($Scope in $Result.CpuMilliseconds.PSObject.Properties)
    {
        $Values["CPU $($Scope.Name)"] = [double]$Scope.Value.Milliseconds
    }
    foreach ($Pass in $Result.GpuMilliseconds.PSObject.Properties)
    {
        $Values["GPU $($Pass.Name)"] = [double]$Pass.Value
    }
    $Values['GPU total'] = [double]$Result.GpuTotalMilliseconds
    return $Values
}

# How long each process has used the 3D engine of a GPU. Null if Windows does not tell.
function Get-GpuUse
{
    $Use = [pscustomobject]@{ Time = [datetime]::UtcNow; Seconds = @{} }
    $Engines = Get-CimInstance Win32_PerfRawData_GPUPerformanceCounters_GPUEngine `
        -Filter "Name LIKE '%engtype_3D'" -ErrorAction SilentlyContinue
    if (-not $Engines)
    {
        return $null
    }
    foreach ($Engine in $Engines)
    {
        $Use.Seconds[$Engine.Name] = [double]$Engine.RunningTime / 1e7
    }
    return $Use
}

# The programs that ran all the time between the two, with their part of the GPU.
function Get-OtherGpuPrograms($Earlier, $Later)
{
    $Elapsed = ($Later.Time - $Earlier.Time).TotalSeconds
    $Parts = @{}
    foreach ($Key in $Earlier.Seconds.Keys)
    {
        if (-not $Later.Seconds.ContainsKey($Key) -or $Key -notmatch '^pid_(\d+)_')
        {
            continue
        }
        $Id = [int]$Matches[1]
        $Percent = ($Later.Seconds[$Key] - $Earlier.Seconds[$Key]) / $Elapsed * 100

        # The counter of some processes is not a time.
        if ($Percent -gt 0 -and $Percent -le 100)
        {
            $Parts[$Id] += $Percent
        }
    }
    foreach ($Id in $Parts.Keys)
    {
        $Process = Get-Process -Id $Id -ErrorAction SilentlyContinue
        [pscustomobject]@{ Name = if ($Process) { $Process.ProcessName } else { "$Id" }; Percent = $Parts[$Id] }
    }
}

# Starts nvidia-smi, which writes the state of the GPU to the file until it is stopped. Null if there is none.
function Start-GpuLog([string]$File)
{
    $Tool = Get-Command 'nvidia-smi' -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $Tool)
    {
        return $null
    }
    $IntervalMilliseconds = 200
    $Fields = 'timestamp,power.draw,clocks.gr,temperature.gpu,utilization.gpu'
    $Arguments = '-i', '0', "--query-gpu=$Fields", '--format=csv,noheader,nounits', '-lms', $IntervalMilliseconds
    return Start-Process -FilePath $Tool.Source -ArgumentList $Arguments -PassThru -NoNewWindow `
        -RedirectStandardOutput $File
}

function Read-GpuLog([string]$File)
{
    $Culture = [Globalization.CultureInfo]::InvariantCulture
    $Names = 'State GPU power (W)', 'State GPU clock (MHz)', 'State GPU temperature (C)', 'State GPU use (%)'
    foreach ($Line in Get-Content -LiteralPath $File)
    {
        $Parts = @($Line -split ',' | ForEach-Object { $_.Trim() })
        $Time = [datetime]::MinValue
        if ($Parts.Count -ne $Names.Count + 1 -or -not [datetime]::TryParseExact(
                $Parts[0], 'yyyy/MM/dd HH:mm:ss.fff', $Culture, 'None', [ref]$Time))
        {
            continue
        }
        $State = [ordered]@{}
        for ($Index = 0; $Index -lt $Names.Count; ++$Index)
        {
            $Number = 0.0
            if ([double]::TryParse($Parts[$Index + 1], 'Float', $Culture, [ref]$Number))
            {
                $State[$Names[$Index]] = $Number
            }
        }
        [pscustomobject]@{ Time = $Time; State = $State }
    }
}

# Adds the medians of the time in which the run measured.
function Add-GpuState($Run, $Samples)
{
    $InRun = @($Samples | Where-Object { $_.Time -ge $Run.Start -and $_.Time -le $Run.End })
    if ($InRun.Count -eq 0)
    {
        return
    }
    foreach ($Name in $InRun[0].State.Keys)
    {
        $Run.Values[$Name] = Get-Median @($InRun | ForEach-Object { $_.State[$Name] })
    }
}

# One row for each scene and value, with all rounds in their order. The median is the one of the rounds that count, or
# of all rounds if none count.
function Get-Rows($Runs)
{
    foreach ($Group in $Runs | Group-Object Scene)
    {
        $Counted = @($Group.Group | Where-Object { -not (Test-Disturbed $_) })
        if ($Counted.Count -eq 0)
        {
            $Counted = $Group.Group
        }
        $Names = [ordered]@{}
        $Group.Group | ForEach-Object { $_.Values.Keys } | ForEach-Object { $Names[$_] = $true }
        foreach ($Name in $Names.Keys)
        {
            $Values = @($Group.Group | Where-Object { $_.Values.Contains($Name) } | ForEach-Object { $_.Values[$Name] })
            $CountedValues = @($Counted | Where-Object { $_.Values.Contains($Name) } |
                ForEach-Object { $_.Values[$Name] })
            $Median = if ($CountedValues.Count -gt 0) { Get-Median $CountedValues } else { $null }
            [pscustomobject]@{ Scene = $Group.Name; Value = $Name; Median = $Median; Rounds = $Values }
        }
    }
}

function Write-LeftOut([string]$Scene, [int]$LeftOut, [int]$Count)
{
    if ($LeftOut -gt 0)
    {
        Write-Warning ("${Scene}: $LeftOut of $Count rounds do not count, " +
            "because other programs used more than $OtherUseLimit% of the GPU")
    }
}

function Test-Disturbed($Run)
{
    return $Run.Values.Contains($OtherUseValue) -and $Run.Values[$OtherUseValue] -gt $OtherUseLimit
}

# One row for each scene and value. Pairs the runs of the same round, without the ones that other programs disturbed.
function Get-PairRows($Runs, $OtherRuns)
{
    foreach ($Group in $Runs | Group-Object Scene)
    {
        $AllPairs = @(foreach ($Run in $Group.Group)
        {
            $Other = $OtherRuns | Where-Object { $_.Scene -eq $Run.Scene -and $_.Round -eq $Run.Round }
            if ($Other)
            {
                $Disturbed = (Test-Disturbed $Run) -or (Test-Disturbed $Other)
                [pscustomobject]@{ This = $Run.Values; Other = $Other.Values; Disturbed = $Disturbed }
            }
        })
        $Pairs = @($AllPairs | Where-Object { -not $_.Disturbed })
        Write-LeftOut $Group.Name ($AllPairs.Count - $Pairs.Count) $AllPairs.Count
        if ($Pairs.Count -lt $WantedPairs)
        {
            Write-Warning "$($Group.Name): Only $($Pairs.Count) rounds count. Small changes need $WantedPairs"
        }

        $Names = [ordered]@{}
        $Pairs | ForEach-Object { $_.This.Keys; $_.Other.Keys } | ForEach-Object { $Names[$_] = $true }
        foreach ($Name in $Names.Keys)
        {
            $Both = @($Pairs | Where-Object { $_.This.Contains($Name) -and $_.Other.Contains($Name) })
            if ($Both.Count -eq 0)
            {
                # Such as a pass that only one of the builds has.
                $Values = @($Pairs | Where-Object { $_.This.Contains($Name) } | ForEach-Object { $_.This[$Name] })
                $OtherValues = @($Pairs | Where-Object { $_.Other.Contains($Name) } | ForEach-Object { $_.Other[$Name] })
                [pscustomobject]@{
                    Scene = $Group.Name
                    Value = $Name
                    Median = if ($Values.Count -gt 0) { Get-Median $Values } else { $null }
                    OtherMedian = if ($OtherValues.Count -gt 0) { Get-Median $OtherValues } else { $null }
                    ChangePercents = @()
                }
                continue
            }
            $Changes = @($Both | Where-Object { $_.This[$Name] -gt 0 } |
                ForEach-Object { ($_.Other[$Name] / $_.This[$Name] - 1) * 100 })
            [pscustomobject]@{
                Scene = $Group.Name
                Value = $Name
                Median = Get-Median @($Both | ForEach-Object { $_.This[$Name] })
                OtherMedian = Get-Median @($Both | ForEach-Object { $_.Other[$Name] })
                ChangePercents = $Changes
            }
        }
    }
}

function Format-Percent($Value)
{
    return '{0:+0.0;-0.0;0.0}%' -f $Value
}

function Format-Milliseconds($Value)
{
    return $(if ($null -ne $Value) { '{0:F4}' -f $Value } else { '-' })
}

function Write-PairRows($Rows)
{
    $Table = @(foreach ($Row in $Rows)
    {
        $Change = ''
        $Range = ''
        $Different = ''
        if ($Row.ChangePercents.Count -gt 0)
        {
            $Limits = $Row.ChangePercents | Measure-Object -Minimum -Maximum
            $Range = '{0} .. {1}' -f (Format-Percent $Limits.Minimum), (Format-Percent $Limits.Maximum)
            $bSameSign = $Limits.Minimum -gt 0 -or $Limits.Maximum -lt 0
            $Different = if ($bSameSign -and $Row.ChangePercents.Count -gt 1) { '*' } else { '' }
            if ($Row.Median -gt 0)
            {
                $Change = Format-Percent (($Row.OtherMedian / $Row.Median - 1) * 100)
            }
        }
        [pscustomobject][ordered]@{
            Scene = $Row.Scene
            Value = $Row.Value
            $Name = Format-Milliseconds $Row.Median
            $OtherName = Format-Milliseconds $Row.OtherMedian
            Change = $Change
            Count = $Row.ChangePercents.Count
            Rounds = $Range
            ' ' = $Different
        }
    })
    $Table | Format-Table Scene, Value, @{ Expression = $Name; Align = 'Right' },
        @{ Expression = $OtherName; Align = 'Right' }, @{ Expression = 'Change'; Align = 'Right' },
        Count, @{ Expression = 'Rounds'; Align = 'Right' }, ' ' |
        Out-String -Width 200 | Write-Host
    Write-Host '*: The change has the same sign in all rounds that count.'
}

# What has to be the same in two results that are compared.
function Get-Conditions($Result)
{
    return $Result | Select-Object Configuration, Gpu, WindowSize, SceneSize, MeasuredFrames, Details,
        @{ Name = 'Counts'; Expression = { $_.Counts | Select-Object * -ExcludeProperty RenderGraphPeakBytes } }
}

function Write-ConditionWarnings([string]$Scene, $Conditions, $OtherConditions)
{
    foreach ($Property in $Conditions.PSObject.Properties.Name)
    {
        $Text = ConvertTo-Json $Conditions.$Property -Compress
        $OtherText = ConvertTo-Json $OtherConditions.$Property -Compress
        if ($Text -ne $OtherText)
        {
            Write-Warning "$Scene differs in ${Property}: $Text, $OtherText"
        }
    }
}

function Read-Summary([string]$Directory)
{
    return Get-Content -LiteralPath (Join-Path $Directory $SummaryName) -Raw -Encoding UTF8 | ConvertFrom-Json
}

function Compare-Results([string]$BeforeDirectory, [string]$AfterDirectory)
{
    $Old = Read-Summary $BeforeDirectory
    $New = Read-Summary $AfterDirectory
    foreach ($Side in @(@('Before', $Old), @('After', $New)))
    {
        Write-Host ('{0}: {1}, clean: {2}, {3}' -f $Side[0], $Side[1].Commit, $Side[1].Clean, $Side[1].Configuration)
        if ($Side[1].Failures.Count -gt 0)
        {
            Write-Warning ('Failed: ' + ($Side[1].Failures -join '; '))
        }
    }
    Write-Host 'Only the CPU scopes of results of different times can be compared.'

    # Older results do not have them.
    foreach ($Conditions in $Old.Conditions | Where-Object { $_ })
    {
        $New.Conditions | Where-Object { $_ -and $_.Scene -eq $Conditions.Scene } | ForEach-Object {
            Write-ConditionWarnings $Conditions.Scene $Conditions.Values $_.Values
        }
    }
    $NewMedians = @{}
    $New.Values | ForEach-Object { $NewMedians["$($_.Scene)/$($_.Value)"] = $_.Median }
    $OldKeys = @{}
    $Rows = @(foreach ($Row in $Old.Values)
    {
        $Key = "$($Row.Scene)/$($Row.Value)"
        $OldKeys[$Key] = $true
        $Median = $NewMedians[$Key]
        $Change = ''
        if ($null -ne $Median -and $Row.Median -gt 0)
        {
            $Change = '{0:+0.0;-0.0;0.0}%' -f (($Median / $Row.Median - 1) * 100)
        }
        [pscustomobject]@{
            Scene = $Row.Scene
            Value = $Row.Value
            Before = Format-Milliseconds $Row.Median
            After = Format-Milliseconds $Median
            Change = $Change
        }
    })
    $Rows += @($New.Values | Where-Object { -not $OldKeys["$($_.Scene)/$($_.Value)"] } | ForEach-Object {
        [pscustomobject]@{
            Scene = $_.Scene
            Value = $_.Value
            Before = '-'
            After = Format-Milliseconds $_.Median
            Change = ''
        }
    })
    $Rows | Format-Table Scene, Value, @{ Expression = 'Before'; Align = 'Right' },
        @{ Expression = 'After'; Align = 'Right' }, @{ Expression = 'Change'; Align = 'Right' } |
        Out-String -Width 160 | Write-Host
}

if ($Before -or $After)
{
    if (-not ($Before -and $After))
    {
        throw 'A comparison needs both -Before and -After'
    }
    Compare-Results $Before $After
    exit 0
}

$Root = Split-Path -Parent $PSScriptRoot
$Project = Join-Path $Root 'Projects\Sample'
$Program = Join-Path $Project "Binaries\x64\$Configuration\Sample.exe"
if (-not (Test-Path -LiteralPath $Program))
{
    throw "Build the sample first. There is no $Program"
}

$Programs = @([pscustomobject]@{ Name = $Name; File = $Program })
if ($OtherProgram)
{
    if (-not (Test-Path -LiteralPath $OtherProgram))
    {
        throw "There is no $OtherProgram"
    }
    if ($Name -eq $OtherName)
    {
        throw 'The names of the two builds are the same'
    }
    $Programs += [pscustomobject]@{ Name = $OtherName; File = (Resolve-Path -LiteralPath $OtherProgram).Path }
}
foreach ($Build in $Programs)
{
    $Directory = Split-Path -Parent $Build.File
    $Build | Add-Member Commit (git -C $Directory rev-parse --short HEAD)
    $Build | Add-Member Clean (-not (git -C $Directory status --porcelain))
    $Build | Add-Member Built (Get-Item -LiteralPath $Build.File).LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss')

    # A full path from git would lose its characters in a console that does not use UTF-8.
    $BuildRoot = "$Directory\$(git -C $Directory rev-parse --show-cdup)"
    $SourceDirectories = 'Engine\Source', 'Projects\Sample\Source' | ForEach-Object { Join-Path $BuildRoot $_ }
    $ProgramTime = (Get-Item -LiteralPath $Build.File).LastWriteTime
    $Newer = Get-ChildItem -LiteralPath $SourceDirectories -Recurse -File |
        Where-Object { $_.Extension -in '.h', '.cpp' -and $_.LastWriteTime -gt $ProgramTime } | Select-Object -First 1
    if ($Newer)
    {
        Write-Warning "$($Build.Name) is older than $($Newer.Name). Build it again"
    }
    Write-Host "$($Build.Name): commit $($Build.Commit), clean: $($Build.Clean), built $($Build.Built)"
}

$Cases = @(Split-Names $Scenes | ForEach-Object {
    [pscustomobject]@{ Name = $_; Scene = $_; FileName = $_; Arguments = @('-game', '-benchmark', $_) }
})
$Cases += @(Split-Names $EditorScenes | ForEach-Object {
    [pscustomobject]@{
        Name = $_
        Scene = "$_ (editor)"
        FileName = "${_}_Editor"
        Arguments = @('-benchmark', $_)
    }
})

$DirectoryName = '{0}_{1}' -f (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'), $Programs[0].Commit
$Output = Join-Path $Project "Saved\Benchmarks\$DirectoryName"
New-Item -ItemType Directory -Path $Output | Out-Null
Write-Host "$Configuration, $Rounds rounds"

$Log = Join-Path $Output 'Log.txt'
$GpuFile = Join-Path $Output 'Gpu.csv'
$Disturbances = @()
$Failures = @()
$Runs = @()
$bToldUnknownUse = $false
$GpuLog = Start-GpuLog $GpuFile
try
{
    for ($Round = 1; $Round -le $Rounds; ++$Round)
    {
        $Disturbance = Get-Disturbance
        Write-Disturbance $Disturbance
        $Disturbances += $Disturbance

        # The first of the two is not always the same build.
        $RoundPrograms = @($Programs)
        if ($Round % 2 -eq 0)
        {
            [array]::Reverse($RoundPrograms)
        }
        foreach ($Case in $Cases)
        {
            foreach ($Build in $RoundPrograms)
            {
                $Label = if ($OtherProgram) { "$($Case.Scene), $($Build.Name)" } else { $Case.Scene }
                $Parts = @($Case.FileName) + @(if ($OtherProgram) { $Build.Name }) + @($Round)
                $File = Join-Path $Output (($Parts -join '_') + '.json')
                $Arguments = $Case.Arguments + @('-output', "`"$File`"")
                $GpuUse = Get-GpuUse
                $Process = Start-Process -FilePath $Build.File -ArgumentList $Arguments -PassThru -Wait -NoNewWindow `
                    -RedirectStandardError $Log
                $LaterGpuUse = Get-GpuUse
                if ($Process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $File))
                {
                    $Failures += "$Label, round $Round"
                    Write-Warning "$Label failed with the exit code $($Process.ExitCode):"
                    Get-Content -LiteralPath $Log -Encoding UTF8 | Where-Object { $_ -match 'Error' } | Write-Host
                    continue
                }
                $Result = Get-Content -LiteralPath $File -Raw -Encoding UTF8 | ConvertFrom-Json
                if ($Result.Name -ne $Case.Name)
                {
                    throw "Asked for $($Case.Name), but measured $($Result.Name)"
                }

                # The program writes the file right after the last measured frame.
                $End = (Get-Item -LiteralPath $File).LastWriteTime
                $Milliseconds = $Result.FrameMilliseconds.Average * $Result.MeasuredFrames
                $Run = [pscustomobject]@{
                    Build = $Build.Name
                    Scene = $Case.Scene
                    Round = $Round
                    Start = $End.AddMilliseconds(-$Milliseconds)
                    End = $End
                    Result = $Result
                    Values = Get-ResultValues $Result
                }
                Write-Host ('  {0}: {1:F4} ms' -f $Label, $Run.Values[$FrameValue])
                if ($GpuUse -and $LaterGpuUse)
                {
                    $Others = @(Get-OtherGpuPrograms $GpuUse $LaterGpuUse)
                    $OtherUse = [double]($Others | Measure-Object Percent -Sum).Sum
                    $Run.Values[$OtherUseValue] = $OtherUse
                    if (Test-Disturbed $Run)
                    {
                        $Largest = $Others | Sort-Object Percent -Descending | Select-Object -First 1
                        Write-Warning ('Other programs used {0:F0}% of the GPU, most of it {1}' -f
                            $OtherUse, $Largest.Name)
                    }
                }
                elseif (-not $bToldUnknownUse)
                {
                    $bToldUnknownUse = $true
                    Write-Warning 'Windows does not tell how much of the GPU other programs use'
                }
                $Runs += $Run
            }
        }
    }
    $Disturbance = Get-Disturbance
    Write-Disturbance $Disturbance
    $Disturbances += $Disturbance
}
finally
{
    if ($GpuLog)
    {
        Stop-Process -Id $GpuLog.Id -ErrorAction SilentlyContinue
        $GpuLog.WaitForExit()
    }
    Remove-Item -LiteralPath $Log -ErrorAction SilentlyContinue
}

if ($GpuLog)
{
    $Samples = @(Read-GpuLog $GpuFile)
    $Runs | ForEach-Object { Add-GpuState $_ $Samples }
}
$ThisRuns = @($Runs | Where-Object { $_.Build -eq $Name })
$Rows = @(Get-Rows $ThisRuns)
$Summary = [ordered]@{
    Commit = $Programs[0].Commit
    Clean = $Programs[0].Clean
    Configuration = $Configuration
    Built = $Programs[0].Built
    Computer = $Disturbances
    Failures = $Failures
    Conditions = @($ThisRuns | Group-Object Scene |
        ForEach-Object { [pscustomobject]@{ Scene = $_.Name; Values = Get-Conditions $_.Group[0].Result } })
    Values = $Rows
}
if ($OtherProgram)
{
    $OtherRuns = @($Runs | Where-Object { $_.Build -eq $OtherName })
    foreach ($Group in $ThisRuns | Group-Object Scene)
    {
        $OtherRuns | Where-Object { $_.Scene -eq $Group.Name } | Select-Object -First 1 | ForEach-Object {
            Write-ConditionWarnings $Group.Name (Get-Conditions $Group.Group[0].Result) (Get-Conditions $_.Result)
        }
    }
    $PairRows = @(Get-PairRows $ThisRuns $OtherRuns)
    $Summary.Builds = @($Programs | Select-Object Name, Commit, Clean, Built)
    $Summary.OtherValues = @(Get-Rows $OtherRuns)
    $Summary.Pairs = $PairRows
    Write-PairRows $PairRows
}
else
{
    foreach ($Group in $ThisRuns | Group-Object Scene)
    {
        $LeftOut = @($Group.Group | Where-Object { Test-Disturbed $_ }).Count
        if ($LeftOut -lt $Group.Count)
        {
            Write-LeftOut $Group.Name $LeftOut $Group.Count
        }
        else
        {
            Write-Warning ("$($Group.Name): Other programs used more than $OtherUseLimit% of the GPU in all rounds, " +
                'so the medians are the ones of all rounds')
        }
    }
    $Rows | Format-Table Scene, Value,
        @{ Label = 'Median'; Expression = { Format-Milliseconds $_.Median }; Align = 'Right' },
        @{ Label = 'Rounds'; Expression = { ($_.Rounds | ForEach-Object { '{0:F4}' -f $_ }) -join '  ' } } |
        Out-String -Width 200 | Write-Host
}
[IO.File]::WriteAllText((Join-Path $Output $SummaryName), ([pscustomobject]$Summary | ConvertTo-Json -Depth 6))

Write-Host "Milliseconds. Saved in $Output"
if ($Failures.Count -gt 0)
{
    Write-Warning ('Failed: ' + ($Failures -join '; '))
    exit 1
}
