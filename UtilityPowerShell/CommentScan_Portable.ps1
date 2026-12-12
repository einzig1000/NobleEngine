# コメントの無いクラス・関数を一覧にするスクリプト(CommentScan_Portable.pyのps1版)
#
# ソリューションのあるフォルダ以下のC/C++ソースを簡易パースし、
#   クラスコメントの無いclass/struct
#   関数コメントの無い関数宣言
# をMarkdownに出力。-Rankingを付けると、長いのにコメントが少ない関数の一覧も表示
#
# 使い方:
#   このファイルを右クリックしてPowerShellで実行
#   ターミナルから: powershell -ExecutionPolicy Bypass -File .\UtilityPowerShell\FindMissingComments.ps1
#
# オプション(ターミナルから実行するときだけ):
#   -All               : 絞り込まずに全件を出力
#   -Ranking 50        : 処理コメント候補の上位50件も表示
#   -Exclude Lib,Tools : 追加で除外するフォルダ名
#   -Root フォルダ      : 調べるフォルダ(省略するとソリューションのあるフォルダ)
#   -NoPrompt          : 最後のEnter待ちをしない
#
# 出力: 調べたフォルダ直下のMissingClassComments.md / MissingFunctionComments.md
#
# 絞り込み(既定):
#   クラス: ヘッダーにあり、外から見えるもの(.cpp内のローカル型・privateな入れ子の型を除く)
#   関数  : アクセサ・演算子・ライフサイクル系(Initialize/Update/Drawなど)を除き、
#           ヘッダーでpublic/protectedに宣言されていて、overrideでないもの
#
# 判定ルール:
#   宣言の直前の行(連続するコメント行を遡る)か、同じ行にコメントがあればコメントあり
#   // ===== のような区切り線だけならコメントなし
#   コンストラクタ/デストラクタ/= default/= deleteは対象外
#   .cppはヘッダーに宣言の無い関数(無名名前空間・staticのヘルパーなど)だけ対象
#   本物のC++パーサーではないので、マクロや複雑なテンプレートでは誤判定あり
#
# 日本語を含むのでUTF-8(BOM付き)で保存(BOMが無いとWindows PowerShell 5.1で文字化けして動かない)

param(
    [switch]$All,
    [int]$Ranking = 0,
    [string[]]$Exclude = @(),
    [string]$Root = "",
    [switch]$NoPrompt
)

# エラーが起きたらその場で止める
$ErrorActionPreference = "Stop"

# ===== 設定(必要ならここを変更) =====
$headerExtensions = @(".h", ".hh", ".hpp", ".hxx")
$sourceExtensions = @(".c", ".cc", ".cpp", ".cxx")

# 中に入らないフォルダ名(どの深さでも一致したら除外、大文字小文字は区別)
# 外部ライブラリ・ビルド出力・アセット置き場など
$excludeDirNames = @(
    "externals", "external", "extern", "third_party", "thirdparty", "ThirdParty", "vendor", "vendors",
    "libs", "lib", "packages", "node_modules",
    "Assets", "assets", "Resources", "resources",
    "build", "Build", "out", "bin", "obj", "x64", "x86", "Win32", "Debug", "Release", "Intermediate", "Binaries",
    "generated", "Generated"
)

$classReportName    = "MissingClassComments.md"
$functionReportName = "MissingFunctionComments.md"

# 文の先頭がこれなら関数宣言ではない
$skipPrefixes = @("return", "using", "typedef", "static_assert", "friend", "if", "for", "while", "switch", "case", "goto", "delete", "new", "throw", "co_return")

# ===== 判定用の正規表現(大文字小文字は区別) =====

# ソースを区切る単位(上から順に試す)
# 文字列は閉じずに改行が来たらそこまで(元のpyと同じ)
$tokenRegex = [regex]::new(
    '\n' +                                                          # 改行
    '|#(?<=(?:^|\n)[ \t]*#)(?:\\\n|[^\n])*' +                       # 行頭の#から始まるプリプロセッサ行(\で次の行に続くものも)
    '|//[^\n]*' +                                                   # 行コメント
    '|/\*[\s\S]*?(?:\*/|\z)' +                                      # ブロックコメント
    '|"(?<=R")(?<delimiter>[^(]*)\((?:[\s\S]*?\)\k<delimiter>"|[\s\S]*\z)' +  # 生文字列 R"xxx(...)xxx"
    '|"(?:\\[^\n]|[^"\\\n])*(?:"|\\?\n|\\?\z)' +                    # 文字列
    '|''(?:\\[^\n]|[^''\\\n])*(?:''|\\?\n|\\?\z)' +                 # 文字
    '|[^\n/"''#;{}:]+' +                                            # ふつうの文字の並び
    '|[\s\S]',                                                      # それ以外の1文字(; { } : / #)
    'Compiled')

