[Setup]
AppId={{9B7A2C41-4E8D-4F19-A3E1-7C9D52B01F11}
AppName=Liquid Warp Pro
AppVersion=1.1.1
AppPublisher=BajrangSTORE
DefaultDirName={commonpf}\Common Files\OFX\Plugins\LiquidWarpPro.ofx.bundle
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
OutputDir=..\release\Windows
OutputBaseFilename=LiquidWarpPro_Windows_x64_Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern

[Files]
Source: "..\build-win\dist\LiquidWarpPro.ofx.bundle\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Messages]
FinishedLabel=Liquid Warp Pro has been installed into DaVinci Resolve's OpenFX directory.%n%nPlease restart DaVinci Resolve to find it under:%nEffects -> Open FX / Video Transitions -> BajrangSTORE FX -> Liquid Warp Pro.
