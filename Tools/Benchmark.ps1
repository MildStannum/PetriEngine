<#
.SYNOPSIS
Runs the benchmark scenes of the sample, or compares two results.

.DESCRIPTION
Build Projects/Sample/Sample.sln first. Every round runs all scenes once, so that a change of the computer during the
measurement reaches all of them. The results go to a new directory in Projects/Sample/Saved/Benchmarks.
Compare only results of the same scenes: a laptop changes the clock of its GPU with the load of the last minutes, so that
a scene alone can be a third faster than the same scene after the others.
Other programs change the times. The script warns about the ones it knows, and never ends a process.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1 -Scenes Boxes1000 -EditorScenes None -Rounds 5

.EXAMPLE
powershell -ExecutionPolicy Bypass -File Tools/Benchmark.ps1 -Before <directory> -After <directory>
#>
param(
    # Separated by commas. "None" runs nothing.
    [string]$Scenes = 'Default,DefaultNoTaa,Boxes1000,Boxes10000,Boxes10000Moving,Lights256,Skinned50',

    # The ones that also run in the editor.
    [string]$EditorScenes = 'Default,Boxes1000',
    [int]$Rounds = 3,
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',

    # Result directories. With these, nothing is measured.
    [string]$Before,
    [string]$After
)

$ErrorActionPreference = 'Stop'
$SummaryName = 'Summary.json'
$FrameValue = 'Frame median'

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

function Split-Names([string]$Text)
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
            Before = '{0:F4}' -f $Row.Median
            After = if ($null -ne $Median) { '{0:F4}' -f $Median } else { '-' }
            Change = $Change
        }
    })
    $Rows += @($New.Values | Where-Object { -not $OldKeys["$($_.Scene)/$($_.Value)"] } | ForEach-Object {
        [pscustomobject]@{
            Scene = $_.Scene
            Value = $_.Value
            Before = '-'
            After = '{0:F4}' -f $_.Median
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

$Runs = @(Split-Names $Scenes | ForEach-Object {
    [pscustomobject]@{ Scene = $_; Label = $_; Arguments = @('-game', '-benchmark', $_) }
})
$Runs += @(Split-Names $EditorScenes | ForEach-Object {
    [pscustomobject]@{ Scene = $_; Label = "$_ (editor)"; Arguments = @('-benchmark', $_) }
})

$Commit = (git -C $Root rev-parse --short HEAD)
$Clean = -not (git -C $Root status --porcelain)
$Output = Join-Path $Project ("Saved\Benchmarks\{0}_{1}" -f (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'), $Commit)
New-Item -ItemType Directory -Path $Output | Out-Null
Write-Host "Commit $Commit, clean: $Clean, $Configuration, $Rounds rounds"

$Disturbances = @()
$Failures = @()
$Collected = [ordered]@{}
for ($Round = 1; $Round -le $Rounds; ++$Round)
{
    $Disturbance = Get-Disturbance
    Write-Disturbance $Disturbance
    $Disturbances += $Disturbance
    foreach ($Run in $Runs)
    {
        $FileName = '{0}_{1}.json' -f ($Run.Label -replace ' \(editor\)', '_Editor'), $Round
        $File = Join-Path $Output $FileName
        $Arguments = $Run.Arguments + @('-output', "`"$File`"")
        $Log = Join-Path $Output 'Log.txt'
        $Process = Start-Process -FilePath $Program -ArgumentList $Arguments -PassThru -Wait -NoNewWindow `
            -RedirectStandardError $Log
        if ($Process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $File))
        {
            $Failures += "$($Run.Label), round $Round"
            Write-Warning "$($Run.Label) failed with the exit code $($Process.ExitCode):"
            Get-Content -LiteralPath $Log -Encoding UTF8 | Where-Object { $_ -match 'Error' } | Write-Host
            continue
        }
        $Result = Get-Content -LiteralPath $File -Raw -Encoding UTF8 | ConvertFrom-Json
        $Values = Get-ResultValues $Result
        Write-Host ('  {0}: {1:F4} ms' -f $Run.Label, $Values[$FrameValue])
        if (-not $Collected.Contains($Run.Label))
        {
            $Collected[$Run.Label] = [ordered]@{}
        }
        foreach ($Name in $Values.Keys)
        {
            if (-not $Collected[$Run.Label].Contains($Name))
            {
                $Collected[$Run.Label][$Name] = @()
            }
            $Collected[$Run.Label][$Name] += $Values[$Name]
        }
    }
}
$Disturbance = Get-Disturbance
Write-Disturbance $Disturbance
$Disturbances += $Disturbance
Remove-Item -LiteralPath (Join-Path $Output 'Log.txt') -ErrorAction SilentlyContinue

$Rows = @(foreach ($Label in $Collected.Keys)
{
    foreach ($Name in $Collected[$Label].Keys)
    {
        $Values = @($Collected[$Label][$Name])
        [pscustomobject]@{ Scene = $Label; Value = $Name; Median = (Get-Median $Values); Rounds = $Values }
    }
})

$Summary = [pscustomobject]@{
    Commit = $Commit
    Clean = $Clean
    Configuration = $Configuration
    Computer = $Disturbances
    Failures = $Failures
    Values = $Rows
}
[IO.File]::WriteAllText((Join-Path $Output $SummaryName), ($Summary | ConvertTo-Json -Depth 5))

$Rows | Format-Table Scene, Value, @{ Label = 'Median'; Expression = { '{0:F4}' -f $_.Median }; Align = 'Right' },
    @{ Label = 'Rounds'; Expression = { ($_.Rounds | ForEach-Object { '{0:F4}' -f $_ }) -join '  ' } } |
    Out-String -Width 200 | Write-Host
Write-Host "Milliseconds. Saved in $Output"
if ($Failures.Count -gt 0)
{
    Write-Warning ('Failed: ' + ($Failures -join '; '))
    exit 1
}