$whitespaceRegex   = [regex]'\s+'
$dividerRegex      = [regex]'^\s*//+\s*[=\-#*]{3,}'
$namespaceRegex    = [regex]'\bnamespace\b'
$enumRegex         = [regex]'\benum\b'
$classHeadRegex    = [regex]'^(template\s*<.*>\s*)?(class|struct|union)\s+(?:alignas\([^)]*\)\s*)?(?:__declspec\([^)]*\)\s*)?(\w+)'
$anonymousRegex    = [regex]'^(template\s*<.*>\s*)?(class|struct|union)\s*$'
$anonymousBaseRegex = [regex]'^(class|struct|union)\s*:'
$classKeywordRegex = [regex]'^(template\s*<.*>\s*)?class\b'
$classKindRegex    = [regex]'\b(class|struct|union)\b'
$funcNameRegex     = [regex]'(operator\s*\S+|~?[\w:]+)$'
$macroRegex        = [regex]'^[A-Z_0-9]+$'
$defaultedRegex    = [regex]'=\s*(delete|default)\s*$'
$accessorRegex     = [regex]'^(Get|Set|Is|Has|Can|Enable|Disable)[A-Z]?'
$overrideRegex     = [regex]'\)\s*(const\s*)?(noexcept\s*)?(override|final)\b'
$lifecycleRegex    = [regex]'^(Initialize|Init|Finalize|Shutdown|Update|Tick|Draw|Render|DrawImGui|Save|Load|Reset|Clear|Release|Create|Destroy|Begin|End|Execute|Boot)$'

$ordinal = [System.StringComparison]::Ordinal
$spaceAndTab = [char[]]" `t"
$accessWords = [System.Collections.Generic.HashSet[string]]::new([string[]]@("public", "private", "protected"))

# ===== 小さな道具 =====

# 連続する空白を1つにまとめる
function Join-Words([string]$text) {
    return $whitespaceRegex.Replace($text.Trim(), " ")
}

function Test-StartsWithAny([string]$text, [string[]]$prefixes) {
    foreach ($prefix in $prefixes) {
        if ($text.StartsWith($prefix, $ordinal)) { return $true }
    }
    return $false
}

function Test-Header([string]$file) {
    return (Test-EndsWithAny $file.ToLowerInvariant() $headerExtensions)
}

function Test-EndsWithAny([string]$text, [string[]]$suffixes) {
    foreach ($suffix in $suffixes) {
        if ($text.EndsWith($suffix, $ordinal)) { return $true }
    }
    return $false
}

# 文字列中の改行の数
function Get-NewlineCount([string]$text) {
    return $text.Split("`n").Length - 1
}

function New-Scope([string]$type, [string]$name) {
    return [pscustomobject]@{ Type = $type; Name = $name }
}

# 関数の中の{はすべてこれ(使い回し)
$otherScope = New-Scope "other" ""

# {の前の文から、開くスコープの種類を判定(ns/class/enum/func/other)
function Get-ScopeType([string]$text, $scope) {
    $parent = if ($scope.Count -gt 0) { $scope[$scope.Count - 1].Type } else { "ns" }
    if ($parent -cne "ns" -and $parent -cne "class") { return $otherScope }
    $t = Join-Words $text
    if ($namespaceRegex.IsMatch($t) -or $t.StartsWith('extern "', $ordinal)) { return New-Scope "ns" "" }
    if ($enumRegex.IsMatch($t)) { return New-Scope "enum" "" }
    $m = $classHeadRegex.Match($t)
    if ($m.Success -and -not $t.Split(":")[0].Contains("(") -and -not $t.Contains("=")) { return New-Scope "class" $m.Groups[3].Value }
    if ($t.Split("(")[0].Contains("=") -or $t.EndsWith("=", $ordinal)) { return New-Scope "other" "" }
    if ($t.Contains("(")) { return New-Scope "func" "" }
    if ($anonymousRegex.IsMatch($t) -or $anonymousBaseRegex.IsMatch($t)) { return New-Scope "class" "<anonymous>" }
    return New-Scope "other" ""
}

# 文の一覧に入れる1件
function New-Statement([string]$kind, [string]$text, [int]$start, [int]$end, $scope, $access) {
    return [pscustomobject]@{
        Kind     = $kind
        Text     = $text
        Start    = $(if ($start -gt 0) { $start } else { $end })
        End      = $end
        Scope    = $scope.ToArray()
        # 外側のどれか1つでもprivateなら外からは見えない(protectedは派生クラス向けとして公開扱い)
        IsPublic = -not $access.Contains("private")
    }
}

