[CmdletBinding()]
param(
    [Parameter(Mandatory, Position=0)][string]$Capture,
    [Parameter(Position=1)][string]$Compare,
    [string]$Output,
    [switch]$OpenFolder
)
$ErrorActionPreference = 'Stop'

function Read-Json($path) {
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json
    }
}
function Read-Lines($path) {
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        Get-Content -LiteralPath $path -Encoding UTF8 | Where-Object { $_.Trim() } |
            ForEach-Object { ConvertFrom-Json -InputObject $_ }
    }
}
function Read-Capture($path) {
    $folder = (Resolve-Path -LiteralPath $path).Path
    $render = Read-Json (Join-Path $folder 'normal_frame.json')
    $recent = @(Read-Lines (Join-Path $folder 'pass_timing.jsonl'))
    $passes = @(Read-Lines (Join-Path $folder 'passes.jsonl'))
    if (!$render -and !$recent.Count -and !$passes.Count) { throw "No capture data in $folder" }
    @{
        Folder = $folder
        Normal = $render
        Header = $recent | Where-Object { !$_.name } | Select-Object -First 1
        Recent = @($recent | Where-Object { $_.name })
        Passes = $passes
        Details = Read-Json (Join-Path $folder 'capture_details.json')
    }
}
function Escape-Html($value) {
    if ($null -eq $value) { return '-' }
    if ($value -is [double] -or $value -is [decimal]) {
        $value = $value.ToString('0.000',[Globalization.CultureInfo]::InvariantCulture)
    }
    [Net.WebUtility]::HtmlEncode([string]$value)
}
function Metric($entry, $field) {
    $value = $entry.$field
    if ($null -ne $value -and $value -ge 0 -and ($field -ne 'gpu_ms' -or $entry.gpu_valid -ne $false)) {
        $value
    }
}
function Table-Row($tag, $values) {
    '<tr>' + (($values | ForEach-Object { "<$tag>$(Escape-Html $_)</$tag>" }) -join '') + '</tr>'
}
function Write-Timings($items) {
    if (!$items.Count) { return '<p>No timing data.</p>' }
    foreach ($field in 'cpu_ms','gpu_ms') {
        "<h4>$field</h4><table>"
        Table-Row 'th' @('Pass','CPU ms','GPU ms','Samples')
        $items | Sort-Object -Property @{Expression={ Metric $_ $field };Descending=$true} | Select-Object -First 12 |
            ForEach-Object { Table-Row 'td' @($_.name,(Metric $_ 'cpu_ms'),(Metric $_ 'gpu_ms'),$_.samples) }
        '</table>'
    }
}
function Write-Capture($data) {
    "<h2>$(Escape-Html (Split-Path $data.Folder -Leaf))</h2>"
    foreach ($name in 'ui_composition.bmp','shadow_mask.bmp') {
        $path = Join-Path $data.Folder $name
        if (Test-Path -LiteralPath $path -PathType Leaf) {
            $encoded = [Convert]::ToBase64String([IO.File]::ReadAllBytes($path))
            "<figure><img alt='$name' src='data:image/bmp;base64,$encoded'><figcaption>$name</figcaption></figure>"
        }
    }
    '<h3>Normal frame (normal_frame.json)</h3><table>'
    Table-Row 'th' @('Frame','Renderer CPU ms','GPU ms','Present interval ms')
    $frame = $data.Normal.render
    Table-Row 'td' @($frame.frame,(Metric $frame 'cpu_ms'),(Metric $frame 'gpu_ms'),$data.Normal.resources.present_interval_ms)
    '</table>'
    Write-Timings @($frame.passes | Where-Object { $_.name })
    "<h3>Recent resolved frames (pass_timing.jsonl, $(Escape-Html $data.Header.frames) frames)</h3>"
    if ($null -ne $data.Header.first_frame -and $null -ne $data.Header.last_frame) {
        "<p>Frame range: $(Escape-Html $data.Header.first_frame) to $(Escape-Html $data.Header.last_frame).</p>"
    }
    Write-Timings $data.Recent
    '<h3>Capture frame (passes.jsonl)</h3><p>GPU readback and image export perturb this frame.</p>'
    Write-Timings $data.Passes
    Write-Terrain $data.Details.terrain_batches
    '<h3>Scene, settings and caches</h3><pre>'
    Escape-Html (([ordered]@{
        scene = $data.Normal.scene_identity
        native_shadows = $data.Normal.resources.native_shadows
        shadow_sources = $data.Normal.shadow_source_same_present
        details = $data.Details | Select-Object -Property * -ExcludeProperty terrain_batches
    }) | ConvertTo-Json -Depth 20)
    '</pre>'
}
function Write-Terrain($terrain) {
    '<h3>Terrain batches</h3>'
    if (!$terrain) { return '<p>Terrain batch observations unavailable.</p>' }
    "<p>Source: $(Escape-Html $terrain.source). Engine frame $(Escape-Html $terrain.engine_frame), presentation $(Escape-Html $terrain.presentation_frame). Ground cover $(Escape-Html $terrain.ground_cover), terrain slim $(Escape-Html $terrain.terrain_slim). Dropped rows: $(Escape-Html $terrain.dropped).</p>"
    '<table>'
    Table-Row 'th' @('Order','Flush / layout / batch','Cover prepasses before','Contact map','Draw records','Layout triangles','Phase / prepassed','Decision','Reasons','Selected path','Program','Miss slot / lists','Submitted / pending / failed')
    foreach ($row in $terrain.batches) {
        Table-Row 'td' @($row.order,"$($row.flush) / $($row.layout) / $($row.batch)",$row.preceding_cover_prepasses,
          $row.contact_map,$row.draw_records,$row.layout_triangles,"$($row.material_phase) / $($row.prepassed)",
          $row.decision,($row.reasons -join ', '),$row.selected_path,$row.program,
          "$($row.has_miss_slot) / $($row.miss_lists)","$($row.submitted) / $($row.pending) / $($row.failed)")
    }
    '</table>'
}
function Get-TerrainGroups($terrain) {
    $result = @{}
    foreach ($row in $terrain.batches) {
        $phase = if ($row.preceding_cover_prepasses) { 'After cover prepass' } else { 'Before or without cover prepass' }
        $reasons = if ($row.reasons) { $row.reasons -join ', ' } else { '-' }
        $key = "$phase | $($row.decision) | $($row.selected_path) | $reasons"
        $result[$key] += 1
    }
    $result
}
function Write-TerrainComparison($a,$b) {
    '<h3>Terrain decisions by phase</h3>'
    if (!$a -or !$b) { return '<p>Terrain batch observations unavailable in one or both captures.</p>' }
    $left, $right = (Get-TerrainGroups $a), (Get-TerrainGroups $b)
    '<table>'
    Table-Row 'th' @('Phase | decision | selected path | reasons','A rows','B rows')
    foreach ($key in @($left.Keys) + @($right.Keys) | Sort-Object -Unique) {
        $x = if ($left.ContainsKey($key)) { $left[$key] } elseif (!$a.dropped) { 0 }
        $y = if ($right.ContainsKey($key)) { $right[$key] } elseif (!$b.dropped) { 0 }
        Table-Row 'td' @($key,$x,$y)
    }
    '</table>'
}
function Write-Deltas($a, $b, $label) {
    "<h3>$label</h3><table>"
    Table-Row 'th' @('Pass','Metric','A','B','B - A')
    $left, $right = @{}, @{}
    foreach ($item in $a) { if ($item) { $left[$(if ($item.name) {$item.name} else {'Frame'})] = $item } }
    foreach ($item in $b) { if ($item) { $right[$(if ($item.name) {$item.name} else {'Frame'})] = $item } }
    foreach ($name in @($left.Keys) + @($right.Keys) | Sort-Object -Unique) {
        foreach ($field in 'cpu_ms','gpu_ms') {
            $x, $y = (Metric $left[$name] $field), (Metric $right[$name] $field)
            $delta = if ($null -ne $x -and $null -ne $y) { $y - $x }
            Table-Row 'td' @($name,$field,$x,$y,$delta)
        }
    }
    '</table>'
}
function Scene-Key($value) {
    if (!$value.main_outer_resource -or !$value.camera_context.valid -or $value.published_source_membership_truncated) {
        return
    }
    @($value.main_outer_resource, $value.main_mob_resource, $value.published_source_membership,
      $value.camera_context.world_to_clip, $value.time_of_day) | ConvertTo-Json -Depth 10 -Compress
}

