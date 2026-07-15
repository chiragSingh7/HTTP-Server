# Run in PowerShell as Administrator:
#   Set-ExecutionPolicy -Scope Process Bypass -Force
#   .\scripts\allow-firewall.ps1

$rules = @(
    @{ Name = "Realtime Server HTTP (8080)"; Port = 8080 },
    @{ Name = "Realtime Server TCP (9000)"; Port = 9000 }
)

foreach ($r in $rules) {
    $existing = Get-NetFirewallRule -DisplayName $r.Name -ErrorAction SilentlyContinue
    if ($existing) {
        Write-Host "Rule already exists: $($r.Name)"
        continue
    }
    New-NetFirewallRule -DisplayName $r.Name `
        -Direction Inbound `
        -Action Allow `
        -Protocol TCP `
        -LocalPort $r.Port `
        | Out-Null
    Write-Host "Added firewall rule: $($r.Name) (TCP $($r.Port))"
}

Write-Host ""
Write-Host "Find your PC IPv4 address (Wi-Fi):"
Get-NetIPAddress -AddressFamily IPv4 |
    Where-Object { $_.IPAddress -notlike "127.*" -and $_.PrefixOrigin -ne "WellKnown" } |
    Select-Object InterfaceAlias, IPAddress |
    Format-Table -AutoSize

Write-Host "On your phone open: http://<IPAddress>:8080"
