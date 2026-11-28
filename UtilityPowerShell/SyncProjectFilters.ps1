# Visual Studio のソリューションエクスプローラー（既定のフィルタ表示）を、実際のフォルダ構成と同じ見た目にするスクリプト
#
# やること:
#   1. .vcxproj に登録されているのに実物が無いファイルを、登録から外す
#   2. シェーダーなど「ビルドには使わないが見せたいファイル」を、ビルドしない項目（None）として登録する
#   3. .vcxproj.filters を作り直し、全ファイルをフォルダと同じ階層のフィルタに振り分ける
#   4. src の下にあるのにプロジェクトに入っていない .cpp / .h を表示する（表示だけで、登録はしない）
#
# 使い方:
#   ・このファイルを右クリック →「PowerShell で実行」
#   ・ターミナルから: powershell -ExecutionPolicy Bypass -File .\UtilityPowerShell\SyncProjectFilters.ps1
#   ・Visual Studio を開いたまま実行すると「再読み込みしますか」と聞かれるので「すべて再読み込み」を押す
#   ・ファイルを追加・移動したあとに何度実行してもよい（同じ状態なら何も書き換えない）
#
# オプション（ターミナルから実行するときだけ）:
#   -DryRun   : 何が変わるかを表示するだけで、ファイルは書き換えない
#   -NoPrompt : 書き込み前の確認と、最後の Enter 待ちをしない
#
# ※ 日本語を含むので「UTF-8 (BOM付き)」で保存すること（BOM が無いと Windows PowerShell 5.1 で文字化けして動かない）

param(
    [switch]$DryRun,
    [switch]$NoPrompt
)

# エラーが起きたらその場で止める（中途半端な .vcxproj を書かないため）
$ErrorActionPreference = "Stop"

# ===== 設定（必要ならここを変更） =====
$projectFolderName = "NobleEngine"            # .vcxproj が入っているフォルダ
$projectFileName   = "NobleEngine.vcxproj"

# ビルドには使わないが、ソリューションエクスプローラーに出したいファイル（Folder はプロジェクトフォルダからの相対パス）
$showOnlyFiles = @(
    @{ Folder = "assets\shaders"; Extensions = @(".hlsl", ".hlsli", ".md") }
    # @{ Folder = "assets\application"; Extensions = @(".json") }   # データも見せたいときは、この行の先頭の # を外す
)

# 「プロジェクトに入っていないファイル」を探す場所と種類（表示するだけ）
$checkFolders    = @("src")
$checkExtensions = @(".cpp", ".h", ".hpp")

# ===== 小さな道具 =====

$msbuildNs = "http://schemas.microsoft.com/developer/msbuild/2003"

# ファイルではない項目（構成の一覧・参照など）。これらには触らない
$nonFileItemTypes = @("ProjectConfiguration", "ProjectReference", "Reference", "Filter", "ProjectCapability")

# パスの大文字小文字を区別しない集合（Windows のファイル名は区別しないため）
function New-PathSet { return New-Object 'System.Collections.Generic.HashSet[string]' ([System.StringComparer]::OrdinalIgnoreCase) }

# Enter / y なら $true。-NoPrompt のときは確認せずに $true
function Read-YesNo([string]$message) {
    if ($NoPrompt) { return $true }
    try { $answer = Read-Host "$message [Y/n]" } catch { return $false }
    if ($null -eq $answer) { return $false }
    return ($answer -match '^\s*$' -or $answer -match '^\s*(y|yes|ｙ|はい)')
}

# .vcxproj に書かれたパスを、実際に調べられるパスに直す（MSBuild は %20 のような書き方をすることがある）
function Get-FullPath([string]$include) {
    return Join-Path $projectDir ([System.Uri]::UnescapeDataString($include))
}

