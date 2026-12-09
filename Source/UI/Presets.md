# Presets

The Presets title button opens a scrollable list. Click the disclosure arrows or folder names to expand Factory, User and nested folders. Click a preset to load it or enter a name next to **+** to save the current settings. The title-bar arrows cycle through factory presets first, then user presets in folder order, and wrap at both ends. Right-click a user preset row or its selected title button to overwrite, rename or delete it. Delete uses the operating system's trash operation.

User files are stored under the JUCE user application data directory at `LoudnessControl/Presets`. On Windows this is typically `%APPDATA%\LoudnessControl\Presets`. Files are XML with parameter IDs and values, using the same state migration path as host sessions. Missing parameters get their current defaults and IDs stay explicit for future migrations. Presets leave the DSP version selection and the shared GUI preferences alone. The `PresetBrowser::factory` list contains Default, Gentle levelling and Tonal balance.

