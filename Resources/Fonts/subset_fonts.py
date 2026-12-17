"""Regenerate the embedded fonts from their originals and the UI catalog."""

import argparse
from io import BytesIO
from pathlib import Path
from string import ascii_letters, ascii_lowercase, digits

from fontTools import subset
from fontTools.ttLib import TTFont


FONTS = Path(__file__).resolve().parent
LANGUAGES = FONTS.parent / "Languages"


def localized_characters():
    characters = {"MPLUS1-Medium.ttf": set(), "NotoSansSC-Medium.ttf": set()}
    for catalog in LANGUAGES.glob("*.lang"):
        entries = {}
        for line in catalog.read_text(encoding="utf-8-sig").splitlines():
            if line.lstrip().startswith("#"):
                continue
            key, separator, value = line.partition("=")
            if separator and key.strip() and value.strip():
                entries[key.strip()] = value
        font = entries.get("font", "").strip()
        if font in characters:
            for key, value in entries.items():
                if key == "name" or "." in key:
                    characters[font].update(ord(char) for char in value if char != "\t")
    return characters


def subset_font(source, family, style, codepoints):
    with TTFont(source, recalcTimestamp=False) as font:
        missing = codepoints - font.getBestCmap().keys()
        if missing:
            missing_text = ", ".join(f"U+{codepoint:04X}" for codepoint in sorted(missing))
            raise ValueError(f"{source.name} is missing {missing_text}")

        # Use distinct names and retain the original copyright and licence metadata.
        names = font["name"]
        postscript_name = f"{family.replace(' ', '')}-{style}"
        new_names = {1: family, 2: style, 3: postscript_name, 4: f"{family} {style}", 6: postscript_name}
        for name_id in (*new_names, 16, 17, 18, 20, 21, 22, 25):
            names.removeNames(nameID=name_id)
        for name_id, value in new_names.items():
            names.setName(value, name_id, 3, 1, 0x409)
        names.setName("Subset for Loudness Control.", 10, 3, 1, 0x409)

        options = subset.Options(layout_features=["*"], name_IDs=["*"])
        subsetter = subset.Subsetter(options=options)
        subsetter.populate(unicodes=codepoints)
        subsetter.subset(font)
        output = BytesIO()
        font.save(output)

    with TTFont(output) as font:
        if font.getBestCmap().keys() != codepoints:
            raise ValueError(f"Unexpected character coverage in the subset of {source.name}")
    return output.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=FONTS / "Subsets")
    args = parser.parse_args()

    with TTFont(FONTS / "Baumans/Baumans-Regular.ttf") as baumans:
        latin_coverage = set(baumans.getBestCmap())
    # Keep both font resources valid even when a build omits either language.
    localized = {font: (codepoints - latin_coverage) or {ord(" ")}
                 for font, codepoints in localized_characters().items()}
    display_letters = set(map(ord, ascii_letters + " "))
    version_characters = set(map(ord, ascii_lowercase + digits + "."))
    # Match Baumans's Regular style for JUCE family fallback, retaining the Medium outlines.
    fonts = (
        ("M_PLUS_1/MPLUS1-Medium.ttf", "Loudness UI Japanese", "Regular", localized["MPLUS1-Medium.ttf"]),
        ("Noto_Sans_SC/NotoSansSC-Medium.ttf", "Loudness UI Chinese", "Regular", localized["NotoSansSC-Medium.ttf"]),
        ("Syncopate/Syncopate-Bold.ttf", "Loudness UI Heading", "Bold", display_letters),
        ("Syncopate/Syncopate-Regular.ttf", "Loudness UI Heading", "Regular", display_letters),
        ("Major_Mono_Display/MajorMonoDisplay-Regular.ttf", "Loudness UI Version", "Regular", version_characters),
    )
    outputs = [(FONTS / path, subset_font(FONTS / path, family, style, codepoints))
               for path, family, style, codepoints in fonts]
    args.output_dir.mkdir(parents=True, exist_ok=True)
    for source, data in outputs:
        (args.output_dir / source.name).write_bytes(data)
        print(f"{source.name}: {source.stat().st_size:,} -> {len(data):,} bytes")


if __name__ == "__main__":
    main()
