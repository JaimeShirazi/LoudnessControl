#include "UiText.h"
#include "ControlHelpText.h"
#include <string_view>

namespace loudness::ui
{
const LanguageOption languageOptions[] {
    { UiLanguage::english, "en", "English" },
    { UiLanguage::japanese, "ja", "日本語" },
    { UiLanguage::german, "de", "Deutsch" },
    { UiLanguage::simplifiedChinese, "zh-Hans", "简体中文" },
    { UiLanguage::french, "fr", "Français" },
    { UiLanguage::spanish, "es", "Español" }
};

namespace
{
UiLanguage systemLanguage()
{
    const auto tag = juce::SystemStats::getDisplayLanguage().replaceCharacter('_', '-').toLowerCase();
    const auto parts = juce::StringArray::fromTokens(tag, "-", "");
    if (parts.isEmpty()) return UiLanguage::english;
    if (parts[0] == "zh")
    {
        if (parts.contains("hans")) return UiLanguage::simplifiedChinese;
        if (parts.contains("hant") || parts.contains("tw") || parts.contains("hk") || parts.contains("mo"))
            return UiLanguage::english;
        return UiLanguage::simplifiedChinese;
    }
    for (const auto& option : languageOptions)
        if (parts[0] == option.code) return option.id;
    return UiLanguage::english;
}

struct Translation
{
    std::string_view source;
    const char *japanese, *german, *simplifiedChinese, *french, *spanish;
};

// The source key matches the control binding. Help rows use the same DialId as the editor.
constexpr Translation catalog[] {
    // Desired programme loudness, measured in LUFS.
    { text::target,
      "目標値", "Zielwert", "目标响度", "Cible", "Objetivo" },
    // Tracking rate for the leveller and adaptive spectral EQ.
    { text::speed,
      "追従速度", "Tempo", "响应速度", "Vitesse", "Velocidad" },
    // Amount of gain reduction on loud passages.
    { text::downward,
      "ダウンワード", "Abwärts", "向下", "Descendante", "Descendente" },
    // Amount of lift on quiet passages above the quiet-region threshold.
    { text::upward,
      "アップワード", "Aufwärts", "向上", "Ascendante", "Ascendente" },
    // Boundary for quiet-region processing.
    { text::threshold,
      "しきい値", "Schwelle", "阈值", "Seuil", "Umbral" },
    // Input trim ahead of the spectral and dynamics stages.
    { text::pregain,
      "入力ゲイン", "Eingangsgain", "输入增益", "Gain d’entrée", "Ganancia de entrada" },
    // The limiter's peak ceiling in dB.
    { text::limit,
      "上限", "Obergrenze", "峰值上限", "Plafond", "Techo" },
    // Group heading above both compression directions.
    { text::compress,
      "圧縮", "Kompression", "压缩", "Compression", "Compresión" },
    // Signed quiet-region control. The readout shows boost in LU or attenuation in percent.
    { text::quietGain,
      "ゲイン", "Gain", "增益", "Gain", "Ganancia" },
    // Strength of automatic stereo-image correction.
    { text::spatial,
      "ステレオ", "Stereobild", "声像", "Stéréo", "Estéreo" },
    // Strength of automatic tonal correction.
    { text::tonal,
      "音色", "Klang", "音色", "Timbre", "Timbre" },
    // Group heading over Target and Speed.
    { text::algorithm,
      "制御", "Regelung", "调节", "Régulation", "Regulación" },
    // Group heading over the stereo and tonal controls.
    { text::balance,
      "バランス", "Balance", "平衡", "Équilibre", "Equilibrio" },
    // Very quiet material can still contain audio.
    { text::silence,
      "微小音", "Leise Signale", "微弱信号", "Bas niveaux", "Niveles bajos" },
    // Group containing the input trim and output ceiling.
    { text::io,
      "入出力", "Ein-/Ausgang", "输入/输出", "E/S", "E/S" },
    // Accessible name of the cut half of the split speed dial.
    { text::downwardSpeed,
      "ダウンワード速度", "Abwärtstempo", "向下速度", "Vitesse descendante", "Velocidad descendente" },
    // Accessible name of the lift half of the split speed dial.
    { text::upwardSpeed,
      "アップワード速度", "Aufwärtstempo", "向上速度", "Vitesse ascendante", "Velocidad ascendente" },
    // Power button. A click selects dry or processed audio.
    { text::enableAudio,
      "Loudness Control を有効化", "Loudness Control aktivieren", "启用 Loudness Control", "Activer Loudness Control", "Activar Loudness Control" },
    // Auditions the final output minus the latency-aligned dry input.
    { text::delta,
      "差分試聴", "Differenz abhören", "监听差值", "Écoute delta", "Escucha delta" },
    // Indicator and shortcut back to the newest DSP.
    { text::legacyMode,
      "旧DSP", "Alter DSP", "旧版 DSP", "Ancien DSP", "DSP anterior" },
    // Arms the editor's pointer, touch and keyboard help.
    { text::showTooltips,
      "操作ヘルプ", "Bedienhilfe", "控件帮助", "Aide contextuelle", "Ayuda contextual" },
    // Opens the in-editor preferences panel.
    { text::settings,
      "設定", "Einstellungen", "设置", "Réglages", "Ajustes" },
   #if JUCE_WINDOWS || JUCE_MAC
    // Badge appears for a newer release containing this wrapper format.
    { text::updateAvailable,
      "更新あり", "Update verfügbar", "有可用更新", "Mise à jour disponible", "Actualización disponible" },
    // Opens that release on GitHub for manual installation.
    { text::update,
      "配布ページを開く", "Release öffnen", "打开发布页", "Voir la version", "Ver versión" },
    { text::clickToUpdate,
      "クリックして更新", "Zum Aktualisieren klicken", "点击更新", "Cliquez pour mettre à jour", "Haz clic para actualizar" },
    { text::newVersionFormat,
      "新しいバージョン：{version}", "Neue Version: {version}", "新版本：{version}",
      "Nouvelle version : {version}", "Nueva versión: {version}" },
    // Requests consent for recurring desktop update checks.
    { text::promptForUpdates,
      "GitHub で更新を自動確認しますか？ 後で設定から変更できます。",
      "Automatisch auf GitHub nach Updates suchen? Das lässt sich später in den Einstellungen ändern.",
      "自动在 GitHub 上检查更新？稍后可在设置中更改。",
      "Rechercher automatiquement les mises à jour sur GitHub ? Vous pourrez modifier ce choix plus tard dans les paramètres.",
      "¿Buscar actualizaciones en GitHub automáticamente? Puedes cambiar esta opción más tarde en la configuración." },
    // Saves consent and starts a check.
    { text::enableUpdates,
      "はい", "Ja", "是", "Oui", "Sí" },
    // Leaves checks manual until automatic checks are enabled in Settings.
    { text::skipUpdates,
      "いいえ", "Nein", "否", "Non", "No" },
    // Checkbox controlling recurring GitHub checks.
    { text::automaticUpdates,
      "GitHub で更新を自動確認", "GitHub automatisch prüfen", "自动检查 GitHub 更新", "Recherche auto sur GitHub", "Búsqueda auto en GitHub" },
    // Starts a single update check.
    { text::checkNow,
      "今すぐ確認", "Jetzt prüfen", "立即检查", "Vérifier", "Buscar ahora" },
    // Status while the GitHub request is in flight.
    { text::checkingUpdates,
      "GitHub を確認中…", "GitHub wird geprüft …", "正在检查 GitHub…", "Recherche sur GitHub…", "Buscando en GitHub…" },
    // The check completed without a newer installer for this format.
    { text::noUpdate,
      "この形式の新しいインストーラーはありません。", "Kein neuerer Installer für dieses Format.", "此格式没有更新的安装包。", "Aucun installeur plus récent pour ce format.", "No hay un instalador más reciente para este formato." },
    // The check failed. Its cause is unspecified.
    { text::checkFailed,
      "GitHub で更新を確認できませんでした。", "Update-Prüfung auf GitHub fehlgeschlagen.", "未能在 GitHub 上检查更新。", "Échec de la recherche sur GitHub.", "No se pudo consultar GitHub." },
    // The service needs time before another check.
    { text::retryUpdate,
      "後でもう一度お試しください。", "Später erneut versuchen.", "请稍后重试。", "Réessayez plus tard.", "Inténtalo más tarde." },
   #endif
    // Default caption when no preset has been selected.
    { text::presets,
      "プリセット", "Presets", "预设", "Préréglages", "Preajustes" },
    // Loads the preceding preset in the browser's cycle.
    { text::previousPreset,
      "前のプリセットを読み込む", "Vorheriges Preset laden", "载入上一个预设", "Charger le préréglage précédent", "Cargar el preajuste anterior" },
    // Loads the following preset in the browser's cycle.
    { text::nextPreset,
      "次のプリセットを読み込む", "Nächstes Preset laden", "载入下一个预设", "Charger le préréglage suivant", "Cargar el siguiente preajuste" },
    // Expandable category of built-in presets.
    { text::factoryPresets,
      "ファクトリー", "Werkspresets", "出厂预设", "D’usine", "De fábrica" },
    // Expandable category of presets stored under the user's presets folder.
    { text::userPresets,
      "ユーザー", "Eigene Presets", "用户预设", "Personnels", "De usuario" },
    // Label and accessible title for the name entry.
    { text::presetName,
      "プリセット名", "Presetname", "预设名称", "Nom du préréglage", "Nombre del preajuste" },
    { text::createPreset,
      "新しいプリセットを作成", "Neues Preset erstellen", "创建新预设", "Créer un nouveau préréglage", "Crear un nuevo preajuste" },
    { text::cancelPresetName,
      "キャンセル", "Abbrechen", "取消", "Annuler", "Cancelar" },
    // Gentle finishing for a modern, polished mix.
    { text::presetGentlePolish,
      "やさしい仕上げ", "Sanfter Feinschliff", "轻柔润色", "Finition douce", "Pulido suave" },
    // Matches loudness across clips recorded at different levels.
    { text::presetUnifyClips,
      "クリップ間の音量統一", "Clip-Lautstärken angleichen", "统一片段响度",
      "Harmoniser les niveaux des clips", "Igualar el nivel de los clips" },
    // Extreme compression for very little variation in loudness.
    { text::presetFullySmashed,
      "徹底圧縮", "Maximal verdichtet", "极限压缩", "Compression maximale", "Compresión extrema" },
    // Controls loud peaks in otherwise even material.
    { text::presetSafeguard,
      "大音量ガード", "Pegelspitzenschutz", "过响防护", "Protection contre les crêtes", "Protección contra picos" },
    // Balances spatial and tonal characteristics without dynamics processing.
    { text::presetBalancer,
      "音場・音色バランス", "Raum- und Klangbalance", "空间与音色平衡", "Équilibre spatial et tonal", "Equilibrio espacial y tonal" },
    // Starting point for raw voice-over recordings.
    { text::presetBasicVoice,
      "ナレーション基本処理", "Basis für Sprachaufnahmen", "旁白基础处理",
      "Réglage de base pour voix off", "Ajuste básico de voz en off" },
    // Replaces the chosen user preset with the current settings.
    { text::overwritePreset,
      "現在の設定で上書き", "Mit aktuellen Werten überschreiben", "用当前设置覆盖", "Écraser avec les réglages actuels", "Sobrescribir con los ajustes actuales" },
    // Enters filename editing for the selected preset.
    { text::renamePreset,
      "名前を変更", "Umbenennen", "重命名", "Renommer", "Renombrar" },
    // Confirms the edited name. Also acknowledges a preset error.
    { text::confirmRename,
      "決定", "OK", "确定", "OK", "Aceptar" },
    // Moves the chosen file to the system trash.
   #if JUCE_WINDOWS
    { text::deletePreset,
      "ごみ箱に移動", "In den Papierkorb verschieben", "移到回收站",
      "Déplacer vers la Corbeille", "Mover a la papelera de reciclaje" },
   #elif JUCE_MAC
    { text::deletePreset,
      "ゴミ箱に入れる", "In den Papierkorb legen", "移到废纸篓",
      "Placer dans la corbeille", "Trasladar a la papelera" },
   #else
    { text::deletePreset,
      "削除", "Löschen", "删除", "Supprimer", "Eliminar" },
   #endif
    // Opening or applying the selected preset failed.
    { text::presetLoadError,
      "プリセットを開けませんでした。", "Preset konnte nicht geöffnet werden.", "无法打开预设。", "Impossible d’ouvrir le préréglage.", "No se pudo abrir el preajuste." },
    // Writing or renaming the preset failed.
    { text::presetSaveError,
      "プリセットを保存できませんでした。", "Preset konnte nicht gespeichert werden.", "无法保存预设。", "Impossible d’enregistrer le préréglage.", "No se pudo guardar el preajuste." },
    // The move to the system trash failed.
    { text::presetTrashError,
      "プリセットをゴミ箱に移せませんでした。",
      "Preset konnte nicht in den Papierkorb verschoben werden.",
      "无法将预设移到回收站。",
      "Impossible de placer le préréglage dans la corbeille.",
      "No se pudo mover el preajuste a la papelera." },
    // A file with the proposed name already exists.
    { text::presetNameExists,
      "同名のプリセットがあります。", "Ein Preset mit diesem Namen existiert bereits.", "已有同名预设。", "Ce nom de préréglage existe déjà.", "Ya hay un preajuste con ese nombre." },
    { text::presetNameRequired,
      "プリセット名を入力してください。", "Gib einen Presetnamen ein.", "请输入预设名称。",
      "Saisissez un nom de préréglage.", "Introduce un nombre para el preajuste." },
    // Heading for the optional standalone microphone bar.
    { text::virtualMic,
      "仮想マイク", "Virtuelles Mikrofon", "虚拟麦克风", "Micro virtuel", "Micro virtual" },
    // Help for the virtual microphone's power button.
    { text::virtualMicPreview,
      "スタンドアロンの仮想マイクを有効にします。",
      "Aktiviert das virtuelle Mikrofon der Standalone-App.",
      "启用独立应用的虚拟麦克风。",
      "Active le micro virtuel de l’application autonome.",
      "Activa el micro virtual de la aplicación independiente." },
    // Estimated latency through the virtual microphone path.
    { text::virtualMicLatencyHelp,
      "マイク入力から仮想マイク出力までの推定遅延です。",
      "Geschätzte Latenz vom Mikrofoneingang bis zum virtuellen Mikrofonausgang.",
      "从麦克风输入到虚拟麦克风输出的估算延迟。",
      "Latence estimée entre l’entrée micro et la sortie du micro virtuel.",
      "Latencia estimada entre la entrada de micro y la salida del micro virtual." },
    // Toggles local monitoring of the processed microphone.
    { text::preview,
      "モニター", "Abhören", "监听", "Écoute", "Escucha" },
    // Routes monitoring to the current output. Headphones avoid acoustic feedback.
    { text::previewHelp,
      "処理後のマイク音を現在の出力でモニターします。ハウリング防止にはヘッドホンを使ってください。",
      "Gibt das bearbeitete Mikrofonsignal am gewählten Ausgang wieder. Kopfhörer verhindern Rückkopplungen.",
      "通过当前输出设备监听处理后的麦克风信号。请使用耳机以免啸叫。",
      "Écoute le signal micro traité sur la sortie actuelle. Utilisez un casque pour éviter le larsen.",
      "Permite escuchar el micro procesado por la salida actual. Usa auriculares para evitar acoples." },
    // Chooses the microphone input device.
    { text::inputDevice,
      "入力デバイス", "Eingabegerät", "输入设备", "Périphérique d’entrée", "Dispositivo de entrada" },
    // Empty device list.
    { text::noInputDevices,
      "入力デバイスがありません", "Keine Eingabegeräte gefunden", "未找到输入设备", "Aucune entrée détectée", "No se encontraron entradas" },
    // Approximate elapsed time. The caller substitutes milliseconds.
    { text::latencyFormat,
      "約 {ms} ms", "≈ {ms} ms", "约 {ms} ms", "≈ {ms} ms", "≈ {ms} ms" },
    // Generates bass and treble from the source when those bands are deficient.
    { text::generateBandwidth,
      "不足帯域を生成", "Fehlende Frequenzen ergänzen", "补全缺失频段", "Recréer les fréquences manquantes", "Generar frecuencias ausentes" },
    // Enables processing below the quiet-region threshold.
    { text::enableSilence,
      "微小音処理を有効化", "Verarbeitung leiser Signale aktivieren", "启用微弱信号处理", "Activer le traitement des bas niveaux", "Activar el tratamiento de niveles bajos" },
    // Makes quiet-region gain follow the upward compression amount.
    { text::linkSilence,
      "微小音ゲインをアップワード圧縮に連動",
      "Gain leiser Signale an Aufwärtskompression koppeln",
      "将微弱信号增益与向上压缩联动",
      "Lier le gain des bas niveaux à la compression ascendante",
      "Vincular la ganancia de niveles bajos a la compresión ascendente" },
    // Enables peak limiting on the wet path.
    { text::enableLimiter,
      "リミッターを有効化", "Limiter aktivieren", "启用限幅器", "Activer le limiteur", "Activar el limitador" },
    // DSP menu suffix when the newest version was also the previous selection.
    { text::latestPrevious,
      "（最新・前回使用）", " (neueste, zuletzt verwendet)", "（最新，上次使用）", " (dernière, utilisée précédemment)", " (última, usada anteriormente)" },
    // DSP menu suffix for the newest bundled version.
    { text::latest,
      "（最新）", " (neueste)", "（最新）", " (dernière)", " (última)" },
    // DSP menu suffix for the immediately preceding selection in this instance.
    { text::previous,
      "（前回使用）", " (zuletzt verwendet)", "（上次使用）", " (utilisée précédemment)", " (usada anteriormente)" },
    // Accessible name for the interface-size slider.
    { text::uiScale,
      "表示倍率", "Oberflächengröße", "界面缩放", "Zoom de l’interface", "Zoom de interfaz" },
    // Legend enclosing display preferences.
    { text::gui,
      "画面表示", "Oberfläche", "界面", "Interface", "Interfaz" },
    // Duration of the loudness-history window in seconds.
    { text::history,
      "履歴", "Verlauf", "历史", "Historique", "Historial" },
    // Visible label for interface magnification.
    { text::scale,
      "倍率", "Zoom", "缩放", "Zoom", "Zoom" },
    // Checkbox for the reduced-effects display mode.
    { text::simple,
      "簡易", "Einfach", "简洁", "Simple", "Simple" },
    // Selects the audio algorithm revision.
    { text::dspVersion,
      "DSP バージョン", "DSP-Version", "DSP 版本", "Version DSP", "Versión DSP" },
    // Scope of the DSP version setting.
    { text::thisInstance,
      "このインスタンス", "Diese Instanz", "当前实例", "Cette instance", "Esta instancia" },
    // Scope of this user's shared display preferences.
    { text::allInstances,
      "このユーザーの全インスタンス", "Alle Instanzen dieses Benutzers", "此用户的所有实例", "Toutes les instances de cet utilisateur", "Todas las instancias de este usuario" },
    // Accessible name for the reduced-effects checkbox.
    { text::simpleGui,
      "簡易表示", "Einfache Oberfläche", "简洁界面", "Interface simplifiée", "Interfaz simple" },
    // Tells users where to report issues. Keep {email} as a placeholder.
    { text::reportIssues,
      "問題が発生した場合は、GitHub で報告するか、{email} にメールでご連絡ください。",
      "Wenn Probleme auftreten, melde sie auf GitHub oder sende eine E-Mail an {email}.",
      "如果遇到问题，请在 GitHub 上报告，或发送电子邮件至 {email}。",
      "Si vous rencontrez un problème, signalez-le sur GitHub ou envoyez un e-mail à {email}.",
      "Si tienes algún problema, repórtalo en GitHub o envía un correo a {email}." },
    // Closes Settings and retains edits.
    { text::done,
      "完了", "Fertig", "完成", "Terminé", "Listo" },
    // Restores the opening display settings and DSP version.
    { text::revert,
      "元に戻す", "Zurücksetzen", "撤销更改", "Annuler", "Revertir" },
    // Copies profiling measurements to the clipboard.
    { text::copyTimings,
      "処理時間をコピー", "Messzeiten kopieren", "复制耗时数据", "Copier les mesures", "Copiar tiempos" },
    // The timeline is waiting for live input or playback.
    { text::waitingInputOrPlayback,
      "入力または再生を待機中", "Warte auf Eingangssignal oder Wiedergabe", "等待输入或播放", "En attente d’un signal d’entrée ou de la lecture", "Esperando entrada o reproducción" },
    { text::learnPregain,
      "入力ラウドネスを測定", "Eingangslautheit lernen", "自动调整输入响度", "Apprendre le niveau d’entrée", "Aprender la sonoridad de entrada" },
    { text::presetLearningTipTitle,
      "ラーニング", "Lernfunktion", "响度自动调整", "Apprentissage", "Función de aprendizaje" },
    { text::presetLearningTipBody,
      "このプリセットに合わせるには、ラーニング中に使いたい音を再生します。",
      "Spiele während des Lernens das gewünschte Audiomaterial ab, um dieses Preset darauf abzustimmen.",
      "使用此预设时，播放待处理的音频，插件会自动调整输入响度。",
      "Pendant l’apprentissage, lancez l’audio de votre choix pour adapter ce préréglage.",
      "Reproduce el audio que quieras procesar durante el aprendizaje para calibrar este ajuste preestablecido." },
    { text::learningPregain,
      "ラーニング中…", "Lerne...", "正在调整…", "Apprentissage...", "Aprendiendo..." },
    { text::stopLearning,
      "もう一度タップすると終了。", "Zum Beenden erneut drücken.", "再次轻点关闭。", "Appuyez à nouveau pour arrêter.", "Pulsa de nuevo para terminar." },
    { text::learningVolumeWarning,
      "音量が大きく上がることがあります", "Die Lautstärke kann stark ansteigen", "音量可能大幅升高", "Le volume peut fortement augmenter", "El volumen puede subir mucho" },
    { text::silenceFound,
      "微小音を確認", "Stille erkannt", "找到微弱信号段", "Silence détecté", "Silencio detectado" },
    { text::silenceSuggestion,
      "おすすめのしきい値は {threshold} LUFS です。", "{threshold} LUFS als Schwelle empfohlen.", "阈值可设为 {threshold} LUFS。", "Seuil suggéré de {threshold} LUFS.", "Umbral sugerido de {threshold} LUFS." },
    { text::acceptSilence,
      "適用", "Übernehmen", "应用", "Accepter", "Aceptar" },
    { text::dismissSilence,
      "閉じる", "Verwerfen", "关闭", "Ignorer", "Descartar" },
    // Right audio channel, labelled at the top of the imaging display.
    { text::right,
      "右", "Rechts", "右", "Droite", "Derecha" },
    // Left audio channel, labelled at the bottom of the imaging display.
    { text::left,
      "左", "Links", "左", "Gauche", "Izquierda" },
    // Selects the interface language.
    { text::language,
      "言語", "Sprache", "语言", "Langue", "Idioma" },
    // Uses the system's preferred display language where supported.
    { text::sameAsSystem,
      "システム設定に従う", "Systemsprache", "跟随系统", "Langue du système", "Idioma del sistema" },
    // Text representation of the speed lane's inherited value.
    { text::shared,
      "共通", "Gemeinsam", "共用", "Commune", "Compartida" },
    // Host main input bus.
    { text::input,
      "入力", "Eingang", "输入", "Entrée", "Entrada" },
    // External detector input bus and its enable button.
    { text::sidechain,
      "サイドチェイン", "Sidechain", "侧链", "Side-chain", "Cadena lateral" },
    // Host main output bus.
    { text::output,
      "出力", "Ausgang", "输出", "Sortie", "Salida" },
    // Accessible action for splitting the two speed directions.
    { text::splitControl,
      "{control}を個別に設定", "{control} aufteilen", "分别设置{control}", "Dissocier : {control}", "Separar: {control}" },
    // Accessible name of the dial's numeric editor.
    { text::controlValue,
      "{control}の値", "Wert: {control}", "{control}值", "Valeur : {control}", "Valor: {control}" },
    // Turning the processing mix off restores the original audio.
    { text::powerHelp,
      "処理のオン／オフを切り替えます。オフで原音を聴けます。",
      "Schaltet die Bearbeitung ein. Ausgeschaltet ist das Originalsignal zu hören.",
      "开启处理。关闭可监听原始信号。",
      "Active le traitement. Désactivez-le pour écouter le signal d’origine.",
      "Activa el procesamiento. Desactívalo para escuchar la señal original." },
    // Explains the older engine and the effect of switching to the latest one.
    { text::legacyHelp,
      "このインスタンスは旧バージョンの Loudness Control で追加されました。ここを押すと新しい音声処理エンジンに切り替わり、音が変わる場合があります。",
      "Diese Instanz wurde mit einer älteren Version von Loudness Control hinzugefügt. Ein Klick wechselt zur neueren Klangverarbeitung, die anders klingen kann.",
      "此实例是用旧版 Loudness Control 添加的。点击即可切换到较新的音频引擎，声音可能会有所不同。",
      "Cette instance a été ajoutée avec une ancienne version de Loudness Control. Cliquez pour passer à un moteur audio plus récent, dont le rendu sonore peut être différent.",
      "Esta instancia se añadió con una versión anterior de Loudness Control. Pulsa para cambiar a un motor de audio más reciente, que puede sonar diferente." },

    // Target in LUFS.
    { helpText::dials[static_cast<size_t>(parameters::DialId::target)],
      "コンプレッサーが目指すラウドネスを LUFS で設定します。",
      "Legt die Ziellautheit des Kompressors in LUFS fest.",
      "设置压缩器的目标响度，单位为 LUFS。",
      "Règle la sonie visée par le compresseur, en LUFS.",
      "Ajusta la sonoridad objetivo del compresor en LUFS." },
    // Leveller and EQ tracking speed.
    { helpText::dials[static_cast<size_t>(parameters::DialId::speed)],
      "レベラーとスペクトル EQ が信号の変化に追従する速さを調整します。",
      "Bestimmt, wie schnell Pegelregelung und spektraler EQ auf Signaländerungen reagieren.",
      "调节电平校正和频谱均衡跟随信号变化的速度。",
      "Règle la vitesse de réaction du niveleur et de l’égaliseur spectral aux variations du signal.",
      "Ajusta la rapidez con que el nivelador y el ecualizador espectral siguen los cambios de la señal." },
    // Downward gain reduction strength.
    { helpText::dials[static_cast<size_t>(parameters::DialId::downward)],
      "大きな音を目標値に近づけます。値を上げるほどゲインを下げます。",
      "Senkt laute Passagen in Richtung Zielwert ab. Höhere Werte senken den Pegel stärker.",
      "将响亮段落压低至接近目标响度。数值越大，衰减越多。",
      "Atténue les passages forts pour les rapprocher de la cible. Une valeur élevée accentue la réduction.",
      "Atenúa los pasajes fuertes para acercarlos al objetivo. Un valor mayor reduce más la ganancia." },
    // Upward lift above the quiet threshold.
    { helpText::dials[static_cast<size_t>(parameters::DialId::upward)],
      "微小音のしきい値を上回る小さな音を、目標値に向けて持ち上げます。",
      "Hebt leise Passagen oberhalb der Schwelle für leise Signale in Richtung Zielwert an.",
      "提升微弱信号阈值以上的较轻段落，使其接近目标响度。",
      "Relève vers la cible les passages faibles situés au-dessus du seuil des bas niveaux.",
      "Eleva hacia el objetivo los pasajes suaves que superan el umbral de niveles bajos." },
    // Quiet-region onset.
    { helpText::dials[static_cast<size_t>(parameters::DialId::silence)],
      "微小音用のゲインを適用し始めるレベルを設定します。",
      "Legt fest, ab welchem Pegel die Gain-Regelung für leise Signale einsetzt.",
      "设置信号低至何种电平时开始采用微弱信号增益。",
      "Fixe le niveau en dessous duquel le gain des bas niveaux entre en jeu.",
      "Fija el nivel por debajo del cual empieza a aplicarse la ganancia de niveles bajos." },
    // Pre-processing input trim.
    { helpText::dials[static_cast<size_t>(parameters::DialId::pregain)],
      "スペクトル処理と圧縮に入る前の入力ゲインを調整します。",
      "Regelt die Eingangsverstärkung vor spektraler Bearbeitung und Kompression.",
      "调节频谱处理和压缩之前的输入增益。",
      "Règle le gain d’entrée avant le traitement spectral et la compression.",
      "Ajusta la ganancia de entrada antes del procesamiento espectral y la compresión." },
    { helpText::pregainDelta,
      "入力ゲインは処理に使用します。差分試聴では入力ゲインだけの変化は含みません。",
      "Die Eingangsverstärkung bestimmt weiterhin den Pegel für die Bearbeitung. Die direkte Pegeländerung ist in der Differenz nicht zu hören.",
      "处理使用输入增益。差值监听不含单独的输入增益变化。",
      "Le gain d’entrée règle toujours le niveau avant traitement. L’écoute delta exclut le changement de niveau dû au gain d’entrée seul.",
      "La ganancia de entrada sigue ajustando el nivel antes del procesamiento. La escucha delta excluye el cambio de nivel debido solo a esa ganancia." },
    // Wet-path peak ceiling before dry mixing.
    { helpText::dials[static_cast<size_t>(parameters::DialId::limiterTarget)],
      "原音とミックスする前の処理音に、ピークの上限を設定します。",
      "Begrenzt die Spitzen des bearbeiteten Signals vor dem Zumischen des Originals.",
      "设置处理信号的峰值上限，之后才混入原始信号。",
      "Fixe le plafond des crêtes du signal traité avant son mélange avec le signal d’origine.",
      "Fija el techo de picos de la señal procesada antes de mezclarla con la original." },
    // Legacy parameter without an editable limiter-speed dial.
    { helpText::dials[static_cast<size_t>(parameters::DialId::limiterSpeed)],
      "リミッターの追従速度です。", "Reaktionsgeschwindigkeit des Limiters.", "限幅器的响应速度。", "Vitesse de réaction du limiteur.", "Velocidad de respuesta del limitador." },
    // Fixed positive boost or attenuation toward the quiet floor.
    { helpText::dials[static_cast<size_t>(parameters::DialId::silenceCompress)],
      "微小音のゲインを調整します。正の値で一定量持ち上げ、負の値で下限レベルに向けて減衰させます。",
      "Regelt den Gain leiser Signale. Positive Werte heben um einen festen Betrag an, negative senken in Richtung Pegeluntergrenze ab.",
      "调节微弱信号的增益。正值施加固定提升量，负值将信号衰减至更接近电平下限。",
      "Règle le gain des bas niveaux. Une valeur positive applique un gain fixe. Une valeur négative atténue le signal vers le niveau plancher.",
      "Ajusta la ganancia de los niveles bajos. Los valores positivos aplican un realce fijo. Los negativos atenúan hacia el nivel mínimo." },
    // Long-term channel balance, stereo width and bass centring.
    { helpText::dials[static_cast<size_t>(parameters::DialId::stereoIndependence)],
      "左右の持続的なレベル差とステレオ幅を補正します。値を上げるほど低域が中央に寄り、全体の広がりが整います。",
      "Gleicht anhaltende Pegelunterschiede zwischen links und rechts aus und regelt die Stereobreite. Höhere Werte zentrieren den Bass stärker und gleichen die Breite an.",
      "校正左右声道持续存在的电平差，并调节立体声宽度。数值越大，低频越居中，整体宽度越接近目标。",
      "Compense les écarts de niveau durables entre gauche et droite et ajuste la largeur stéréo. Une valeur élevée recentre davantage le grave et équilibre la largeur.",
      "Compensa diferencias de nivel persistentes entre izquierda y derecha y ajusta la anchura estéreo. Un valor mayor centra más los graves y equilibra la anchura." },
    // Correction toward the target spectrum.
    { helpText::dials[static_cast<size_t>(parameters::DialId::spectralIndependence)],
      "音色のバランスを自動補正します。値を上げるほど目標のスペクトルに近づきます。",
      "Passt die Klangbalance an. Höhere Werte gleichen Abweichungen vom Zielspektrum stärker aus.",
      "自动调节音色平衡。数值越大，对目标频谱偏差的校正越强。",
      "Ajuste l’équilibre tonal. Une valeur élevée corrige davantage les écarts par rapport au spectre cible.",
      "Ajusta el equilibrio tonal. Un valor mayor corrige más la desviación respecto al espectro objetivo." },
    // Wet signal proportion, with fully processed output at 100%.
    { helpText::dials[static_cast<size_t>(parameters::DialId::wetMix)],
      "処理音の割合を調整します。100% で処理音のみになります。",
      "Regelt den Anteil des bearbeiteten Signals. Bei 100 % ist nur dieses Signal zu hören.",
      "调节处理信号的混合比例。100% 时只听到处理信号。",
      "Règle la proportion de signal traité. À 100 %, seul le signal traité est audible.",
      "Ajusta la proporción de señal procesada. Al 100 % solo se oye la señal procesada." },

    // Includes the residual from the final mix, EQ and stereo stages.
    { helpText::delta,
      "音色やステレオ像を含む処理の差分を試聴します。入力ゲインだけの変化は含みません。",
      "Macht Änderungen durch die Bearbeitung hörbar, auch an Klang und Stereobild. Die direkte Änderung durch die Eingangsverstärkung bleibt außen vor.",
      "监听处理前后的变化，包括频谱和声像变化。差值不含单独的输入增益变化。",
      "Fait entendre les changements dus au traitement, y compris le timbre et l’image stéréo. Le changement de niveau dû au gain d’entrée seul est exclu.",
      "Permite escuchar los cambios del procesamiento, incluidos los de timbre e imagen estéreo. Excluye el cambio de nivel debido solo a la ganancia de entrada." },
    // Explains all three ways to select a control for contextual help.
    { helpText::help,
      "ポインターを合わせた操作部や、タップ・選択した操作部の説明を表示します。もう一度タップすると終了します。",
      "Zeigt Hilfe beim Zeigen, Antippen oder Auswählen eines Bedienelements. Erneutes Antippen schaltet die Hilfe aus.",
      "显示指针悬停、轻点或选中控件的说明。再次轻点可关闭帮助。",
      "Affiche l’aide de la commande survolée, touchée ou sélectionnée. Touchez à nouveau ce bouton pour quitter l’aide.",
      "Muestra la ayuda del control al pasar el puntero, tocarlo o seleccionarlo. Toca de nuevo este botón para cerrar la ayuda." },
    // The host's sidechain supplies the detector. Without that bus the main input drives it.
    { helpText::sidechain,
      "ホストのサイドチェイン入力でメイントラックのゲインを制御します。サイドチェインバスがない場合はメイン入力を使います。",
      "Steuert den Gain der Hauptspur über die Sidechain des Hosts. Ohne Sidechain-Bus dient der Haupteingang als Steuersignal.",
      "用宿主的侧链输入控制主轨增益。没有侧链总线时由主输入控制。",
      "Pilote le gain de la piste principale avec la side-chain de l’hôte. Sans bus de side-chain, l’entrée principale pilote le gain.",
      "Controla la ganancia de la pista principal con la cadena lateral del anfitrión. Si no hay bus de cadena lateral, se usa la entrada principal." },
    // Gear button opens the overlay.
    { helpText::settings,
      "プラグインの設定を開きます。", "Öffnet die Plug-in-Einstellungen.", "打开插件设置。", "Ouvre les réglages du plug-in.", "Abre los ajustes del plugin." },
    // Disabling synthesis retains the adaptive EQ.
    { helpText::generator,
      "不足している低域・高域を入力音から生成します。オフにすると帯域を生成せずに自動 EQ の効果を聴けます。",
      "Ergänzt erkannte Lücken in Bässen und Höhen aus dem Eingangssignal. Ausschalten, um den adaptiven EQ ohne Ergänzung zu hören.",
      "从输入信号中衍生并补入缺失的低频和高频。关闭即可听到不含频段补全的自适应均衡效果。",
      "Recrée à partir de l’entrée les graves et aigus manquants. Désactivez cette fonction pour écouter l’égalisation adaptative sans cet ajout.",
      "Genera a partir de la entrada los graves y agudos que faltan. Desactívalo para escuchar la ecualización adaptativa sin ese añadido." },
    // Enables the quiet threshold and its gain stage together.
    { helpText::silence,
      "微小音のしきい値と専用ゲインを有効にします。",
      "Aktiviert die Schwelle und die eigene Gain-Regelung für leise Signale.",
      "启用微弱信号阈值及其独立的增益设置。",
      "Active le seuil et le gain propre aux bas niveaux.",
      "Activa el umbral y el ajuste de ganancia de niveles bajos." },
    // Unlinking permits a separate signed quiet-region setting.
    { helpText::silenceLink,
      "微小音ゲインをアップワード圧縮量に連動させます。解除すると個別に調整できます。",
      "Koppelt den Gain leiser Signale an die Aufwärtskompression. Zum getrennten Einstellen die Kopplung lösen.",
      "将微弱信号增益与向上压缩量联动。取消联动即可单独调节。",
      "Lie le gain des bas niveaux à la compression ascendante. Dissociez-les pour régler ce gain séparément.",
      "Vincula la ganancia de niveles bajos a la compresión ascendente. Desvincúlalas para ajustar la ganancia por separado." },
    // Controls wet-path peak limiting.
    { helpText::limiter,
      "処理音のピークを制限します。", "Begrenzt Pegelspitzen im bearbeiteten Signal.", "限制处理信号的峰值。", "Limite les crêtes du signal traité.", "Limita los picos de la señal procesada." },
    { helpText::pregainLearning,
      "メイン入力のラウドネスを測定し、目標に向けて入力ゲインを調整します。ゲインが上がる速さを制限します。オフにすると調整した値を保持します。",
      "Misst den Haupteingang und passt die Eingangsverstärkung an die Ziellautheit an. Die Verstärkung steigt allmählich. Beim Ausschalten bleibt der ermittelte Wert erhalten.",
      "自动调节输入增益，使主输入的响度接近目标。限制增益提升的速度。关闭后保留调节后的增益。",
      "Mesure l’entrée principale et ajuste le gain d’entrée pour se rapprocher de la cible. Le gain augmente progressivement. Désactivez la fonction pour conserver la valeur obtenue.",
      "Mide la entrada principal y ajusta la ganancia de entrada para acercarse al objetivo. La ganancia aumenta de forma gradual. Desactiva la función para conservar el valor obtenido." },
    // Legacy link description. The current editor has no limiter-speed link button.
    { helpText::limiterLink,
      "リミッターの速度と圧縮速度の連動を設定します。",
      "Kopplung von Limiter- und Kompressionstempo.",
      "设置限幅器与压缩速度的联动。",
      "Liaison entre la vitesse du limiteur et celle de la compression.",
      "Vínculo entre la velocidad del limitador y la de compresión." },
    // Both directions have independent speeds while the EQ uses their arithmetic mean.
    { helpText::splitSpeed,
      "ダウンワードとアップワードの速度を個別に設定します。このときスペクトル EQ は両者の平均速度を使います。再度タップすると共通速度に戻ります。",
      "Trennt das Tempo für Abwärts- und Aufwärtskompression. Der spektrale EQ nutzt dann den Mittelwert. Erneut antippen für gemeinsames Tempo.",
      "分别设置向下和向上压缩的速度。此时频谱均衡使用两者的平均速度。再次轻点可恢复共用速度。",
      "Dissocie les vitesses de compression descendante et ascendante. L’égaliseur spectral utilise alors leur moyenne. Touchez à nouveau pour les réunir.",
      "Separa las velocidades de compresión descendente y ascendente. El ecualizador espectral usa su media. Toca de nuevo para volver a una velocidad común." },
    // Response to loud passages in split mode.
    { helpText::cutSpeed,
      "大きな音にダウンワード圧縮が追従する速さを調整します。",
      "Bestimmt, wie schnell die Abwärtskompression auf laute Passagen reagiert.",
      "调节向下压缩对响亮段落的响应速度。",
      "Règle la vitesse de réaction de la compression descendante aux passages forts.",
      "Ajusta la rapidez con que la compresión descendente responde a los pasajes fuertes." },
    // Response to quiet passages in split mode.
    { helpText::liftSpeed,
      "小さな音にアップワード圧縮が追従する速さを調整します。",
      "Bestimmt, wie schnell die Aufwärtskompression auf leise Passagen reagiert.",
      "调节向上压缩对较轻段落的响应速度。",
      "Règle la vitesse de réaction de la compression ascendante aux passages faibles.",
      "Ajusta la rapidez con que la compresión ascendente responde a los pasajes suaves." },
    // Programme loudness and gain traces, including their colours and delta shading.
    { helpText::history,
      "処理後のラウドネス履歴です。赤は圧縮による減衰、緑は持ち上げ、橙はリミッター、黄は微小音処理です。差分試聴時は灰色の線が消え、ゲイン変化が不透明になります。",
      "Zeigt den Lautheitsverlauf nach der Bearbeitung. Rot und Grün zeigen Absenkung und Anhebung, Orange den Limiter und Gelb den Anteil der leisen Signale. Beim Differenzhören entfällt die graue Kurve, die Gain-Flächen sind deckend.",
      "显示处理后的响度历史。红色和绿色分别表示压低和提升，橙色表示限幅，黄色表示微弱信号处理量。监听差值时隐藏灰线，增益色块变为不透明。",
      "Affiche la sonie après traitement. Rouge et vert indiquent l’atténuation et le relèvement, orange la limitation et jaune l’action sur les bas niveaux. En écoute delta, la courbe grise disparaît et les zones de gain deviennent opaques.",
      "Muestra la sonoridad procesada. Rojo y verde indican atenuación y realce, naranja la limitación y amarillo el efecto sobre los niveles bajos. En escucha delta se oculta la curva gris y las áreas de ganancia se vuelven opacas." },
    // Stereo image and the two Delta arrows.
    { helpText::imaging,
      "灰色の線はステレオ補正後の音の位置を示します。下が左、上が右です。音が強い位置ほど線が右端から離れ、ピンクは変化を示します。差分表示では、上の矢印が中心の移動、下の矢印が広がりを示します。100% は元の広がりです。",
      "Die graue Kurve zeigt das bearbeitete Stereobild. Links liegt unten, rechts oben. Je stärker der Klang an einer Position ist, desto weiter reicht die Kurve vom rechten Rand weg. Rosa zeigt die Änderung. In Delta zeigt der obere Pfeil die Verschiebung der Mitte. Der untere zeigt die Breite. 100 % entspricht der ursprünglichen Breite.",
      "灰线显示声像处理后的声音分布。下方代表左侧，上方代表右侧。某处声音越强，灰线就越远离右边缘。粉色表示变化。在差值模式下，上方箭头表示中心偏移，下方箭头表示宽度，100% 为原始宽度。",
      "La courbe grise montre la position du son après le traitement stéréo. La gauche est en bas, la droite en haut. Plus le son est fort à un endroit, plus la courbe s’écarte du bord droit. Le rose indique le changement. En mode delta, la flèche du haut montre le déplacement du centre. Celle du bas indique la largeur, à 100 % pour la largeur d’origine.",
      "La línea gris muestra dónde se sitúa el sonido tras el ajuste estéreo. La izquierda está abajo y la derecha arriba. Cuanto más intenso es el sonido en una posición, más se aleja la línea del borde derecho. El rosa muestra el cambio. En modo delta, la flecha superior indica el desplazamiento del centro y la inferior, la anchura. El 100 % es la anchura original." },
    // Reference-relative spectrum and net gain changes in Delta.
    { helpText::spectrum,
      "灰色の線は、音色補正と帯域拡張を適用したスペクトルを一般的な音楽のカーブと比較したものです。下が低音、上が高音です。紫は音色補正、青は帯域拡張による変化です。差分表示では両方を合わせた変化を dB で示します。中心より右が増加、左が減少です。",
      "Die graue Kurve vergleicht das Spektrum nach Klanganpassung und Bandbreitenerweiterung mit einer typischen Musikkurve. Der Bass liegt unten, die Höhen oben. Violett zeigt die Klanganpassung, Blau die Bandbreitenerweiterung. In Delta zeigen die Farben die Gesamtänderung in dB. Rechts der Mitte liegen Anhebungen, links Absenkungen.",
      "灰线将音色调整和频段补全后的频谱与典型音乐曲线比较。下方是低音，上方是高音。紫色表示音色调整带来的变化，蓝色表示频段补全带来的变化。在差值模式下，颜色以 dB 显示合计变化。中心右侧为提升，左侧为衰减。",
      "La courbe grise compare le spectre après les réglages de timbre et d’extension de bande à une courbe musicale typique. Les graves sont en bas, les aigus en haut. Le violet indique les changements de timbre, le bleu ceux de l’extension de bande. En mode delta, les couleurs montrent le changement total en dB. Les hausses sont à droite du centre, les baisses à gauche.",
      "La línea gris compara el espectro tras el ajuste de timbre y la extensión de banda con una curva musical típica. Los graves están abajo y los agudos arriba. El morado indica los cambios de timbre y el azul los de la extensión de banda. En modo delta, los colores muestran el cambio combinado en dB. Los realces quedan a la derecha del centro y los recortes, a la izquierda." },
    // Slider changes control size.
    { helpText::scale,
      "操作部の表示倍率を変更します。", "Ändert die Größe der Bedienelemente.", "调整插件控件的显示大小。", "Change la taille des commandes.", "Cambia el tamaño de los controles." },
    // Edits apply live and survive dismissal.
    { helpText::doneSettings,
      "変更を保持して設定を閉じます。", "Schließt die Einstellungen und behält die Änderungen bei.", "保留更改并关闭设置。", "Ferme les réglages en conservant les modifications.", "Cierra los ajustes y conserva los cambios." },
    // Update-check consent is stored separately from the opening GUI/DSP values.
    { helpText::revertSettings,
      "表示設定と DSP バージョンを、設定を開いた時点の値に戻します。",
      "Stellt Anzeigeoptionen und DSP-Version vom Öffnen der Einstellungen wieder her.",
      "将界面设置和 DSP 版本恢复为打开设置时的值。",
      "Rétablit les réglages d’interface et la version DSP tels qu’ils étaient à l’ouverture.",
      "Restaura los ajustes de interfaz y la versión DSP que había al abrir los ajustes." },
    // Profile builds only. Clipboard export includes both audio and GUI timings.
    { helpText::timings,
      "音声処理と画面描画の計測時間をクリップボードにコピーします。",
      "Kopiert Zeitmessungen für Audioverarbeitung und Oberfläche in die Zwischenablage.",
      "将音频处理和界面耗时数据复制到剪贴板。",
      "Copie les mesures de temps du traitement audio et de l’interface dans le presse-papiers.",
      "Copia al portapapeles las mediciones de tiempo del audio y de la interfaz." },

    // Target in LUFS.
    { "Target Loudness",
      "目標ラウドネス", "Ziellautheit", "目标响度", "Sonie cible", "Sonoridad objetivo" },
    // Shared tracking rate.
    { "Algorithm Speed",
      "追従速度", "Regeltempo", "调节速度", "Vitesse de régulation", "Velocidad de regulación" },
    // Amount of downward gain reduction.
    { "Downward Compression",
      "ダウンワード圧縮", "Abwärtskompression", "向下压缩", "Compression descendante", "Compresión descendente" },
    // Amount of upward gain.
    { "Upward Compression",
      "アップワード圧縮", "Aufwärtskompression", "向上压缩", "Compression ascendante", "Compresión ascendente" },
    // Threshold for processing very quiet material.
    { "Silence Threshold",
      "微小音のしきい値", "Schwelle für leise Signale", "微弱信号阈值", "Seuil des bas niveaux", "Umbral de niveles bajos" },
    // Wet-path peak ceiling.
    { "Limiter Target",
      "リミッター上限", "Limiter-Obergrenze", "限幅上限", "Plafond du limiteur", "Techo del limitador" },
    // Retained automation lane. The current DSP derives limiter speed from algorithm speed.
    { "Limiter Speed",
      "リミッター速度", "Limiter-Tempo", "限幅速度", "Vitesse du limiteur", "Velocidad del limitador" },
    // Signed gain in the quiet region.
    { "Silence Compression",
      "微小音ゲイン", "Gain für leise Signale", "微弱信号增益", "Gain des bas niveaux", "Ganancia de niveles bajos" },
    // Stereo balance and width correction.
    { "Spatial Balance",
      "ステレオバランス", "Stereobalance", "声像平衡", "Équilibre stéréo", "Equilibrio estéreo" },
    // Spectral correction strength.
    { "Spectral Independence",
      "音色バランス補正", "Spektrale Korrektur", "频谱平衡校正", "Correction spectrale", "Corrección espectral" },
    // Processed signal percentage.
    { "Wet Mix",
      "処理音の割合", "Effektanteil", "湿声比例", "Dosage du signal traité", "Mezcla de señal procesada" },
    // Blend of the quiet-region treatment.
    { "Silence Threshold Amount",
      "微小音処理の適用量", "Anteil der Leisesignalbearbeitung", "微弱信号处理量", "Dosage des bas niveaux", "Intensidad del tratamiento de niveles bajos" },
    // Blend of peak limiting.
    { "Limiter Amount",
      "リミッター適用量", "Limiter-Anteil", "限幅量", "Dosage du limiteur", "Intensidad del limitador" },
    // Retained link lane. The current DSP resolves this link internally.
    { "Limiter Speed Linked",
      "リミッター速度の連動", "Limiter-Tempo gekoppelt", "限幅速度联动", "Vitesse du limiteur liée", "Velocidad del limitador vinculada" },
    // Follow the upward compression amount.
    { "Silence Compression Linked",
      "微小音ゲインの連動", "Gain leiser Signale gekoppelt", "微弱信号增益联动", "Gain des bas niveaux lié", "Ganancia de niveles bajos vinculada" },
    // Strength of derived bass and treble synthesis.
    { "Generate Missing Bandwidth",
      "不足帯域の生成量", "Anteil der Bandbreitenerweiterung", "频段补全量", "Dosage de l’extension de bande", "Intensidad de la extensión de banda" },
    // Enable independent cut and lift speeds.
    { "Split Algorithm Speed",
      "圧縮速度を個別に設定", "Kompressionstempo aufteilen", "分别设置压缩速度", "Dissocier les vitesses de compression", "Separar velocidades de compresión" },
    // Cut tracking speed, or inherit the shared speed.
    { "Downward Compression Speed",
      "ダウンワード圧縮速度", "Tempo der Abwärtskompression", "向下压缩速度", "Vitesse de compression descendante", "Velocidad de compresión descendente" },
    // Lift tracking speed, or inherit the shared speed.
    { "Upward Compression Speed",
      "アップワード圧縮速度", "Tempo der Aufwärtskompression", "向上压缩速度", "Vitesse de compression ascendante", "Velocidad de compresión ascendente" },
    // Retained direction-link lane for limiter compatibility.
    { "Link Limiter to Upward Speed",
      "リミッターをアップワード速度に連動", "Limiter an Aufwärtstempo koppeln", "限幅器与向上压缩速度联动", "Lier le limiteur à la vitesse ascendante", "Vincular el limitador a la velocidad ascendente" },
};
}

UiLanguage resolvedUiLanguage(UiLanguage choice)
{
    if (choice != UiLanguage::system) return choice;
    static const auto detected = systemLanguage();
    return detected;
}

juce::String tr(const char* source, UiLanguage language)
{
    if (language != UiLanguage::english)
        for (const auto& row : catalog)
            if (row.source == source)
            {
                switch (language)
                {
                    case UiLanguage::japanese:          return juce::String::fromUTF8(row.japanese);
                    case UiLanguage::german:            return juce::String::fromUTF8(row.german);
                    case UiLanguage::simplifiedChinese: return juce::String::fromUTF8(row.simplifiedChinese);
                    case UiLanguage::french:            return juce::String::fromUTF8(row.french);
                    case UiLanguage::spanish:           return juce::String::fromUTF8(row.spanish);
                    default: break;
                }
                break;
            }
    return juce::String::fromUTF8(source);
}
}
