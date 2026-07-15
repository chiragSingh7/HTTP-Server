# Prints URLs to open on your phone (same Wi-Fi as this PC).

$port = 8080
$addrs = Get-NetIPAddress -AddressFamily IPv4 |
    Where-Object {
        $_.IPAddress -notlike "127.*" -and
        $_.PrefixOrigin -ne "WellKnown" -and
        $_.InterfaceAlias -notmatch "vEthernet|WSL|Loopback"
    }

if (-not $addrs) {
    Write-Host "No LAN IPv4 address found. Connect to Wi-Fi and run ipconfig."
    exit 1
}

Write-Host "Server must be running: .\build\Release\realtime_server.exe"
Write-Host ""
foreach ($a in $addrs) {
    $ip = $a.IPAddress
    Write-Host "  $($a.InterfaceAlias)"
    Write-Host "    http://${ip}:${port}/"
    Write-Host "    ws://${ip}:${port}/ws"
    Write-Host ""
}
