/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "localization.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSettings>
#include <QTemporaryDir>

#include <iostream>
#include <stdexcept>

namespace {

void require(const bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

QByteArray catalog_data() {
    QFile file(QString::fromUtf8(MAKO_UI_TRANSLATIONS_FILE));
    require(file.open(QIODevice::ReadOnly), "translation catalog could not be opened");
    return file.readAll();
}

void test_locale_selection(const QByteArray& catalog, const QString& temporary_path) {
    mako::ui::Localization brazil(catalog, temporary_path + "/brazil.ini", QLocale("pt_BR"));
    require(brazil.language() == QStringLiteral("pt-BR"), "Brazilian Portuguese was not detected");
    require(brazil.strings().value(QStringLiteral("language")).toString() == QStringLiteral("Idioma"),
            "Brazilian Portuguese catalog was not selected");

    mako::ui::Localization portugal(catalog, temporary_path + "/portugal.ini", QLocale("pt_PT"));
    require(portugal.language() == QStringLiteral("pt-PT"), "European Portuguese was not detected");

    mako::ui::Localization spanish(catalog, temporary_path + "/spanish.ini", QLocale("es_ES"));
    require(spanish.language() == QStringLiteral("es"), "Spanish was not detected");

    mako::ui::Localization korean(catalog, temporary_path + "/korean.ini", QLocale("ko_KR"));
    require(korean.language() == QStringLiteral("ko"), "Korean was not detected");

    mako::ui::Localization japanese(catalog, temporary_path + "/japanese.ini", QLocale("ja_JP"));
    require(japanese.language() == QStringLiteral("ja"), "Japanese was not detected");

    mako::ui::Localization ukrainian(catalog, temporary_path + "/ukrainian.ini", QLocale("uk_UA"));
    require(ukrainian.language() == QStringLiteral("uk"), "Ukrainian was not detected");
    require(ukrainian.strings().value(QStringLiteral("language")).toString() == QStringLiteral("Мова"),
            "Ukrainian catalog was not selected");

    for (const QString& locale : {QStringLiteral("zh_CN"), QStringLiteral("zh_SG"), QStringLiteral("zh_Hans_TW")}) {
        mako::ui::Localization chinese(catalog, temporary_path + "/" + locale + ".ini", QLocale(locale));
        require(chinese.language() == QStringLiteral("zh"), "Simplified Chinese was not detected");
    }
    for (const QString& locale : {QStringLiteral("zh_TW"), QStringLiteral("zh_HK"), QStringLiteral("zh_MO"),
                                  QStringLiteral("zh_Hant")}) {
        mako::ui::Localization chinese(catalog, temporary_path + "/" + locale + ".ini", QLocale(locale));
        require(chinese.language() == QStringLiteral("zh-TW"), "Traditional Chinese was not detected");
        require(chinese.strings().value(QStringLiteral("language")).toString() == QStringLiteral("語言"),
                "Traditional Chinese catalog was not selected");
    }

    mako::ui::Localization german(catalog, temporary_path + "/german.ini", QLocale("de_DE"));
    require(german.language() == QStringLiteral("de"), "German was not detected");
    require(german.strings().value(QStringLiteral("language")).toString() == QStringLiteral("Sprache"),
            "German catalog was not selected");

    for (const QString& locale : {QStringLiteral("ru_RU"), QStringLiteral("ru_BY")}) {
        mako::ui::Localization russian(catalog, temporary_path + "/" + locale + ".ini", QLocale(locale));
        require(russian.language() == QStringLiteral("ru"), "Russian was not detected");
        require(russian.strings().value(QStringLiteral("language")).toString() == QStringLiteral("Язык"),
                "Russian catalog was not selected");
    }

    for (const QString& locale : {QStringLiteral("tr_TR"), QStringLiteral("tr_DE")}) {
        mako::ui::Localization turkish(catalog, temporary_path + "/" + locale + ".ini", QLocale(locale));
        require(turkish.language() == QStringLiteral("tr"), "Turkish was not detected");
        require(turkish.strings().value(QStringLiteral("language")).toString() == QStringLiteral("Dil"),
                "Turkish catalog was not selected");
    }

    mako::ui::Localization fallback(catalog, temporary_path + "/fallback.ini", QLocale("fi_FI"));
    require(fallback.language() == QStringLiteral("en"), "unsupported locales must use English");
}

void test_persistence(const QByteArray& catalog, const QString& settings_file) {
    {
        mako::ui::Localization localization(catalog, settings_file, QLocale("en_US"));
        localization.set_language_index(3);
        require(localization.language() == QStringLiteral("es"), "language index did not select Spanish");
        require(localization.language_index() == 3, "selected language index was not retained");
        localization.set_language(QStringLiteral("invalid"));
        require(localization.language() == QStringLiteral("es"), "invalid language changed the selection");
    }

    mako::ui::Localization restored(catalog, settings_file, QLocale("en_US"));
    require(restored.language() == QStringLiteral("es"), "language selection was not persisted");

    restored.set_language_index(restored.language_names().indexOf(QStringLiteral("繁體中文 (台灣)")));
    require(restored.language() == QStringLiteral("zh-TW"), "language selector did not select Traditional Chinese");
    mako::ui::Localization taiwan(catalog, settings_file, QLocale("zh_CN"));
    require(taiwan.language() == QStringLiteral("zh-TW"), "saved Traditional Chinese preference was lost");

    restored.set_language_index(restored.language_names().indexOf(QStringLiteral("Русский")));
    require(restored.language() == QStringLiteral("ru"), "language selector did not select Russian");
    mako::ui::Localization russian(catalog, settings_file, QLocale("en_US"));
    require(russian.language() == QStringLiteral("ru"), "Russian selection was not persisted");
    require(russian.strings().value(QStringLiteral("realFramePriorityOption")).toString() ==
            QStringLiteral("{priority} — до {cap} реальных FPS ({percent}% от цели)"),
            "Russian priority placeholders were lost");

    restored.set_language_index(restored.language_names().indexOf(QStringLiteral("Türkçe")));
    require(restored.language() == QStringLiteral("tr"), "language selector did not select Turkish");
    mako::ui::Localization turkish(catalog, settings_file, QLocale("en_US"));
    require(turkish.language() == QStringLiteral("tr"), "Turkish selection was not persisted");
    require(turkish.strings().value(QStringLiteral("partitionedSplitMultiplier")).toString() ==
            QStringLiteral("{refresh} Hz'de en fazla {multiplier}x"),
            "Turkish refresh and multiplier placeholders were lost");
}

void test_invalid_persisted_language(const QByteArray& catalog, const QString& settings_file) {
    {
        QSettings settings(settings_file, QSettings::IniFormat);
        settings.setValue(QStringLiteral("interface/language"), QStringLiteral("unknown"));
    }

    mako::ui::Localization localization(catalog, settings_file, QLocale("pt_BR"));
    require(localization.language() == QStringLiteral("pt-BR"),
            "invalid persisted language did not fall back to the system locale");
}

void test_catalog_validation(const QByteArray& catalog, const QString& settings_file) {
    QJsonDocument document = QJsonDocument::fromJson(catalog);
    QJsonObject root = document.object();
    QJsonObject catalogs = root.value(QStringLiteral("catalogs")).toObject();
    QJsonObject spanish = catalogs.value(QStringLiteral("es")).toObject();
    spanish.remove(QStringLiteral("languageDesc"));
    catalogs.insert(QStringLiteral("es"), spanish);
    root.insert(QStringLiteral("catalogs"), catalogs);

    bool rejected = false;
    try {
        mako::ui::Localization invalid(QJsonDocument(root).toJson(), settings_file, QLocale("en_US"));
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "incomplete translation catalog was accepted");
}

void test_scaling_catalogs(const QByteArray& catalog, const QString& settings_file) {
    mako::ui::Localization localization(catalog, settings_file, QLocale("en_US"));
    const QMap<QString, QString> restart_markers{
        {QStringLiteral("en"), QStringLiteral("(Restart)")},
        {QStringLiteral("pt-BR"), QStringLiteral("(Reiniciar)")},
        {QStringLiteral("pt-PT"), QStringLiteral("(Reiniciar)")},
        {QStringLiteral("es"), QStringLiteral("(Reiniciar)")},
        {QStringLiteral("ko"), QStringLiteral("(재시작)")},
        {QStringLiteral("ja"), QStringLiteral("（再起動）")},
        {QStringLiteral("uk"), QStringLiteral("(перезапуск)")},
        {QStringLiteral("zh"), QStringLiteral("（重启）")},
        {QStringLiteral("zh-TW"), QStringLiteral("（需重啟）")},
        {QStringLiteral("de"), QStringLiteral("(Neustart)")},
        {QStringLiteral("ru"), QStringLiteral("(требуется перезапуск)")},
        {QStringLiteral("tr"), QStringLiteral("(Yeniden başlat)")},
    };
    const QStringList scaling_keys{
        QStringLiteral("scalingSettings"),
        QStringLiteral("scalingEnabled"),
        QStringLiteral("scalingEnabledDesc"),
        QStringLiteral("scalingEnabledWarning"),
        QStringLiteral("scalingMethod"),
        QStringLiteral("scalingMethodDesc"),
        QStringLiteral("scalingMethodNative"),
        QStringLiteral("scalingMethodMako"),
        QStringLiteral("scalingMethodLs1"),
        QStringLiteral("scalingMethodLs1Performance"),
        QStringLiteral("scalingFactor"),
        QStringLiteral("scalingFactorDesc"),
        QStringLiteral("scalingSupersampling"),
        QStringLiteral("scalingSupersamplingDesc"),
        QStringLiteral("scalingSupersamplingWarning"),
        QStringLiteral("scalingSharpness"),
        QStringLiteral("scalingSharpnessDesc"),
        QStringLiteral("frameGenerationType"),
        QStringLiteral("frameGenerationTypeDesc"),
        QStringLiteral("frameGenerationTypeFixed"),
        QStringLiteral("frameGenerationTypePartitioned"),
        QStringLiteral("frameGenerationTypeAdaptive"),
        QStringLiteral("fractionalAdaptive"),
        QStringLiteral("fractionalAdaptiveDesc"),
        QStringLiteral("partitionedLimitRelation"),
        QStringLiteral("partitionedRealFps"),
        QStringLiteral("partitionedRealFpsDesc"),
        QStringLiteral("partitionedPaused"),
        QStringLiteral("partitionedSplitReal"),
        QStringLiteral("partitionedSplitGenerated"),
        QStringLiteral("partitionedSplitMultiplier"),
        QStringLiteral("partitionedSplitLimit"),
        QStringLiteral("partitionedSplitPaused"),
    };

    const QStringList process_restart_labels{
        QStringLiteral("allowFp16"),
        QStringLiteral("gpu"),
        QStringLiteral("losslessDllPath"),
        QStringLiteral("frameGenerationProvisioned"),
        QStringLiteral("scalingEnabled"),
        QStringLiteral("ultraPerformance"),
        QStringLiteral("enableZink"),
        QStringLiteral("zinkGamescopeComposition"),
        QStringLiteral("forceAlsaAudio"),
        QStringLiteral("enableShaders"),
    };
    const QStringList live_or_recreation_labels{
        QStringLiteral("frameGenerationType"),
        QStringLiteral("fractionalAdaptive"),
        QStringLiteral("partitionedRealFps"),
        QStringLiteral("multiplier"),
        QStringLiteral("baseFpsCap"),
        QStringLiteral("flowScale"),
        QStringLiteral("performanceMode"),
        QStringLiteral("scalingMethod"),
        QStringLiteral("scalingFactor"),
        QStringLiteral("scalingSupersampling"),
        QStringLiteral("scalingSharpness"),
    };

    require(localization.language_names().size() == restart_markers.size(),
            "expected one restart marker per selectable language");
    for (int index = 0; index < restart_markers.size(); ++index) {
        localization.set_language_index(index);
        const QString language_code = localization.language();
        const QString restart_marker = restart_markers.value(language_code);
        require(!restart_marker.isEmpty(), "missing restart marker for a selectable language");
        const QVariantMap strings = localization.strings();
        for (const QString& key : scaling_keys) {
            if (!strings.contains(key) || strings.value(key).toString().isEmpty()) {
                throw std::runtime_error(
                    QStringLiteral("scaling translation %1 is missing from %2")
                        .arg(key, language_code)
                        .toStdString()
                );
            }
        }
        require(strings.value(QStringLiteral("scalingMethodMako")).toString() ==
                QStringLiteral("MAKO Scaler"),
            "MAKO Scaler product name was translated or changed");
        for (const QString& key : process_restart_labels) {
            require(strings.value(key).toString().contains(restart_marker),
                "Process-start control is missing its localized restart marker");
        }
        for (const QString& key : live_or_recreation_labels) {
            require(!strings.value(key).toString().contains(restart_marker),
                "Live or recreation-bound control has a localized restart marker");
        }
    }

    localization.set_language(QStringLiteral("en"));
    const QVariantMap english = localization.strings();
    require(english.value(QStringLiteral("scalingEnabled")).toString() ==
            QStringLiteral("Enable Scaling (Restart)"),
        "English scaling enablement has an unexpected label");
    require(english.value(QStringLiteral("frameGenerationProvisioned")).toString() ==
            QStringLiteral("Enable Frame-gen (Restart)"),
        "English Frame Generation provisioning has an unexpected label");
    require(english.value(QStringLiteral("frameGenerationProvisionedDesc")).toString() ==
            QStringLiteral("Enable before starting the game. Loads and provisions MAKO Frame Generation. Turn it off when you only want Scaling or post-processing."),
        "English Frame Generation help does not match the Decky startup guidance");
    require(english.value(QStringLiteral("multiplier")).toString() ==
            QStringLiteral("Fixed Multiplier"),
        "English Fixed multiplier label does not match Decky");
    require(english.value(QStringLiteral("multiplierDesc")).toString()
            .contains(QStringLiteral("0x pauses generation live")) &&
            english.value(QStringLiteral("multiplierDesc")).toString()
            .contains(QStringLiteral("2x–5x")),
        "English Fixed multiplier help does not explain its live choices");
    require(english.value(QStringLiteral("maxAdaptiveMultiplierDesc")).toString()
            .contains(QStringLiteral("0x pauses generation live")) &&
            english.value(QStringLiteral("maxAdaptiveMultiplierDesc")).toString()
            .contains(QStringLiteral("Adaptive's ceiling, not a fixed ratio")) &&
            english.value(QStringLiteral("maxAdaptiveMultiplierDesc")).toString()
            .contains(QStringLiteral("only as high as needed for Target FPS")),
        "English Adaptive multiplier help does not explain its live choices");
    require(english.value(QStringLiteral("scalingMethod")).toString() ==
            QStringLiteral("Scaling Method"),
        "English scaling method has an unexpected label");
    require(english.value(QStringLiteral("scalingEnabledDesc")).toString() ==
            QStringLiteral("Enable before launch for Lossless Scaling or MAKO Scaler; off disables scaling. Test Fullscreen, Borderless Fullscreen, or Windowed if Scaling does not work."),
        "English scaling help does not match the Decky guidance");
    require(english.value(QStringLiteral("scalingMethodDesc")).toString() ==
            QStringLiteral("Choose the scaling model. You can change it while the game is running."),
        "English scaling-method help does not match the Decky guidance");
    require(english.value(QStringLiteral("scalingFactor")).toString() ==
            QStringLiteral("Scale Factor"),
        "English scale-factor label does not match Decky");
    require(english.value(QStringLiteral("scalingFactorDesc")).toString()
                .contains(QStringLiteral("640×360 → 1280×720")) &&
            english.value(QStringLiteral("scalingFactorDesc")).toString()
                .contains(QStringLiteral("With fixed output")) &&
            english.value(QStringLiteral("scalingFactorDesc")).toString()
                .contains(QStringLiteral("If the game sets window size")) &&
            english.value(QStringLiteral("scalingFactorDesc")).toString()
                .contains(QStringLiteral("test another display mode")) &&
            english.value(QStringLiteral("scalingFactorDesc")).toString()
                .contains(QStringLiteral("input may already fill the display")),
        "English scale-factor help does not explain the display-sized input workaround");
    require(english.value(QStringLiteral("scalingSharpnessDesc")).toString() ==
            QStringLiteral("MAKO: 0–100% of its 3x sharpening baseline. LS1: one of five learned sharpness variants."),
        "English sharpening help does not describe the MAKO baseline");
    require(english.value(QStringLiteral("flowScaleDesc")).toString() ==
            QStringLiteral("Frame Generation motion-estimation resolution. Lower saves GPU work; higher improves quality and reduces ghosting."),
        "English Flow Scale help does not match the Frame Generation-only guidance");
    require(english.value(QStringLiteral("frameGenerationType")).toString() ==
            QStringLiteral("Frame Generation Type") &&
            english.value(QStringLiteral("frameGenerationTypeFixed")).toString() == QStringLiteral("Fixed") &&
            english.value(QStringLiteral("frameGenerationTypePartitioned")).toString() ==
                QStringLiteral("Partitioned") &&
            english.value(QStringLiteral("frameGenerationTypeAdaptive")).toString() ==
                QStringLiteral("Adaptive") &&
            english.value(QStringLiteral("fractionalAdaptive")).toString() ==
                QStringLiteral("Fractional Adaptive"),
        "English Frame Generation Type labels do not match Decky");
    require(english.value(QStringLiteral("baseFpsCap")).toString() == QStringLiteral("Real FPS Limit") &&
            english.value(QStringLiteral("partitionedRealFps")).toString() == QStringLiteral("Real FPS"),
        "The manual Real FPS Limit must be distinct from Partitioned's Real FPS slider");
    require(english.value(QStringLiteral("partitionedSplitMultiplier")).toString() ==
            QStringLiteral("up to {multiplier}x at {refresh} Hz") &&
            english.value(QStringLiteral("partitionedSplitLimit")).toString() ==
                QStringLiteral("Steam limit {limit} FPS") &&
            english.value(QStringLiteral("partitionedSplitReal")).toString() == QStringLiteral("{real} real") &&
            english.value(QStringLiteral("partitionedSplitGenerated")).toString() ==
                QStringLiteral("{generated} generated"),
        "English Partitioned split does not match Decky");
    require(english.value(QStringLiteral("fgModelLsfgQuality")).toString() ==
                QStringLiteral("LSFG 3.1 Quality") &&
            english.value(QStringLiteral("fgModelLsfgPerformance")).toString() ==
                QStringLiteral("LSFG 3.1 Performance") &&
            english.value(QStringLiteral("fgModelLsfgNext")).toString() == QStringLiteral("LSFG Next"),
        "English LSFG model labels do not match Decky");
    require(english.value(QStringLiteral("losslessBranchTipPublic")).toString().contains(QStringLiteral("opt out")) &&
            !english.value(QStringLiteral("losslessBranchTipPublic")).toString().contains(QStringLiteral("{branch}")),
        "The default-branch tip must explain leaving a beta without naming a branch");
    require(!english.value(QStringLiteral("maxAdaptiveMultiplierDesc")).toString()
            .contains(QStringLiteral("swaps private resources live")),
        "English Adaptive ceiling help exposes its capacity contract");
    require(!english.value(QStringLiteral("multiplierDesc")).toString()
            .contains(QStringLiteral("swaps private resources live")),
        "English Fixed multiplier help exposes its capacity contract");
    require(!english.value(QStringLiteral("ultraPerformanceDesc")).toString()
            .contains(QStringLiteral("restart")),
        "English Ultra Performance help duplicates its restart marker");
    require(english.value(QStringLiteral("ultraPerformance")).toString()
            .contains(QStringLiteral("(Restart)")),
        "English Ultra Performance must retain its restart marker");
}

} // namespace

int main() {
    try {
        const QByteArray catalog = catalog_data();
        QTemporaryDir temporary_directory;
        require(temporary_directory.isValid(), "temporary directory could not be created");

        test_locale_selection(catalog, temporary_directory.path());
        test_persistence(catalog, temporary_directory.path() + "/persistent.ini");
        test_invalid_persisted_language(catalog, temporary_directory.path() + "/invalid.ini");
        test_catalog_validation(catalog, temporary_directory.path() + "/malformed.ini");
        test_scaling_catalogs(catalog, temporary_directory.path() + "/scaling.ini");
    } catch (const std::exception& error) {
        std::cerr << "mako-ui localization test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
