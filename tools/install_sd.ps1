param([Parameter(Mandatory=$true)][string]$CardRoot,[string]$MapPath,[switch]$DetailedMap)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $CardRoot -PathType Container)) { throw 'Card root does not exist' }
$root = (Resolve-Path -LiteralPath $CardRoot).Path
$project = Split-Path $PSScriptRoot -Parent
foreach($dir in 'www','audio','logs'){New-Item -Path (Join-Path $root $dir) -ItemType Directory -Force | Out-Null}
Copy-Item "$project/sd/www/*" "$root/www/" -Force
if($MapPath){Copy-Item -LiteralPath $MapPath -Destination "$root/www/shipping-areas.png" -Force}
elseif($DetailedMap){
  $temp = [IO.Path]::GetTempFileName()
  try {
    Invoke-WebRequest 'https://upload.wikimedia.org/wikipedia/commons/7/75/UK_shipping_forecast_zones.png' -OutFile $temp
    $b=[IO.File]::ReadAllBytes($temp)
    if($b.Length -lt 8 -or [BitConverter]::ToString($b,0,8) -ne '89-50-4E-47-0D-0A-1A-0A'){throw 'Invalid downloaded PNG'}
    Copy-Item $temp "$root/www/shipping-areas.png" -Force
  } finally { Remove-Item -LiteralPath $temp -Force }
}
Write-Host "Installed assets in $root/www. Safely eject the card."
