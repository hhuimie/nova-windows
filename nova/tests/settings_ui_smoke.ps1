[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Deployer,
    [Parameter(Mandatory = $true)][string]$Receipt
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# This test deliberately changes HKCU settings and starts a real UI: disposable runners only.
if ($env:GITHUB_ACTIONS -cne 'true' -or $env:RUNNER_ENVIRONMENT -cne 'github-hosted') {
    throw 'Settings UI smoke test is allowed only on a disposable GitHub-hosted Actions runner.'
}
if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) { throw 'Windows is required.' }
$Deployer = (Resolve-Path -LiteralPath $Deployer).Path
$Receipt = [IO.Path]::GetFullPath($Receipt)
if ([IO.Path]::GetFileName($Deployer) -cne 'WeaselDeployer.exe') { throw 'Expected WeaselDeployer.exe.' }

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class NovaSettingsSmoke {
    public delegate bool EnumProc(IntPtr hwnd, IntPtr data);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder text, int count);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern IntPtr SetFocus(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out Rect rect);
    [DllImport("user32.dll")] public static extern int MapWindowPoints(IntPtr from, IntPtr to, ref Rect rect, uint count);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr hwnd, int id);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true, EntryPoint="SendMessageTimeoutW")]
    static extern IntPtr SendTextTimeout(IntPtr hwnd, uint msg, IntPtr wp, StringBuilder lp, uint flags, uint timeout, out IntPtr result);
    public static long Send(IntPtr hwnd, uint msg, long wp, long lp) {
        IntPtr result;
        if (SendMessageTimeout(hwnd, msg, new IntPtr(wp), new IntPtr(lp), 2, 5000, out result) == IntPtr.Zero)
            throw new InvalidOperationException("SendMessageTimeout failed: " + msg);
        return result.ToInt64();
    }
    public static IntPtr Window(uint expectedPid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, d) => { uint pid; GetWindowThreadProcessId(h, out pid);
            if (pid == expectedPid && Class(h) == "NovaSettingsWindow") found = h;
            return true; }, IntPtr.Zero);
        return found;
    }
    public static IntPtr[] Children(IntPtr parent) {
        var items = new List<IntPtr>();
        EnumChildWindows(parent, (h, d) => { items.Add(h); return true; }, IntPtr.Zero);
        return items.ToArray();
    }
    public static string Class(IntPtr hwnd) { var text = new StringBuilder(256); GetClassName(hwnd, text, text.Capacity); return text.ToString(); }
    public static string Text(IntPtr hwnd) {
        var text = new StringBuilder(4096); IntPtr result;
        if (SendTextTimeout(hwnd, 0xD, new IntPtr(text.Capacity), text, 2, 5000, out result) == IntPtr.Zero)
            throw new InvalidOperationException("Cannot read window/control text");
        return text.ToString();
    }
    public static string[] Entries(IntPtr combo) {
        int count = checked((int)Send(combo, 0x146, 0, 0));
        if (count < 0 || count > 20) throw new InvalidOperationException("Invalid combo count");
        var entries = new List<string>();
        for (int i = 0; i < count; ++i) {
            int length = checked((int)Send(combo, 0x149, i, 0));
            if (length < 0 || length > 4096) throw new InvalidOperationException("Invalid combo text length");
            var text = new StringBuilder(length + 1); IntPtr result;
            if (SendTextTimeout(combo, 0x148, new IntPtr(i), text, 2, 5000, out result) == IntPtr.Zero || result.ToInt64() < 0)
                throw new InvalidOperationException("Cannot read combo text");
            entries.Add(text.ToString());
        }
        return entries.ToArray();
    }
}
'@
function Assert-True([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
    $script:checks++
}
function Assert-InClient([IntPtr]$Window, [IntPtr]$Control) {
    $client = [NovaSettingsSmoke+Rect]::new()
    $rect = [NovaSettingsSmoke+Rect]::new()
    Assert-True ([NovaSettingsSmoke]::IsWindowVisible($Control)) "Control is hidden: $([NovaSettingsSmoke]::Text($Control))"
    Assert-True ([NovaSettingsSmoke]::GetClientRect($Window, [ref]$client)) 'Cannot read client bounds.'
    Assert-True ([NovaSettingsSmoke]::GetWindowRect($Control, [ref]$rect)) 'Cannot read control bounds.'
    [void][NovaSettingsSmoke]::MapWindowPoints([IntPtr]::Zero, $Window, [ref]$rect, 2)
    Assert-True ($rect.Left -ge 0 -and $rect.Top -ge 0 -and $rect.Right -le $client.Right -and $rect.Bottom -le $client.Bottom -and $rect.Right -gt $rect.Left -and $rect.Bottom -gt $rect.Top) "Control outside client: $([NovaSettingsSmoke]::Text($Control))"
}
function Open-Settings {
    $script:process = Start-Process -FilePath $Deployer -ArgumentList '/nova' -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do {
        $window = [NovaSettingsSmoke]::Window([uint32]$script:process.Id)
        if ($window -ne [IntPtr]::Zero -and [NovaSettingsSmoke]::IsWindowVisible($window)) { break }
        if ($script:process.HasExited) { throw "Deployer exited before creating settings: $($script:process.ExitCode)" }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    Assert-True ($window -ne [IntPtr]::Zero) 'Settings window did not appear.'
    Assert-True ([NovaSettingsSmoke]::Text($window) -eq 'Nova 星语 设置') 'Wrong settings window title.'
    $scope = [NovaSettingsSmoke]::GetDlgItem($window, 175)
    Assert-True ($scope -ne [IntPtr]::Zero -and ![NovaSettingsSmoke]::IsWindowVisible($scope)) 'Locator scope dropdown should be hidden on the input page.'
    $tab = [NovaSettingsSmoke]::GetDlgItem($window, 100)
    Assert-True ([NovaSettingsSmoke]::Send($tab, 0x130B, 0, 0) -eq 0) 'Default page changed unexpectedly.'
    [void][NovaSettingsSmoke]::SetFocus($tab)
    [void][NovaSettingsSmoke]::Send($tab, 0x100, 0x27, 0)
    [void][NovaSettingsSmoke]::Send($tab, 0x101, 0x27, 0)
    Assert-True ([NovaSettingsSmoke]::Send($tab, 0x130B, 0, 0) -eq 1) 'Tab navigation did not select letter settings.'
    $visible = @([NovaSettingsSmoke]::Children($window) | Where-Object { [NovaSettingsSmoke]::IsWindowVisible($_) })
    foreach ($text in @('字母定位', '修饰键：', '定位方式：', '接管范围：')) {
        Assert-True (@($visible | Where-Object { [NovaSettingsSmoke]::Text($_) -eq $text }).Count -eq 1) "Missing visible label: $text"
    }
    foreach ($control in $visible) { Assert-InClient $window $control }
    $combos = @($visible | Where-Object { [NovaSettingsSmoke]::Class($_) -eq 'ComboBox' })
    $modifierCombo = [NovaSettingsSmoke]::GetDlgItem($window, 173)
    $modeCombo = [NovaSettingsSmoke]::GetDlgItem($window, 174)
    $scopeCombo = [NovaSettingsSmoke]::GetDlgItem($window, 175)
    $priorityToggle = [NovaSettingsSmoke]::GetDlgItem($window, 176)
    Assert-True ($priorityToggle -ne [IntPtr]::Zero -and [NovaSettingsSmoke]::IsWindowVisible($priorityToggle)) 'Missing visible highest-priority toggle.'
    Assert-True ($combos.Count -eq 4) 'Expected overview plus three locator dropdowns.'
    Assert-True ($combos -contains $modifierCombo -and $combos -contains $modeCombo -and $combos -contains $scopeCombo) 'All locator dropdowns must be visible on the options page.'
    return $window
}
function Close-Settings([IntPtr]$Window) {
    [void][NovaSettingsSmoke]::Send($Window, 0x10, 0, 0)
    Assert-True ($script:process.WaitForExit(10000)) 'Settings did not close.'
    Assert-True ($script:process.ExitCode -eq 0) 'Settings returned a failure code.'
    $script:process.Dispose()
    $script:process = $null
}
function Select-Option([IntPtr]$Window, [int]$Id, [int]$Index, [string]$Name, [int]$Expected) {
    $combo = [NovaSettingsSmoke]::GetDlgItem($Window, $Id)
    Assert-True ([NovaSettingsSmoke]::Send($combo, 0x14E, $Index, 0) -eq $Index) 'Cannot select dropdown entry.'
    [void][NovaSettingsSmoke]::Send($Window, 0x111, (0x10000 -bor $Id), $combo.ToInt64())
    Assert-True ($script:registry.GetValue($Name, -1) -eq $Expected) "Real save handler did not persist $Name=$Expected"
    if ($Name -eq 'NovaLetterJumpModifier' -or $Name -eq 'NovaLetterJumpScope') {
        foreach ($view in @([Microsoft.Win32.RegistryView]::Registry32, [Microsoft.Win32.RegistryView]::Registry64)) {
            $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::CurrentUser, $view)
            $key = $null
            try {
                $key = $base.OpenSubKey('Software\Nova')
                Assert-True ($null -ne $key -and $key.GetValue($Name, -1) -eq $Expected) "Save handler did not persist $Name=$Expected in $view"
            } finally {
                if ($null -ne $key) { $key.Dispose() }
                $base.Dispose()
            }
        }
    }
}
$script:checks = 0
$script:process = $null
$script:registry = $null
$original = @{}
$scopeViews = @()
$result = [ordered]@{ status = 'running'; deployer = $Deployer; sha256 = (Get-FileHash -LiteralPath $Deployer).Hash; checks = 0; error = $null; scope = 'Real settings window, visible controls and client bounds, dropdown contents, defaults, save handlers and reopen persistence. Does not validate candidate navigation or visual pixels.' }
try {
    $script:registry = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Software\Nova')
    foreach ($name in @('NovaLetterJumpModifier', 'NovaLetterJumpMode')) {
        if ($script:registry.GetValueNames() -contains $name) { $original[$name] = @{ value = $script:registry.GetValue($name); kind = $script:registry.GetValueKind($name) } }
        $script:registry.DeleteValue($name, $false)
    }
    foreach ($view in @([Microsoft.Win32.RegistryView]::Registry32, [Microsoft.Win32.RegistryView]::Registry64)) {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::CurrentUser, $view)
        try { $key = $base.CreateSubKey('Software\Nova') } finally { $base.Dispose() }
        $originalScope = $null
        if ($key.GetValueNames() -contains 'NovaLetterJumpScope') { $originalScope = @{ value = $key.GetValue('NovaLetterJumpScope'); kind = $key.GetValueKind('NovaLetterJumpScope') } }
        $scopeViews += @{ key = $key; original = $originalScope }
    }
    foreach ($view in $scopeViews) { $view.key.DeleteValue('NovaLetterJumpScope', $false) }
    $window = Open-Settings
    $modifier = [NovaSettingsSmoke]::GetDlgItem($window, 173)
    $mode = [NovaSettingsSmoke]::GetDlgItem($window, 174)
    $scope = [NovaSettingsSmoke]::GetDlgItem($window, 175)
    $result.modifier_entries = @([NovaSettingsSmoke]::Entries($modifier))
    $result.mode_entries = @([NovaSettingsSmoke]::Entries($mode))
    $result.scope_entries = @([NovaSettingsSmoke]::Entries($scope))
    Assert-True (($result.modifier_entries -join '|') -ceq 'Ctrl（默认）|Alt|Ctrl+Alt|关闭') 'Wrong modifier entries.'
    Assert-True (($result.mode_entries -join '|') -ceq '任意字母|音节首字母 → 音节前（默认）|音节首字母 → 整个音节后') 'Wrong mode entries.'
    Assert-True (($result.scope_entries -join '|') -ceq '当前候选可定位字母（其余整条快捷键放行，默认）|全部 A-Z（无匹配也拦截）') 'Wrong scope entries.'
    Assert-True ([NovaSettingsSmoke]::Send($modifier, 0x147, 0, 0) -eq 0) 'Default modifier is not Ctrl.'
    Assert-True ([NovaSettingsSmoke]::Send($mode, 0x147, 0, 0) -eq 1) 'Default mode is not syllable-before.'
    Assert-True ([NovaSettingsSmoke]::Send($scope, 0x147, 0, 0) -eq 0) 'Default scope is not current mode candidate letters.'
    $values = @(4, 8, 12, 0)
    for ($i = 0; $i -lt 4; $i++) { Select-Option $window 173 $i 'NovaLetterJumpModifier' $values[$i] }
    for ($i = 0; $i -lt 3; $i++) { Select-Option $window 174 $i 'NovaLetterJumpMode' $i }
    for ($i = 0; $i -lt 2; $i++) { Select-Option $window 175 $i 'NovaLetterJumpScope' $i }
    Close-Settings $window
    $window = Open-Settings
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 173), 0x147, 0, 0) -eq 3) 'Modifier did not persist after reopen.'
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 174), 0x147, 0, 0) -eq 2) 'Mode did not persist after reopen.'
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 175), 0x147, 0, 0) -eq 1) 'Scope did not persist after reopen.'
    Close-Settings $window
    $script:registry.SetValue('NovaLetterJumpModifier', 99, [Microsoft.Win32.RegistryValueKind]::DWord)
    $script:registry.SetValue('NovaLetterJumpMode', 99, [Microsoft.Win32.RegistryValueKind]::DWord)
    foreach ($view in $scopeViews) { $view.key.SetValue('NovaLetterJumpScope', 99, [Microsoft.Win32.RegistryValueKind]::DWord) }
    $window = Open-Settings
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 173), 0x147, 0, 0) -eq 0) 'Invalid modifier did not fall back to Ctrl.'
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 174), 0x147, 0, 0) -eq 1) 'Invalid mode did not fall back to syllable-before.'
    Assert-True ([NovaSettingsSmoke]::Send([NovaSettingsSmoke]::GetDlgItem($window, 175), 0x147, 0, 0) -eq 0) 'Invalid scope did not fall back to current mode candidate letters.'
    Close-Settings $window
    $result.status = 'passed'
} catch {
    $result.status = 'failed'
    $result.error = $_.Exception.Message
    throw
} finally {
    if ($null -ne $script:process) {
        # Only this test's exact child may be stopped, and only behind the hosted-runner gate.
        if (!$script:process.HasExited) { $script:process.Kill(); $script:process.WaitForExit() }
        $script:process.Dispose()
    }
    if ($null -ne $script:registry) {
        foreach ($name in @('NovaLetterJumpModifier', 'NovaLetterJumpMode')) {
            if ($original.ContainsKey($name)) { $script:registry.SetValue($name, $original[$name].value, $original[$name].kind) }
            else { $script:registry.DeleteValue($name, $false) }
        }
        $script:registry.Dispose()
    }
    foreach ($view in $scopeViews) {
        try {
            if ($null -ne $view.original) { $view.key.SetValue('NovaLetterJumpScope', $view.original.value, $view.original.kind) }
            else { $view.key.DeleteValue('NovaLetterJumpScope', $false) }
        } finally { $view.key.Dispose() }
    }
    $result.checks = $script:checks
    New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($Receipt)) | Out-Null
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $Receipt -Encoding utf8
    Write-Host "Settings UI smoke: $($result.status), $script:checks checks; receipt: $Receipt"
}