$first = Read-Capture $Capture
$second = if ($Compare) { Read-Capture $Compare }
if (!$Output) { $Output = Join-Path $first.Folder 'summary.html' }
$report = @(
    '<!doctype html><meta charset="utf-8"><title>F11 capture</title><style>body{font:16px system-ui;margin:2rem;color:#172131;background:#fafafa}img{max-width:min(100%,960px)}table{border-collapse:collapse;margin:1rem 0}td,th{padding:.25rem .65rem;border:1px solid #ccc;text-align:left}pre{overflow:auto}</style>'
    '<h1>F11 capture</h1><p>Dash = data unavailable. Pass times are not summed.</p>'
    if ($second) {
        '<h2>A to B</h2>'
        $sceneA = Scene-Key $first.Normal.scene_identity
        $sceneB = Scene-Key $second.Normal.scene_identity
        if (!$sceneA -or !$sceneB -or $sceneA -cne $sceneB) {
            '<p><strong>Scenes differ or a match could not be established. Check conditions before interpreting deltas.</strong></p>'
        }
        $settingsA, $settingsB = $first.Details.settings, $second.Details.settings
        if (!$settingsA -or !$settingsB) { '<p>Settings unavailable in one or both captures.</p>' }
        '<h3>Changed settings</h3><table>'
        Table-Row 'th' @('Setting','A','B')
        $keys = @($settingsA.PSObject.Properties.Name) + @($settingsB.PSObject.Properties.Name)
        foreach ($key in $keys | Where-Object { $_ } | Sort-Object -Unique) {
            if ($settingsA.$key -cne $settingsB.$key) { Table-Row 'td' @($key,$settingsA.$key,$settingsB.$key) }
        }
        '</table>'
        Write-Deltas @($first.Normal.render) @($second.Normal.render) 'Normal frame'
        Write-Deltas $first.Recent $second.Recent 'Recent resolved frames'
        Write-TerrainComparison $first.Details.terrain_batches $second.Details.terrain_batches
        '<h3>Cache counters</h3><p>Lifetime and world-epoch counters can cover different durations.</p><table>'
        Table-Row 'th' @('Group','Metric','A','B','B - A')
        foreach ($group in 'static_shadows','portrait','pso') {
            $a, $b = $first.Details.$group, $second.Details.$group
            $names = @($a.PSObject.Properties.Name) + @($b.PSObject.Properties.Name)
            foreach ($name in $names | Where-Object { $_ } | Sort-Object -Unique) {
                $x, $y = $a.$name, $b.$name
                if ($x -isnot [ValueType] -and $y -isnot [ValueType]) { continue }
                if ($x -is [bool] -or $y -is [bool]) { continue }
                $delta = if ($null -ne $x -and $null -ne $y) { $y - $x }
                Table-Row 'td' @($group,$name,$x,$y,$delta)
            }
        }
        '</table>'
    }
    Write-Capture $first
    if ($second) { Write-Capture $second }
)
[IO.File]::WriteAllLines($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output),
    [string[]]$report, [Text.UTF8Encoding]::new($false))
if ($OpenFolder) { Invoke-Item -LiteralPath $first.Folder }