# フィルタ名から、毎回同じ GUID を作る（実行するたびに GUID が変わって git の差分が増えないようにするため）
function Get-StableGuid([string]$text) {
    $md5 = [System.Security.Cryptography.MD5]::Create()
    try { $bytes = $md5.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($text.ToLowerInvariant())) }
    finally { $md5.Dispose() }
    return "{" + ([System.Guid]::new($bytes)).ToString() + "}"
}

# ファイルの入っているフォルダ名（= フィルタ名）。直下のファイルは空文字
function Get-FilterName([string]$include) {
    $path = $include.Replace("/", "\")
    $index = $path.LastIndexOf("\")
    if ($index -lt 0) { return "" }
    return $path.Substring(0, $index)
}

# 要素を、その前の改行・インデントごと取り除く（残すと空行が残るため）
function Remove-ElementWithIndent([System.Xml.XmlNode]$node) {
    $parent = $node.ParentNode
    $previous = $node.PreviousSibling
    if ($null -ne $previous -and $previous.NodeType -eq [System.Xml.XmlNodeType]::Whitespace) {
        [void]$parent.RemoveChild($previous)
    }
    [void]$parent.RemoveChild($node)
}

# .vcxproj に登録されているファイル項目を全部集める
function Get-FileItems([System.Xml.XmlDocument]$doc) {
    $items = New-Object 'System.Collections.Generic.List[System.Xml.XmlElement]'
    foreach ($group in $doc.DocumentElement.ChildNodes) {
        if ($group.NodeType -ne [System.Xml.XmlNodeType]::Element -or $group.LocalName -ne "ItemGroup") { continue }
        foreach ($node in $group.ChildNodes) {
            if ($node.NodeType -ne [System.Xml.XmlNodeType]::Element) { continue }
            if ($nonFileItemTypes -contains $node.LocalName) { continue }
            if (-not $node.HasAttribute("Include")) { continue }
            $items.Add($node)
        }
    }
    return ,$items
}

# パスの一覧を「上から 3 階層のフォルダ: 件数」にまとめて表示する（DTL のように何百件もあると読めないため）
function Write-PathSummary([string[]]$paths, [string]$color) {
    $paths |
        Group-Object { ($_.Split("\") | Select-Object -First 3) -join "\" } |
        Sort-Object Name |
        ForEach-Object {
            if ($_.Count -eq 1) { Write-Host ("    {0}" -f $_.Group[0]) -ForegroundColor $color }
            else { Write-Host ("    {0}\ ... {1} 件" -f $_.Name, $_.Count) -ForegroundColor $color }
        }
}

# XML をメモリ上で文字列（UTF-8 BOM 付き・CRLF）にする。中身が変わっていないときに書き込まないため
function Convert-XmlToBytes([System.Xml.XmlDocument]$doc, [bool]$indent) {
    $settings = New-Object System.Xml.XmlWriterSettings
    $settings.Encoding = New-Object System.Text.UTF8Encoding($true)
    $settings.Indent = $indent
    $settings.IndentChars = "  "
    $settings.NewLineChars = "`r`n"
    $settings.NewLineHandling = [System.Xml.NewLineHandling]::Replace
    $stream = New-Object System.IO.MemoryStream
    $writer = [System.Xml.XmlWriter]::Create($stream, $settings)
    try { $doc.Save($writer) } finally { $writer.Close() }
    return ,$stream.ToArray()
}

function Test-SameBytes([byte[]]$a, [string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $false }
    $b = [System.IO.File]::ReadAllBytes($path)
    if ($a.Length -ne $b.Length) { return $false }
    for ($i = 0; $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { return $false } }
    return $true
}

# ===== 本体 =====
$failed = $false
try {
    Write-Host "=== ソリューションエクスプローラーの表示をフォルダ構成にそろえます ===" -ForegroundColor Cyan

    # ----- 場所を決める（このスクリプトの場所から上にたどって .vcxproj を探す） -----
    $root = $PSScriptRoot
    while ($root -and -not (Test-Path -LiteralPath (Join-Path $root "$projectFolderName\$projectFileName"))) {
        $root = Split-Path $root -Parent
    }
    if (-not $root) {
        throw "$projectFolderName\$projectFileName が見つかりません。このスクリプトはソリューションのあるフォルダかその下に置いてください。"
    }
    $projectDir  = (Resolve-Path -LiteralPath (Join-Path $root $projectFolderName)).ProviderPath
    $projectPath = Join-Path $projectDir $projectFileName
    $filtersPath = "$projectPath.filters"
    Write-Host "  プロジェクト: $projectPath"

    # ----- .vcxproj を読む -----
    # 触らない部分の改行や空要素の書き方をそのまま残すため、空白も含めて読み込む
    $project = New-Object System.Xml.XmlDocument
    $project.PreserveWhitespace = $true
    $project.Load($projectPath)
    $items = Get-FileItems $project

    # ----- [1] 実物が無いファイルを登録から外す -----
    Write-Host "[1/4] 実物が無いのに登録されているファイルを探しています..."
    $missing = @($items | Where-Object {
        $include = $_.GetAttribute("Include")
        # ワイルドカードや $(...) を使った書き方は、ここでは判定できないので残す
        if ($include -match '[\*\?]|\$\(') { return $false }
        -not (Test-Path -LiteralPath (Get-FullPath $include))
    })
    if ($missing.Count -eq 0) {
        Write-Host "  ありません"
    }
    else {
        Write-Host ("  {0} 件を登録から外します:" -f $missing.Count) -ForegroundColor Yellow
        Write-PathSummary ($missing | ForEach-Object { $_.GetAttribute("Include") }) "Yellow"
        foreach ($node in $missing) { Remove-ElementWithIndent $node }
    }

    # ----- [2] 見せたいファイルを None（ビルドしない）で登録する -----
    Write-Host "[2/4] シェーダーなど、ビルドしないファイルを追加しています..."
    $registered = New-PathSet
    foreach ($node in (Get-FileItems $project)) { [void]$registered.Add($node.GetAttribute("Include")) }

    $toAdd = New-Object 'System.Collections.Generic.List[string]'
    foreach ($entry in $showOnlyFiles) {
        $folder = Join-Path $projectDir $entry.Folder
        if (-not (Test-Path -LiteralPath $folder)) {
            Write-Host "  $($entry.Folder) がありません（設定を確認してください）" -ForegroundColor Yellow
            continue
        }
        Get-ChildItem -LiteralPath $folder -Recurse -File |
            Where-Object { $entry.Extensions -contains $_.Extension.ToLowerInvariant() } |
            ForEach-Object {
                $relative = $_.FullName.Substring($projectDir.Length).TrimStart("\")
                if (-not $registered.Contains($relative)) { $toAdd.Add($relative); [void]$registered.Add($relative) }
            }
    }
    if ($toAdd.Count -eq 0) {
        Write-Host "  追加するものはありません"
    }
    else {
        Write-Host ("  {0} 件を追加します:" -f $toAdd.Count) -ForegroundColor Green
        Write-PathSummary $toAdd.ToArray() "Green"

        # None が入っている ItemGroup を探す。無ければ、最後のファイル用 ItemGroup の後ろに作る
        $noneGroup = $null
        $lastItemGroup = $null
        foreach ($node in $project.DocumentElement.ChildNodes) {
            if ($node.NodeType -ne [System.Xml.XmlNodeType]::Element -or $node.LocalName -ne "ItemGroup") { continue }
            if ($node.HasAttribute("Label")) { continue }
            $lastItemGroup = $node
            if ($null -eq $noneGroup -and $node.SelectSingleNode("*[local-name()='None']")) { $noneGroup = $node }
        }
        if ($null -eq $noneGroup) {
            $noneGroup = $project.CreateElement("ItemGroup", $msbuildNs)
            $anchor = if ($null -ne $lastItemGroup) { $lastItemGroup } else { $project.DocumentElement.FirstChild }
            [void]$project.DocumentElement.InsertAfter($noneGroup, $anchor)
            [void]$project.DocumentElement.InsertAfter($project.CreateWhitespace("`n  "), $anchor)
        }

        # 既存の None と新しい None をまとめて、パス順に並べ直す
        $noneItems = New-Object 'System.Collections.Generic.List[System.Xml.XmlElement]'
        foreach ($node in @($noneGroup.ChildNodes)) {
            if ($node.NodeType -eq [System.Xml.XmlNodeType]::Element) { $noneItems.Add($node) }
            [void]$noneGroup.RemoveChild($node)
        }
        foreach ($path in $toAdd) {
            $element = $project.CreateElement("None", $msbuildNs)
            $element.SetAttribute("Include", $path)
            $noneItems.Add($element)
        }
        foreach ($node in ($noneItems | Sort-Object { $_.LocalName -ne "None" }, { $_.GetAttribute("Include") })) {
            [void]$noneGroup.AppendChild($project.CreateWhitespace("`n    "))
            [void]$noneGroup.AppendChild($node)
        }
        [void]$noneGroup.AppendChild($project.CreateWhitespace("`n  "))
    }

    # 中身が空になった ItemGroup を消す
    foreach ($group in @($project.DocumentElement.ChildNodes)) {
        if ($group.NodeType -ne [System.Xml.XmlNodeType]::Element -or $group.LocalName -ne "ItemGroup") { continue }
        if ($group.HasAttribute("Label")) { continue }
        if (@($group.ChildNodes | Where-Object { $_.NodeType -eq [System.Xml.XmlNodeType]::Element }).Count -eq 0) {
            Remove-ElementWithIndent $group
        }
    }

    # ----- [3] .vcxproj.filters を作り直す -----
    Write-Host "[3/4] フィルタをフォルダ構成どおりに作り直しています..."
    $items = Get-FileItems $project

    # フィルタ名の一覧（途中の階層も必要。src\engine\DirectX があれば src と src\engine も作る）
    $filterNames = New-PathSet
    foreach ($node in $items) {
        $name = Get-FilterName $node.GetAttribute("Include")
        while ($name) {
            [void]$filterNames.Add($name)
            $name = Get-FilterName $name
        }
    }

    $filters = New-Object System.Xml.XmlDocument
    [void]$filters.AppendChild($filters.CreateXmlDeclaration("1.0", "utf-8", $null))
    $filtersRoot = $filters.CreateElement("Project", $msbuildNs)
    $filtersRoot.SetAttribute("ToolsVersion", "4.0")
    [void]$filters.AppendChild($filtersRoot)

    $filterGroup = $filters.CreateElement("ItemGroup", $msbuildNs)
    [void]$filtersRoot.AppendChild($filterGroup)
    foreach ($name in ($filterNames | Sort-Object)) {
        $filter = $filters.CreateElement("Filter", $msbuildNs)
        $filter.SetAttribute("Include", $name)
        $id = $filters.CreateElement("UniqueIdentifier", $msbuildNs)
        $id.InnerText = Get-StableGuid $name
        [void]$filter.AppendChild($id)
        [void]$filterGroup.AppendChild($filter)
    }

    # 種類ごと（ClCompile / ClInclude / None ...）に、.vcxproj に出てくる順で ItemGroup を作る
    $types = @($items | ForEach-Object { $_.LocalName } | Select-Object -Unique)
    foreach ($type in $types) {
        $group = $filters.CreateElement("ItemGroup", $msbuildNs)
        [void]$filtersRoot.AppendChild($group)
        foreach ($node in ($items | Where-Object { $_.LocalName -eq $type } | Sort-Object { $_.GetAttribute("Include") })) {
            $include = $node.GetAttribute("Include")
            $item = $filters.CreateElement($type, $msbuildNs)
            $item.SetAttribute("Include", $include)
            $filterName = Get-FilterName $include
            if ($filterName) {
                $child = $filters.CreateElement("Filter", $msbuildNs)
                $child.InnerText = $filterName
                [void]$item.AppendChild($child)
            }
            [void]$group.AppendChild($item)
        }
    }
    Write-Host ("  フィルタ {0} 個 / ファイル {1} 件" -f $filterNames.Count, $items.Count)

    # ----- [4] プロジェクトに入っていない src のファイルを表示する -----
    Write-Host "[4/4] フォルダにはあるのにプロジェクトに入っていないファイルを探しています..."
    $registered = New-PathSet
    foreach ($node in $items) { [void]$registered.Add($node.GetAttribute("Include")) }
    $unlisted = New-Object 'System.Collections.Generic.List[string]'
    foreach ($folder in $checkFolders) {
        $full = Join-Path $projectDir $folder
        if (-not (Test-Path -LiteralPath $full)) { continue }
        Get-ChildItem -LiteralPath $full -Recurse -File |
            Where-Object { $checkExtensions -contains $_.Extension.ToLowerInvariant() } |
            ForEach-Object {
                $relative = $_.FullName.Substring($projectDir.Length).TrimStart("\")
                if (-not $registered.Contains($relative)) { $unlisted.Add($relative) }
            }
    }
    if ($unlisted.Count -eq 0) {
        Write-Host "  ありません"
    }
    else {
        Write-Host ("  {0} 件あります（ビルドにもソリューションエクスプローラーにも出ません。要らなければ削除、要るなら Visual Studio で追加）:" -f $unlisted.Count) -ForegroundColor Yellow
        foreach ($path in ($unlisted | Sort-Object)) { Write-Host "    $path" -ForegroundColor Yellow }
    }

    # ----- 書き込む -----
    $projectBytes = Convert-XmlToBytes $project $false
    $filtersBytes = Convert-XmlToBytes $filters $true
    $projectChanged = -not (Test-SameBytes $projectBytes $projectPath)
    $filtersChanged = -not (Test-SameBytes $filtersBytes $filtersPath)

    Write-Host ""
    if (-not $projectChanged -and -not $filtersChanged) {
        Write-Host "すでにそろっています。書き換えるものはありません。" -ForegroundColor Cyan
    }
    elseif ($DryRun) {
        $changedNames = @()
        if ($projectChanged) { $changedNames += $projectFileName }
        if ($filtersChanged) { $changedNames += "$projectFileName.filters" }
        Write-Host ("-DryRun なので書き込みません（変わるファイル: {0}）" -f ($changedNames -join ", ")) -ForegroundColor Cyan
    }
    elseif (Read-YesNo "この内容で .vcxproj と .vcxproj.filters を書き換えますか？") {
        if ($projectChanged) { [System.IO.File]::WriteAllBytes($projectPath, $projectBytes); Write-Host "  書き換えました: $projectFileName" -ForegroundColor Green }
        if ($filtersChanged) { [System.IO.File]::WriteAllBytes($filtersPath, $filtersBytes); Write-Host "  書き換えました: $projectFileName.filters" -ForegroundColor Green }
        Write-Host "  Visual Studio を開いている場合は「すべて再読み込み」を押してください。元に戻すときは、この 2 ファイルの変更を git で取り消せば戻ります。"
    }
    else {
        Write-Host "書き込みをやめました。" -ForegroundColor Cyan
    }
}
catch {
    $failed = $true
    Write-Host ""
    Write-Host "エラー: $($_.Exception.Message)" -ForegroundColor Red
}
finally {
    # 右クリック実行だとウィンドウがすぐ閉じて結果が読めないので、Enter を押すまで待つ
    if (-not $NoPrompt) {
        try { Read-Host "Enterキーで終了します" | Out-Null } catch { }
    }
}
if ($failed) { exit 1 }
exit 0