# 1ファイルを読み、行/コメントのある行番号/文の一覧を返す
function Read-CppSource([string]$path) {
    $src = [System.IO.File]::ReadAllText($path, [System.Text.UTF8Encoding]::new($false))
    $src = $src.Replace("`r`n", "`n").Replace("`r", "`n")

    $commentLines = [System.Collections.Generic.HashSet[int]]::new()
    $stmts  = [System.Collections.Generic.List[object]]::new()
    $scope  = [System.Collections.Generic.List[object]]::new()
    $access = [System.Collections.Generic.List[string]]::new()   # scopeと同じ深さのアクセス指定子
    $buf = [System.Text.StringBuilder]::new()
    $bufStart = 0
    $line = 1
    $atLineStart = $true

    # PowerShell 7では長い文字列を.NETのメソッドに渡すたびに時間がかかるので、
    # $srcを渡すのは最初の1回(と、まれな読み直し)だけ
    $startAt = 0
    while ($startAt -ge 0) {
        $restartAt = -1
        foreach ($m in $tokenRegex.Matches($src, $startAt)) {
            $tok = $m.Value
            $c = $tok[0]

            if ($c -eq "`n") {
                $line++
                $atLineStart = $true
                [void]$buf.Append(" ")
            }
            elseif ($c -eq "#" -and $atLineStart) {
                # プリプロセッサ行は丸ごと飛ばす
                $line += Get-NewlineCount $tok
            }
            elseif ($c -eq "/" -and $tok.Length -gt 1) {
                $atLineStart = $false
                if ($tok[1] -eq "/") {
                    [void]$commentLines.Add($line)
                }
                else {
                    $count = Get-NewlineCount $tok
                    for ($k = $line; $k -le $line + $count; $k++) { [void]$commentLines.Add($k) }
                    $line += $count
                }
            }
            elseif ($c -eq '"' -or $c -eq "'") {
                # 文字列は中身を捨てて""だけ残す
                # 生文字列の中の改行は数え、ふつうの文字列が改行で終わったときは数えない(元のpyと同じ)
                $atLineStart = $false
                if ($c -eq '"' -and $m.Groups["delimiter"].Success) { $line += Get-NewlineCount $tok }
                [void]$buf.Append([string]$c + $c)
            }
            elseif ($c -eq ";" -or $c -eq "{" -or $c -eq "}" -or $c -eq ":" -or $c -eq "/" -or $c -eq "#") {
                $atLineStart = $false
                if ($bufStart -eq 0) { $bufStart = $line }

                if ($c -eq ";") {
                    $stmts.Add((New-Statement "decl" $buf.ToString().Trim() $bufStart $line $scope $access))
                    [void]$buf.Clear(); $bufStart = 0
                }
                elseif ($c -eq "{") {
                    $text = $buf.ToString().Trim()
                    $scopeType = Get-ScopeType $text $scope
                    $stmts.Add((New-Statement "open" $text $bufStart $line $scope $access))
                    [void]$buf.Clear(); $bufStart = 0
                    $scope.Add($scopeType)
                    # classは既定がprivate、structは既定がpublic
                    if ($scopeType.Type -ceq "class" -and $classKeywordRegex.IsMatch((Join-Words $text))) { $access.Add("private") }
                    else { $access.Add("public") }
                }
                elseif ($c -eq "}") {
                    $text = $buf.ToString().Trim()
                    if ($text.Length -gt 0) { $stmts.Add((New-Statement "decl" $text $bufStart $line $scope $access)) }
                    [void]$buf.Clear(); $bufStart = 0
                    if ($scope.Count -gt 0) {
                        $scope.RemoveAt($scope.Count - 1)
                        $access.RemoveAt($access.Count - 1)
                    }
                }
                elseif ($c -eq ":" -and $accessWords.Contains($buf.ToString().Trim())) {
                    # public: などのアクセス指定子
                    if ($access.Count -gt 0) { $access[$access.Count - 1] = $buf.ToString().Trim() }
                    [void]$buf.Clear(); $bufStart = 0
                }
                else {
                    [void]$buf.Append($c)
                    # 閉じない文字列の次の行の#は行頭扱いにならないので、#の次から読み直す(元のpyと同じ)
                    if ($c -eq "#" -and $tok.Length -gt 1) {
                        $restartAt = $m.Index + 1
                        break
                    }
                }
            }
            else {
                # ふつうの文字の並び(行頭の空白だけなら行頭扱いのまま)
                if ($atLineStart -and $tok.Trim($spaceAndTab).Length -gt 0) { $atLineStart = $false }
                if ($bufStart -eq 0 -and -not [string]::IsNullOrWhiteSpace($tok)) { $bufStart = $line }
                [void]$buf.Append($tok)
            }
        }
        $startAt = $restartAt
    }

    return [pscustomobject]@{
        Lines        = $src.Split("`n")
        CommentLines = $commentLines
        Stmts        = $stmts
    }
}

