# Turns on a high contrast theme of Windows for the desktop session, which makes WebView2 force the colours of the page
# (forced-colors: active). No option of the browser does it. Used by the CI before UI-ForcedColors (#200).
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class HighContrast {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
  public struct Settings { public int Size; public int Flags; public IntPtr Scheme; }
  [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
  public static extern bool SystemParametersInfo(int action, int param, ref Settings settings, int change);
  public static bool TurnOn() {
    var settings = new Settings { Flags = 1, Scheme = Marshal.StringToHGlobalUni("High Contrast Black") };
    settings.Size = Marshal.SizeOf(settings);
    return SystemParametersInfo(0x43 /* SPI_SETHIGHCONTRAST */, settings.Size, ref settings, 3 /* save and tell */);
  }
}
"@
if (-not [HighContrast]::TurnOn()) { throw "The high contrast theme could not be turned on" }
Start-Sleep -Seconds 5  # The theme is applied after the call returns
