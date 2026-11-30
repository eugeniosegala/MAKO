// Generated from defaults/i18n by the normal frontend build.
import languageBundle from "./languages.json";

type LanguageEntry = {
  name: string;
  strings?: Record<string, string>;
};

const steamLanguageMap = new Map(Object.entries(languageBundle.steam_language_map));
const languageMetadata = languageBundle.language_metadata as unknown as Record<string, LanguageEntry>;
const translationSets = languageBundle as unknown as Record<string, Record<string, string>>;
const canonicalLanguageCodes = new Map(
  Object.keys(languageMetadata).map((language) => [language.toLowerCase(), language]),
);

export const normalizeLanguage = (language?: string): string => {
  const normalized = (language || "en").trim().toLowerCase().replace(/_/g, "-");
  // Steam can provide either a language name or a locale with script and
  // region subtags. Try zh-Hant before zh when resolving zh-Hant-TW.
  let locale = normalized;
  while (locale) {
    const match = steamLanguageMap.get(locale) ?? canonicalLanguageCodes.get(locale);
    if (match) return match;
    const separator = locale.lastIndexOf("-");
    if (separator < 0) return locale;
    locale = locale.slice(0, separator);
  }
  return "en";
};

function getLangs(): Record<string, LanguageEntry> {
  const langs = Object.fromEntries(
    Object.entries(languageMetadata).map(([language, metadata]) => [language, { ...metadata }])
  ) as Record<string, LanguageEntry>;

  for (const [language, metadata] of Object.entries(langs)) {
    const strings = translationSets[language];
    if (strings && metadata.name) {
      metadata.strings = strings;
    }
  }

  return langs;
}

export const LANGS = getLangs();

export const getCurrentLanguage = (): string => {
  return normalizeLanguage(window.LocalizationManager?.m_rgLocalesToUse?.[0]);
};

export const getLanguageName = (lang?: string): string => {
  const targetLang = normalizeLanguage(lang || getCurrentLanguage());
  return LANGS[targetLang]?.name || targetLang;
};

/**
 * Translate a key to the current language
 *
 * @param key - Translation key
 * @param originalString - Original text (fallback)
 * @param replacements - Named values for placeholders such as {profile}
 * @returns Translated string or original text if translation not found
 *
 * @example
 * t('CONTENT_FPS_MULTIPLIER', 'FPS Multiplier')
 */
const t = (
  key: string,
  originalString: string,
  replacements: Record<string, string | number> = {}
): string => {
  const lang = getCurrentLanguage();
  const translated = lang === "en"
    ? originalString
    : LANGS[lang]?.strings?.[key] ?? originalString;

  return Object.entries(replacements).reduce(
    (text, [name, value]) => text.split(`{${name}}`).join(String(value)),
    translated
  );
};

export default t;
