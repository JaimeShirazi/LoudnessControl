$ErrorActionPreference = 'Stop'

function Export-Image([string[]]$Options) {
    & magick @Options
    if ($LASTEXITCODE -ne 0) { throw "ImageMagick failed while exporting $($Options[-1])." }
}

Push-Location $PSScriptRoot
try {
    $dark = '#22252b'
    $icon = @('(', '-background', 'none', '-density', '1536', 'RSVG:icon.svg', '-resize', '760x760', ')')
    $logo = @('-background', 'none', '-density', '384', 'RSVG:logo.svg')

    Export-Image (@('-size', '1024x1024', 'xc:none', '-fill', $dark,
        '-draw', 'roundrectangle 32,32 991,991 207,207') + $icon +
        @('-gravity', 'center', '-composite', '-strip', 'PNG32:AppIcon.png'))
    Export-Image (@('-size', '1024x1024', "xc:$dark") + $icon +
        @('-gravity', 'center', '-composite', '-strip', 'PNG24:AppIcon-iPadOS.png'))
    Export-Image @('AppIcon.png', '-define', 'icon:auto-resize=256,128,64,48,32,24,16', 'Setup.ico')

    Export-Image ($logo + @('-resize', '620x', '-gravity', 'center', '-extent', '684x232',
        '-strip', 'PNG32:InstallerHeader.png'))
    Export-Image (@('-size', '278x736', 'xc:none', '-fill', $dark,
        '-draw', 'roundrectangle 12,444 265,704 24,24',
        '(', 'AppIcon.png', '-resize', '144x144', ')', '-geometry', '+67+464', '-composite',
        '(') + $logo + @('-resize', '222x', ')', '-geometry', '+28+624', '-composite',
        '-strip', 'PNG32:InstallerSidebar.png'))
}
finally {
    Pop-Location
}