# 文から関数名と、(の前までの部分を取り出す(<>の中の(は無視)
function Get-FuncName([string]$text) {
    $t = Join-Words $text
    $depth = 0
    for ($idx = $t.IndexOfAny("<>(".ToCharArray()); $idx -ge 0; $idx = $t.IndexOfAny("<>(".ToCharArray(), $idx + 1)) {
        $ch = $t[$idx]
        if ($ch -eq "<") { $depth++ }
        elseif ($ch -eq ">") { if ($depth -gt 0) { $depth-- } }
        elseif ($depth -eq 0) {
            $head = $t.Substring(0, $idx).TrimEnd()
            $m = $funcNameRegex.Match($head)
            return [pscustomobject]@{ Name = $(if ($m.Success) { $m.Groups[1].Value } else { $null }); Head = $head }
        }
    }
    return [pscustomobject]@{ Name = $null; Head = $t }
}

# 宣言の行か、その直前に続くコメント行があればtrue(区切り線だけは除く)
function Test-HasDoc([string[]]$lines, $commentLines, [int]$start, [int]$end) {
    for ($k = $start; $k -le $end; $k++) {
        if ($commentLines.Contains($k) -and -not $dividerRegex.IsMatch($lines[$k - 1])) { return $true }
    }
    $k = $start - 1
    while ($k -ge 1 -and $lines[$k - 1].Trim().StartsWith("#", $ordinal)) { $k-- }
    while ($k -ge 1 -and $commentLines.Contains($k)) {
        if (-not $dividerRegex.IsMatch($lines[$k - 1])) { return $true }
        $k--
    }
    return $false
}

