param(
    [Parameter(Mandatory = $true)]
    [string]$Port,
    [ValidateSet("Read", "Discoverable", "NotDiscoverable", "Pairable", "NotPairable")]
    [string]$Action = "Read"
)

$ErrorActionPreference = "Stop"
$serial = [System.IO.Ports.SerialPort]::new(
    $Port, 115200, [System.IO.Ports.Parity]::None, 8,
    [System.IO.Ports.StopBits]::One
)
$serial.ReadTimeout = 3000
$serial.WriteTimeout = 2000
$serial.DtrEnable = $true

function Read-Exact([int]$Length) {
    $buffer = [byte[]]::new($Length)
    $offset = 0
    while ($offset -lt $Length) {
        $n = $serial.Read($buffer, $offset, $Length - $offset)
        if ($n -le 0) { throw "Timed out reading SP-1 response." }
        $offset += $n
    }
    return ,$buffer
}

function Send-UsbCommand([byte]$Command, [byte[]]$Payload) {
    $length = [BitConverter]::GetBytes([uint32]$Payload.Length)
    $frame = [byte[]]::new(5 + $Payload.Length)
    $frame[0] = $Command
    [Array]::Copy($length, 0, $frame, 1, 4)
    if ($Payload.Length -gt 0) {
        [Array]::Copy($Payload, 0, $frame, 5, $Payload.Length)
    }
    $serial.Write($frame, 0, $frame.Length)
    $header = Read-Exact 5
    $status = $header[0]
    $replyLength = [BitConverter]::ToUInt32($header, 1)
    if ($replyLength -gt 4096) { throw "Unexpected response length: $replyLength" }
    $reply = if ($replyLength -gt 0) { Read-Exact ([int]$replyLength) } else { [byte[]]@() }
    if ($status -ne 0) { throw "SP-1 rejected USB command 0x$('{0:X2}' -f $Command)." }
    return ,$reply
}

try {
    $serial.Open()
    Start-Sleep -Milliseconds 150

    switch ($Action) {
        "Discoverable"    { $hci = [byte[]](0x19,0x08,0x00,0x02,0x00,0x01,0x01) }
        "NotDiscoverable" { $hci = [byte[]](0x19,0x08,0x00,0x02,0x00,0x00,0x00) }
        "Pairable"        { $hci = [byte[]](0x19,0x09,0x00,0x01,0x00,0x01) }
        "NotPairable"     { $hci = [byte[]](0x19,0x09,0x00,0x01,0x00,0x00) }
        default           { $hci = $null }
    }

    if ($null -ne $hci) {
        [void](Send-UsbCommand 0x14 $hci)
        Write-Host "Validated Bluetooth control packet transmitted: $Action"
        Start-Sleep -Milliseconds 300
    }

    $reply = Send-UsbCommand 0x13 ([byte[]]@())
    if ($reply.Length -lt 7) { throw "Malformed Bluetooth diagnostic response." }
    $ready = $reply[0]
    $dropped = [BitConverter]::ToUInt32($reply, 1)
    $count = [BitConverter]::ToUInt16($reply, 5)
    if ($count -gt 64 -or $reply.Length -ne (7 + $count)) {
        throw "Malformed UART receive data."
    }

    Write-Host "UART initialized: $ready"
    Write-Host "RX bytes dropped: $dropped"
    if ($count -gt 0) {
        $rx = $reply[7..($reply.Length - 1)]
        Write-Host ("Module response/event bytes: " + (($rx | ForEach-Object { $_.ToString("X2") }) -join " "))
    } else {
        Write-Host "No module response bytes captured in this sample."
    }
    Write-Host "A transmitted command is not confirmed until its module Command Status/Complete response is decoded."
}
finally {
    if ($serial.IsOpen) { $serial.Close() }
}
