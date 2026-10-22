
- list COM ports via powershell
    [System.IO.Ports.SerialPort]::GetPortNames()
- Allow executing scripts:
    Get-ChildItem -Path ./tools -Recurse | Unblock-File
    Set-ExecutionPolicy -ExecutionPolicy Bypass -Scope CurrentUser