# 調べるファイルを集める(ルートからの相対パス、/区切り、文字コード順)
function Get-SourceFiles([string]$rootPath, $excludeSet) {
    $extensions = $headerExtensions + $sourceExtensions
    $found = [System.Collections.Generic.List[string]]::new()
    $pending = [System.Collections.Generic.Stack[string]]::new()
    $pending.Push($rootPath)
    while ($pending.Count -gt 0) {
        $dir = $pending.Pop()
        try {
            $subDirs = [System.IO.Directory]::GetDirectories($dir)
            $dirFiles = [System.IO.Directory]::GetFiles($dir)
        }
        catch { continue }   # 開けないフォルダは飛ばす
        foreach ($sub in $subDirs) {
            $name = [System.IO.Path]::GetFileName($sub)
            if ($name.StartsWith(".", $ordinal) -or $excludeSet.Contains($name)) { continue }
            # ジャンクションなどのリンク先には入らない
            if (([System.IO.File]::GetAttributes($sub) -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) { continue }
            $pending.Push($sub)
        }
        foreach ($file in $dirFiles) {
            if (Test-EndsWithAny ([System.IO.Path]::GetFileName($file).ToLowerInvariant()) $extensions) {
                $found.Add($file.Substring($rootPath.Length).TrimStart("\", "/").Replace("\", "/"))
            }
        }
    }
    $sorted = $found.ToArray()
    [System.Array]::Sort($sorted, [System.StringComparer]::Ordinal)
    return ,$sorted
}

# 全ファイルを解析して、クラス/関数/関数本体の一覧を作る
function Invoke-Analyze([string]$rootPath, [string[]]$files) {
    $parsed = [System.Collections.Generic.List[object]]::new()
    foreach ($f in $files) { $parsed.Add((Read-CppSource ([System.IO.Path]::Combine($rootPath, $f)))) }

    # ヘッダーに出てくる関数名(.cppのヘルパー判定用)
    $headerFuncNames = [System.Collections.Generic.HashSet[string]]::new()
    for ($fi = 0; $fi -lt $files.Count; $fi++) {
        if (-not (Test-Header $files[$fi])) { continue }
        foreach ($st in $parsed[$fi].Stmts) {
            if (-not $st.Text.Contains("(")) { continue }
            $fn = Get-FuncName $st.Text
            if ($fn.Name) { [void]$headerFuncNames.Add(($fn.Name -split "::")[-1]) }
        }
    }

    $classes = [System.Collections.Generic.List[object]]::new()
    $funcs   = [System.Collections.Generic.List[object]]::new()
    $bodies  = [System.Collections.Generic.List[object]]::new()

    for ($fi = 0; $fi -lt $files.Count; $fi++) {
        $f = $files[$fi]
        $source = $parsed[$fi]
        $stmts = $source.Stmts
        $isHeader = Test-Header $f

        for ($idx = 0; $idx -lt $stmts.Count; $idx++) {
            $st = $stmts[$idx]
            $sc = $st.Scope

            # 関数の中などは見ない
            $insideBody = $false
            foreach ($x in $sc) { if ($x.Type -cne "ns" -and $x.Type -cne "class") { $insideBody = $true; break } }
            if ($insideBody) { continue }

            $t = Join-Words $st.Text
            if ($t.Length -eq 0) { continue }
            $classStack = [System.Collections.Generic.List[string]]::new()
            foreach ($x in $sc) { if ($x.Type -ceq "class") { $classStack.Add($x.Name) } }
            $enclosing = if ($classStack.Count -gt 0) { $classStack[$classStack.Count - 1] } else { $null }

            # クラス
            if ($st.Kind -ceq "open") {
                $scopeType = Get-ScopeType $st.Text $sc
                if ($scopeType.Type -ceq "class") {
                    $keyword = if ($t.StartsWith("template", $ordinal)) { $classKindRegex.Match($t).Groups[1].Value } else { $t.Split(" ")[0] }
                    $classes.Add([pscustomobject]@{
                        File   = $f
                        Line   = $st.Start
                        Name   = ((@($classStack) + $scopeType.Name) -join "::")
                        Kind   = $keyword
                        Doc    = (Test-HasDoc $source.Lines $source.CommentLines $st.Start $st.Start)
                        Header = $isHeader
                        Public = $st.IsPublic
                    })
                    continue
                }
            }

            # 関数
            if ((Test-StartsWithAny $t $skipPrefixes) -or -not $t.Contains("(")) { continue }
            if ($st.Kind -ceq "open" -and (Get-ScopeType $st.Text $sc).Type -cne "func") { continue }
            $fn = Get-FuncName $t
            $nm = $fn.Name
            $head = $fn.Head
            if (-not $nm) { continue }
            $parts = $nm -split "::"
            $base = $parts[-1]
            if ($macroRegex.IsMatch($base)) { continue }
            # 初期化付きの変数宣言は除く
            if ($head.Contains("=") -and -not $nm.StartsWith("operator", $ordinal)) { continue }
            # 名前空間直下で戻り値の型が無いものはマクロ呼び出しとみなす
            if ($head.Replace($nm, "").Trim().Length -eq 0 -and $null -eq $enclosing -and -not $nm.Contains("::")) { continue }

            $isCtor = $base.StartsWith("~", $ordinal) -or ($null -ne $enclosing -and $base -ceq $enclosing) -or ($nm.Contains("::") -and $parts[$parts.Count - 2] -ceq $base)
            $defaulted = $defaultedRegex.IsMatch($t)
            $isDefinition = $st.Kind -ceq "open"

            # 関数本体の範囲(次の同じ深さの文の手前まで)
            if ($isDefinition) {
                $endLine = $source.Lines.Count
                for ($j = $idx + 1; $j -lt $stmts.Count; $j++) {
                    if ($stmts[$j].Scope.Count -le $sc.Count) { $endLine = $stmts[$j].Start - 1; break }
                }
                $bodies.Add([pscustomobject]@{
                    File      = $f
                    Line      = $st.Start
                    End       = $endLine
                    Name      = $(if ($null -eq $enclosing) { $nm } else { $enclosing + "::" + $nm })
                    Source    = $source
                    Code      = 0
                    Comment   = 0
                    MaxIndent = 0
                })
            }

            if ($isCtor -or $defaulted) { continue }
            if (-not $isHeader) {
                if ($nm.Contains("::")) { continue }   # メンバ関数の定義(コメントはヘッダー側)
                if ($headerFuncNames.Contains($base) -or $base -ceq "main") { continue }
            }
            $funcs.Add([pscustomobject]@{
                File     = $f
                Line     = $st.Start
                Name     = $(if ($null -eq $enclosing -or $nm.Contains("::")) { $nm } else { $enclosing + "::" + $nm })
                Accessor = ($accessorRegex.IsMatch($base) -and (($isDefinition -and ($st.End - $st.Start) -le 2) -or -not $isDefinition))
                Doc      = (Test-HasDoc $source.Lines $source.CommentLines $st.Start $st.End)
                Header   = $isHeader
                Public   = $st.IsPublic
                Override = $overrideRegex.IsMatch($t)
            })
        }
    }

    # 関数本体の行数/コメント行数/最大インデント
    foreach ($b in $bodies) {
        $lines = $b.Source.Lines
        $commentLines = $b.Source.CommentLines
        for ($k = $b.Line; $k -le $b.End; $k++) {
            $ln = $lines[$k - 1]
            $trimmed = $ln.Trim()
            if ($trimmed.Length -eq 0) { continue }
            if ($commentLines.Contains($k) -and ($trimmed.StartsWith("//", $ordinal) -or $trimmed.StartsWith("/*", $ordinal) -or $trimmed.StartsWith("*", $ordinal))) {
                $b.Comment++
            }
            else {
                $b.Code++
                if ($commentLines.Contains($k)) { $b.Comment++ }
                $indent = $ln.Length - $ln.TrimStart("`t").Length
                if ($indent -gt $b.MaxIndent) { $b.MaxIndent = $indent }
            }
        }
    }

    return [pscustomobject]@{ Classes = $classes; Funcs = $funcs; Bodies = $bodies }
}

# ===== Markdown出力 =====

# 0: 優先度高 / 1: ライフサイクル系 / 2: アクセサ・演算子
function Get-FuncRank($func) {
    $base = ($func.Name -split "::")[-1]
    if ($func.Accessor -or $base.StartsWith("operator", $ordinal)) { return 2 }
    if ($lifecycleRegex.IsMatch($base)) { return 1 }
    return 0
}

function Test-TargetClass($class) {
    # .cpp内のローカル型と、privateな入れ子の型は外から使われないので除く
    return ($class.Header -and $class.Public)
}

function Test-TargetFunc($func) {
    # 優先度高のうち、ヘッダーで公開されていて、overrideでないもの(overrideは基底クラスのコメントで足りる)
    return ((Get-FuncRank $func) -eq 0 -and $func.Header -and $func.Public -and -not $func.Override)
}

# 先頭2階層のフォルダ名(ルート直下のファイルは(root))
function Get-Area([string]$file) {
    $parts = $file.Split("/")
    if ($parts.Count -le 1) { return "(root)" }
    return ($parts[0..([System.Math]::Min(2, $parts.Count - 1) - 1)] -join "/")
}

# キーごとに分ける(中の並びは元の順のまま)
function Group-ByKey($items, [scriptblock]$getKey) {
    $groups = [System.Collections.Specialized.OrderedDictionary]::new()
    foreach ($it in $items) {
        $key = & $getKey $it
        if (-not $groups.Contains($key)) { $groups[$key] = [System.Collections.Generic.List[object]]::new() }
        $groups[$key].Add($it)
    }
    return ,$groups
}

function Get-SortedKeys($groups) {
    $keys = [string[]]@($groups.Keys)
    [System.Array]::Sort($keys, [System.StringComparer]::Ordinal)
    return ,$keys
}

function Write-Report([string]$path, $lines) {
    [System.IO.File]::WriteAllText($path, ($lines -join "`r`n"), [System.Text.UTF8Encoding]::new($false))
}

function Add-FuncList($L, $items) {
    $byFile = Group-ByKey $items { param($it) $it.File }
    foreach ($f in $byFile.Keys) {
        $L.Add("### $f")
        $L.Add("")
        foreach ($it in $byFile[$f]) { $L.Add(('- `{0}` — [L{1}]({2}#L{1})' -f $it.Name, $it.Line, $f)) }
        $L.Add("")
    }
}

function Write-ClassReport([string]$path, $classes, [bool]$filtered) {
    $miss = @($classes | Where-Object { -not $_.Doc })
    $target = @(if ($filtered) { $miss | Where-Object { Test-TargetClass $_ } } else { $miss })
    $L = [System.Collections.Generic.List[string]]::new()
    $L.Add("# クラスコメントがない場所")
    $L.Add("")
    $L.Add(('`{0}` で自動抽出。対象 class/struct {1} 件中 **{2} 件** にコメントなし。' -f $scriptName, $classes.Count, $miss.Count))
    $L.Add("")
    if ($filtered) {
        $inHeader = @($miss | Where-Object { $_.Header })
        $L.Add("| 絞り込み | 件数 |")
        $L.Add("|---|---|")
        $L.Add(("| コメントなし | {0} |" -f $miss.Count))
        $L.Add(("| ↳ ヘッダーにあるもの(.cpp 内のローカル型を除く) | {0} |" -f $inHeader.Count))
        $L.Add(("| ↳ 外から見えるもの(private な入れ子の型を除く) | **{0}** |" -f $target.Count))
        $L.Add("")
        $L.Add("- データをまとめるだけの小さな struct は、メンバ名で意味が通じるなら後回しでよい")
        $L.Add(('- 除外したものも含めた全件は `{0} -All` で出力できる' -f $scriptCommand))
        $L.Add("")
    }
    else {
        $L.Add('- ネストした型(`Outer::Inner`)や .cpp 内のローカル struct も含む')
        $L.Add("")
    }
    $byArea = Group-ByKey $target { param($it) Get-Area $it.File }
    foreach ($area in (Get-SortedKeys $byArea)) {
        $L.Add(("## {0} ({1})" -f $area, $byArea[$area].Count))
        $L.Add("")
        $L.Add("| 型 | 種類 | 場所 |")
        $L.Add("|---|---|---|")
        foreach ($c in $byArea[$area]) { $L.Add(('| `{0}` | {1} | [{2}:{3}]({2}#L{3}) |' -f $c.Name, $c.Kind, $c.File, $c.Line)) }
        $L.Add("")
    }
    Write-Report $path $L
}

function Write-FuncReport([string]$path, $funcs, [bool]$filtered) {
    $miss = @($funcs | Where-Object { -not $_.Doc })
    $L = [System.Collections.Generic.List[string]]::new()
    $L.Add("# 関数コメントがない場所")
    $L.Add("")
    $L.Add(('`{0}` で自動抽出。対象関数 {1} 件中 **{2} 件** にコメントなし。' -f $scriptName, $funcs.Count, $miss.Count))
    $L.Add("")
    $L.Add('- コンストラクタ / デストラクタ / `= default` / `= delete` は対象外')
    $L.Add("")
    if ($filtered) {
        $high     = @($miss | Where-Object { (Get-FuncRank $_) -eq 0 })
        $inHeader = @($high | Where-Object { $_.Header })
        $public   = @($inHeader | Where-Object { $_.Public })
        $target   = @($public | Where-Object { -not $_.Override })
        $L.Add("| 絞り込み | 件数 |")
        $L.Add("|---|---|")
        $L.Add(("| コメントなし | {0} |" -f $miss.Count))
        $L.Add(("| ↳ アクセサ・演算子・ライフサイクル系(Get / Set / operator / Initialize / Update / Draw など)を除く | {0} |" -f $high.Count))
        $L.Add(("| ↳ ヘッダーで宣言されているもの(.cpp 内のヘルパーを除く) | {0} |" -f $inHeader.Count))
        $L.Add(("| ↳ public / protected のもの(private を除く) | {0} |" -f $public.Count))
        $L.Add(("| ↳ override でないもの(基底クラスのコメントで足りる) | **{0}** |" -f $target.Count))
        $L.Add("")
        $L.Add(('- 除外したものも含めた全件は `{0} -All` で出力できる' -f $scriptCommand))
        $L.Add("")
        $byArea = Group-ByKey $target { param($it) Get-Area $it.File }
        $areas = Get-SortedKeys $byArea
        $L.Add("| 場所 | 件数 |")
        $L.Add("|---|---|")
        foreach ($area in $areas) { $L.Add(("| {0} | {1} |" -f $area, $byArea[$area].Count)) }
        $L.Add("")
        foreach ($area in $areas) {
            $L.Add(("## {0} ({1})" -f $area, $byArea[$area].Count))
            $L.Add("")
            Add-FuncList $L $byArea[$area]
        }
    }
    else {
        $titles = @(
            "優先度 高: 名前だけでは役割・前提が分かりにくいもの",
            "優先度 中: ライフサイクル系 (Initialize / Update / Draw / Save / Load など)",
            "優先度 低: アクセサ・演算子 (Get / Set / Is / operator など)"
        )
        $notes = @(
            "",
            "呼ぶ順番や「毎フレーム呼ぶ」などの前提があるものだけ書けば十分。",
            "基本は不要。単位・座標系・所有権など、型から読み取れない情報があるものだけ書く。"
        )
        $ranks = @(
            [System.Collections.Generic.List[object]]::new(),
            [System.Collections.Generic.List[object]]::new(),
            [System.Collections.Generic.List[object]]::new()
        )
        foreach ($func in $miss) { $ranks[(Get-FuncRank $func)].Add($func) }
        $L.Add("| 優先度 | 件数 |")
        $L.Add("|---|---|")
        $L.Add(("| 高 | {0} |" -f $ranks[0].Count))
        $L.Add(("| 中 | {0} |" -f $ranks[1].Count))
        $L.Add(("| 低 | {0} |" -f $ranks[2].Count))
        $L.Add("")
        for ($r = 0; $r -lt 3; $r++) {
            $L.Add("## " + $titles[$r])
            $L.Add("")
            if ($notes[$r]) {
                $L.Add($notes[$r])
                $L.Add("")
            }
            Add-FuncList $L $ranks[$r]
        }
    }
    Write-Report $path $L
}

# 長いのにコメントが少ない関数の上位を表示
function Show-Ranking($bodies, [int]$top) {
    $order = 0
    $candidates = @(foreach ($b in $bodies) {
        $order++
        if ($b.Code -lt 30) { continue }
        [pscustomobject]@{
            Body  = $b
            Order = $order
            Score = $b.Code * [System.Math]::Pow(1.0 / (1 + $b.Comment), 0.5) + 5 * $b.MaxIndent
        }
    })
    Write-Host "code cmt nest  location  function"
    $candidates | Sort-Object @{ Expression = "Score"; Descending = $true }, Order | Select-Object -First $top | ForEach-Object {
        $b = $_.Body
        Write-Host ("{0,4} {1,3} {2,4}  {3}:{4}-{5}  {6}" -f $b.Code, $b.Comment, $b.MaxIndent, $b.File, $b.Line, $b.End, $b.Name)
    }
}

# ===== 本体 =====
$failed = $false
try {
    Write-Host "=== コメントの無いクラス・関数を探します ===" -ForegroundColor Cyan

    # ----- 調べるフォルダを決める(指定が無ければ、上にたどってソリューションのあるフォルダ) -----
    if ($Root) {
        $rootPath = (Resolve-Path -LiteralPath $Root).ProviderPath
    }
    else {
        $rootPath = $PSScriptRoot
        while ($rootPath -and @(Get-ChildItem -LiteralPath $rootPath -File -Force | Where-Object { $_.Extension -in ".slnx", ".sln" }).Count -eq 0) {
            $rootPath = Split-Path $rootPath -Parent
        }
        if (-not $rootPath) { throw "ソリューション(.slnx/.sln)のあるフォルダが見つかりません。-Rootで調べるフォルダを指定してください。" }
    }
    Write-Host "  調べるフォルダ: $rootPath"

    # Markdownに書くスクリプト名と、-Allで実行するときのコマンド
    $scriptName = Split-Path $PSCommandPath -Leaf
    $scriptCommand = if ($PSCommandPath.StartsWith($rootPath.TrimEnd("\") + "\", [System.StringComparison]::OrdinalIgnoreCase)) {
        ".\" + $PSCommandPath.Substring($rootPath.TrimEnd("\").Length + 1)
    } else { $PSCommandPath }

    # -File から呼ぶと -Exclude a,b が1つの文字列で届くので、ここで分ける
    $extraExcludes = @($Exclude | ForEach-Object { $_ -split "," } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    $excludeSet = [System.Collections.Generic.HashSet[string]]::new([string[]]($excludeDirNames + $extraExcludes), [System.StringComparer]::Ordinal)

    $files = Get-SourceFiles $rootPath $excludeSet
    Write-Host ("  {0} ファイルを解析しています..." -f $files.Count)
    $result = Invoke-Analyze $rootPath $files

    $filtered = -not $All
    $classPath    = Join-Path $rootPath $classReportName
    $functionPath = Join-Path $rootPath $functionReportName
    Write-ClassReport $classPath $result.Classes $filtered
    Write-FuncReport $functionPath $result.Funcs $filtered

    $missClasses = @($result.Classes | Where-Object { -not $_.Doc })
    $missFuncs   = @($result.Funcs | Where-Object { -not $_.Doc })
    Write-Host ""
    Write-Host ("  クラス: コメントなし {0} 件 / 絞り込み後 {1} 件" -f $missClasses.Count, @($missClasses | Where-Object { Test-TargetClass $_ }).Count)
    Write-Host ("  関数  : コメントなし {0} 件 / 絞り込み後 {1} 件" -f $missFuncs.Count, @($missFuncs | Where-Object { Test-TargetFunc $_ }).Count)
    Write-Host "  出力しました: $classPath" -ForegroundColor Green
    Write-Host "  出力しました: $functionPath" -ForegroundColor Green

    if ($Ranking -gt 0) {
        Write-Host ""
        Show-Ranking $result.Bodies $Ranking
    }
}
catch {
    $failed = $true
    Write-Host ""
    Write-Host "エラー: $($_.Exception.Message)" -ForegroundColor Red
}
finally {
    # 右クリック実行だとウィンドウがすぐ閉じて結果が読めないので、Enterを押すまで待つ
    if (-not $NoPrompt) {
        try { Read-Host "Enterキーで終了します" | Out-Null } catch { }
    }
}
if ($failed) { exit 1 }
exit 0