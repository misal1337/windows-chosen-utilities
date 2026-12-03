# Signs a release's exe on the maintainer's PC and puts it back in the GitHub release.
#
# GitHub Actions builds the exe from this repository's source and leaves it in a DRAFT release (see
# .github/workflows/build.yml). The signing key is in Certum's SimplySign cloud, so it never touches GitHub:
# log in to SimplySign Desktop first, then run
#     .\sign-release.ps1 v2.0            # sign, upload, fix the SHA-256 line; the release stays a draft
#     .\sign-release.ps1 v2.0 -Publish   # the same, then publish the draft
#
# Needs gh logged in to the repository, and the code-signing certificate in Cert:\CurrentUser\My.
param(
    [Parameter(Mandatory = $true)][string]$Tag,
    [switch]$Publish
)
$ErrorActionPreference = 'Stop'

$Thumbprint = '37D93907D31141625DE81027CDAAC9AECBCBDF33'   # the Certum open-source code-signing certificate
$Timestamp  = 'http://time.certum.pl'
$Asset      = 'Windows.Chosen.Utilities.exe'
$Repo       = 'misal1337/windows-chosen-utilities'

$tools = "$HOME\wcu-tools"
if (Test-Path "$tools\gh\bin") { $env:PATH = "$tools\mingit\cmd;$tools\gh\bin;$env:PATH" }

function Invoke-Gh {
    $out = & gh @args
    if ($LASTEXITCODE -ne 0) { throw "gh $($args -join ' ') failed ($LASTEXITCODE)" }
    $out
}

$cert = Get-Item "Cert:\CurrentUser\My\$Thumbprint" -ErrorAction SilentlyContinue
if (-not $cert -or -not $cert.HasPrivateKey) { throw "The code-signing certificate isn't in Cert:\CurrentUser\My. Is SimplySign Desktop logged in?" }
if ($cert.NotAfter -lt (Get-Date)) { throw "The code-signing certificate expired on $($cert.NotAfter). Renew it at Certum." }

$info = Invoke-Gh release view $Tag --repo $Repo --json isDraft | ConvertFrom-Json
if (-not $info.isDraft) { throw "$Tag is already published. Signing only works on a draft release." }

$dir = Join-Path $env:TEMP "wcu-sign-$Tag"
if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
New-Item -ItemType Directory $dir | Out-Null
$exe = Join-Path $dir $Asset
Invoke-Gh release download $Tag --repo $Repo --pattern $Asset --dir $dir | Out-Null

# The draft must hold the exe GitHub built for this tag
$ver = (Get-Item $exe).VersionInfo.ProductVersion
if ("v$ver" -ne $Tag) { throw "The draft's exe says $ver, not $Tag." }

$sig = Get-AuthenticodeSignature $exe
if ($sig.Status -eq 'Valid' -and $sig.SignerCertificate.Thumbprint -eq $Thumbprint) {
    "Already signed with this certificate; not signing again."
} else {
    if ($sig.Status -ne 'NotSigned') { throw "The draft's exe has an unexpected signature ($($sig.Status))." }
    "Unsigned SHA-256: $((Get-FileHash $exe -Algorithm SHA256).Hash.ToLower())"
    $ok = $false
    for ($i = 1; $i -le 3 -and -not $ok; $i++) {    # the timestamp server sometimes needs a second try
        $r = Set-AuthenticodeSignature -FilePath $exe -Certificate $cert -HashAlgorithm SHA256 -TimestampServer $Timestamp -IncludeChain All
        $ok = $r.Status -eq 'Valid'
        if (-not $ok) { "Signing attempt $i failed: $($r.StatusMessage)"; Start-Sleep 5 }
    }
    if (-not $ok) { throw "Signing failed." }
}

$sig = Get-AuthenticodeSignature $exe
if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Thumbprint -ne $Thumbprint) { throw "The signature didn't verify: $($sig.StatusMessage)" }
if (-not $sig.TimeStamperCertificate) { throw "The signature has no timestamp." }
"Signed by:    $($sig.SignerCertificate.Subject)"
"Timestamped:  $($sig.TimeStamperCertificate.Subject)"

$sha = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower()
"Signed SHA-256: $sha"
Invoke-Gh release upload $Tag $exe --repo $Repo --clobber | Out-Null

# Put the signed file's hash in the notes: replace the SHA-256 line, or add one above the Full Changelog link
$body = (Invoke-Gh release view $Tag --repo $Repo --json body | ConvertFrom-Json).body
$line = "**SHA-256** of ``$Asset``: ``$sha``"
$pattern = '\*\*SHA-256\*\* of `Windows\.Chosen\.Utilities\.exe`: `[0-9a-fA-F]{64}`'
if ($body -match $pattern) { $body = [regex]::Replace($body, $pattern, $line) }
elseif ($body -match '\*\*Full Changelog\*\*') { $body = $body -replace '(\*\*Full Changelog\*\*)', "$line`n`n`$1" }
else { $body = $body.TrimEnd() + "`n`n$line`n" }
$notes = Join-Path $dir 'notes.md'
[IO.File]::WriteAllText($notes, $body, (New-Object Text.UTF8Encoding $false))
Invoke-Gh release edit $Tag --repo $Repo --notes-file $notes | Out-Null
"Release notes now carry the signed SHA-256."

# A copy of what was published, in release\signed\<version>
$keep = Join-Path (Split-Path $PSScriptRoot -Parent) "release\signed\$($Tag.TrimStart('v'))"
New-Item -ItemType Directory -Force $keep | Out-Null
Copy-Item $exe, $notes $keep -Force
"Kept a copy in $keep"

if ($Publish) {
    Invoke-Gh release edit $Tag --repo $Repo --draft=false | Out-Null
    "Published $Tag."
} else {
    "$Tag is signed and still a draft. Check the notes, then: .\sign-release.ps1 $Tag -Publish"
}
