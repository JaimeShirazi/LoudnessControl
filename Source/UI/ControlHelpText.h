#pragma once

#include "../Parameters.h"

namespace loudness::ui
{
// Edit the panel's help text here. Dial entries follow parameters::DialId.
namespace helpText
{
    inline constexpr std::array<const char*, parameters::dials.size()> dials {{
        "Sets the loudness the compressor works toward, in LUFS.", // Target
        "Sets how quickly the leveller and spectral EQ follow changes in the signal.", // Algorithm Speed
        "Reduces loud passages toward Target. Higher values apply more gain reduction.", // Downward
        "Raises quiet passages toward Target, above the silence threshold.", // Upward
        "Sets the level below which the quiet-region gain takes effect.", // Silence Threshold
        "Adjusts input gain before spectral processing and compression.", // Pregain
        "Sets the peak ceiling for the processed signal before mixing in the dry signal.", // Limiter Peak
        "Sets the limiter response. Unlink it to use a speed independent of the main Speed dial.", // Limiter Speed
        "Sets gain in the silence region. Positive values add a fixed boost. Negative values attenuate toward the quiet floor.", // Silence Compress
        "Balances sustained left/right differences and adapts width. Higher values keep the bass more centred while bringing the stereo image toward a neutral spread.", // Spatial Balance
        "Adapts the tonal balance of the signal. Higher values correct more of the difference from the spectral target.", // Spectral Independence
        "Blends in the processed signal. At 100% you hear the fully processed output." // Dry Mix
    }};
    inline constexpr auto delta = "Auditions processing changes, including spectral and stereo changes. The direct Pregain change is excluded.";
    inline constexpr auto pregainDelta = "Pregain still sets the input level for processing. Delta excludes the direct gain change.";
    inline constexpr auto help = "Shows help for the control you hover, tap or select. Tap again to turn help off.";
    inline constexpr auto sidechain = "Uses the host sidechain to control gain on the main track. With no sidechain bus, the main input controls gain.";
    inline constexpr auto settings = "Opens the plug-in settings.";
    inline constexpr auto generator = "Adds derived bass and treble where Spectral Independence detects missing bandwidth. Switch it off to hear the adaptive EQ alone.";
    inline constexpr auto silence = "Enables the silence threshold and its separate compression setting.";
    inline constexpr auto silenceLink = "Links the quiet-region gain to Upward Compression. Unlink to set the quiet-region gain independently.";
    inline constexpr auto limiter = "Enables peak limiting on the processed signal.";
    inline constexpr auto pregainLearning = "Measures the main input and adjusts Pregain toward Target. Gain rises gradually. Switch it off to keep the learned Pregain.";
    inline constexpr auto limiterLink = "Links limiter speed to Speed. In split mode, tap to cycle through downward (red), upward (green) and independent.";
    inline constexpr auto splitSpeed = "Split Speed into separate downward and upward compression speeds. Tap again for shared speed. Spectral EQ uses the average of the two speeds while split.";
    inline constexpr auto cutSpeed = "Sets how quickly downward compression follows loud passages.";
    inline constexpr auto liftSpeed = "Sets how quickly upward compression follows quiet passages.";
    inline constexpr auto history = "Shows the processed programme. During Delta audition the grey trace is hidden and the gain highlights are solid. Red and green show compression, orange shows limiting and yellow shows the silence contribution.";
    inline constexpr auto imaging = "The grey line shows where the sound sits after Spatial processing. Left is at the bottom, right at the top. The line reaches farther from the right edge where the sound is stronger. Pink shows what changed. In Delta, the upper arrow shows the centre shift. The lower arrow shows width, with 100% meaning the original width.";
    inline constexpr auto spectrum = "The grey line compares the spectrum after Tonal and Bandwidth Extension to a typical music curve. Bass is at the bottom and treble at the top. Purple shows Tonal changes and blue shows Bandwidth Extension changes. In Delta, the colours show the combined change in dB. Boosts go right of centre and cuts go left.";
    inline constexpr auto scale = "Changes the size of the plug-in controls.";
    inline constexpr auto doneSettings = "Closes Settings and keeps your changes.";
    inline constexpr auto revertSettings = "Restores the values from when you opened Settings.";
    inline constexpr auto timings = "Copies audio and interface timing measurements to the clipboard.";
}
}
