param(
    [Parameter(Mandatory = $true)]
    [string]$Port
)

$ErrorActionPreference = "Stop"

$serial = [System.IO.Ports.SerialPort]::new(
    $Port, 115200,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
)
$serial.ReadTimeout = 2000
$serial.WriteTimeout = 2000
$serial.DtrEnable = $true

function Read-Exact {
    param(
        [System.IO.Ports.SerialPort]$Serial,
        [int]$Length
    )

    $buffer = [byte[]]::new($Length)
    $offset = 0
    while ($offset -lt $Length) {
        $read = $Serial.Read($buffer, $offset, $Length - $offset)
        if ($read -le 0) {
            throw "Timed out while reading the SP-1 response."
        }
        $offset += $read
    }
    return ,$buffer
}

try {
    $serial.Open()
    Start-Sleep -Milliseconds 150

    # USB command frame: command 0x13, followed by a zero-length LE payload.
    $request = [byte[]](0x13, 0, 0, 0, 0)
    $serial.Write($request, 0, $request.Length)

    $header = Read-Exact -Serial $serial -Length 5
    $status = $header[0]
    $payloadLength = [BitConverter]::ToUInt32($header, 1)

    if ($status -ne 0) {
        throw ("SP-1 returned status 0x{0:X2}." -f $status)
    }
    if ($payloadLength -lt 7 -or $payloadLength -gt 71) {
        throw "Unexpected Bluetooth diagnostic payload length: $payloadLength"
    }

    $payload = Read-Exact -Serial $serial -Length ([int]$payloadLength)
    $ready = $payload[0]
    $dropped = [BitConverter]::ToUInt32($payload, 1)
    $count = [BitConverter]::ToUInt16($payload, 5)

    if ($count -gt 64 -or $payloadLength -ne (7 + $count)) {
        throw "Malformed Bluetooth diagnostic response."
    }

    Write-Host "UART device ready: $ready (1 means Zephyr UART initialized)"
    Write-Host "RX bytes dropped:  $dropped"
    Write-Host "Bytes captured:    $count"
    if ($count -gt 0) {
        $rx = $payload[7..($payload.Length - 1)]
        Write-Host ("Raw UART RX:       " + (($rx | ForEach-Object { $_.ToString("X2") }) -join " "))
    } else {
        Write-Host "Raw UART RX:       (none captured in this sample)"
    }
}
finally {
    if ($serial.IsOpen) {
        $serial.Close()
    }
}
