# Translating Loudness Control

Each `.lang` file is a UTF-8 text file for one language. [en.lang](en.lang) lists every text entry and includes notes about where many entries appear. You can edit the files in any plain-text editor.

## Edit or add a translation

1. To improve an existing translation, open its `.lang` file and edit the text to the right of the first `=`.
2. To add a language, create a file named for its language tag, such as `it.lang` for Italian or `pt-BR.lang` for Brazilian Portuguese. Start with `name=Italiano` or `name=Português (Brasil)`. This is the language's name as it appears in **Settings → Language**.
3. Copy the lines you want to translate from `en.lang`. Keep the keys on the left and change only the text on the right. Save the file as UTF-8 with one entry per line. You can omit any entry or leave its value empty to show English for that entry.
4. Submit the changed `.lang` file. The next plug-in build embeds it and adds it to the language menu automatically.

A partial `it.lang` looks like this.

```text
name=Italiano
ui.settings=Impostazioni
ui.language=Lingua
ui.newVersionFormat=Nuova versione: {version}
```

Keep placeholders such as `{version}`, `{control}` and `{email}` intact. You can move them within the sentence. Lines beginning with `#` are comments. Spaces after `=` are part of the displayed text. Some entries, such as the DSP version status suffixes, deliberately start with a space.

## Optional language settings

- `systemLocales` lists comma-separated system locale aliases, if needed. **Same as system** tries the full display locale and then progressively shorter tags. It uses English if nothing matches.
- `wrapByCharacter=true` lets help text wrap between characters for languages that do not use spaces between words.
- `font` is used by the existing Japanese and Simplified Chinese catalogs to select their bundled fallback font. Other languages can rely on system font fallback. Font subsets can be refreshed during build preparation, as described in the [project README](../../README.md#embedded-fonts).
