import {
  MAKO_WRAPPER_RELATIVE_PATH,
  PER_GAME_WRAPPER_FLATPAK_APP_IDS,
} from "../config/configSchema";

const COMMAND_TOKEN = "%command%";
const APP_TYPE_GAME = 1;
const APP_TYPE_SHORTCUT = 1073741824;

// MAKO Decky's generated wrapper and the standalone Renderer's launcher both
// enable MAKO for one game, so either one counts as MAKO being on.
const MAKO_WRAPPER_NAMES: readonly string[] = [
  MAKO_WRAPPER_RELATIVE_PATH.slice(
    MAKO_WRAPPER_RELATIVE_PATH.lastIndexOf("/") + 1,
  ),
  "mako-launch",
];
const ASSIGNMENT = /^[A-Za-z_][A-Za-z0-9_]*=/;
const OPERATOR_CHARACTERS = new Set([";", "|", "&", "(", ")"]);
// Game arguments without shell characters mean the same with or without a
// leading %command%, so MAKO can add one and later take it away again.
const PLAIN_ARGUMENT = /^[\w+=.,:/@%-]+$/;
// Flatpak's exported launchers, such as ~/.local/share/flatpak/exports/bin/<app-id>.
const FLATPAK_EXPORTED_LAUNCHER = /(?:^|\/)flatpak\/exports\/bin\/([^/]+)$/;
// Flatpak app IDs have at least three dot-separated parts, unlike option values.
const FLATPAK_APP_ID = /^[A-Za-z_][\w-]*(?:\.[A-Za-z_][\w-]*){2,}$/;
// Native Heroic and Lutris have no Flatpak app ID; their program names and
// launch URIs identify them instead.
const NATIVE_LAUNCHER_PROGRAM = /heroic|lutris/;
const LAUNCHER_URI = /heroic:\/\/|lutris:/;

export interface InstalledGame {
  appId: number;
  name: string;
  isShortcut: boolean;
}

/**
 * Non-Steam shortcuts that need another setup path: MAKO already runs from the
 * shortcut's Target, or the game runs inside a Flatpak or through Heroic/Lutris,
 * where a Steam launch option never reaches it.
 */
export type ShortcutSetup = "target" | "flatpak" | "launcher";

export interface GameLaunchDetails {
  launchOptions: string;
  shortcutSetup?: ShortcutSetup;
}

export interface LaunchOptionAnalysis {
  /** MAKO can add or remove its command without touching anything else. */
  editable: boolean;
  /** A MAKO wrapper runs the game command. */
  enabled: boolean;
  /** MangoHud or vkBasalt is requested; MAKO manages both through the game's profile. */
  externalLayers: boolean;
}

interface ShellWord {
  /** The word after quote removal, as the shell would pass it. */
  value: string;
  /** The exact source text, kept so edits never rewrite other words. */
  raw: string;
  start: number;
  end: number;
  operator: boolean;
  /** Inside a ( ... ) subshell, where Steam's command is not run directly. */
  nested: boolean;
}

interface CommandLayout {
  words: ShellWord[];
  commandIndex: number;
  /** First word of the simple command that runs %command%. */
  segmentStart: number;
}

/**
 * Split launch options the way Steam's shell will read them. Returns null for
 * unbalanced quotes or command substitution, which MAKO leaves to manual editing.
 */
function splitShellWords(text: string): ShellWord[] | null {
  const words: ShellWord[] = [];
  let depth = 0;
  let index = 0;
  while (index < text.length) {
    const char = text[index];
    if (/\s/.test(char)) {
      index += 1;
      continue;
    }
    const start = index;
    if (OPERATOR_CHARACTERS.has(char)) {
      const raw =
        (char === "|" || char === "&") && text[index + 1] === char
          ? char + char
          : char;
      if (char === ")") {
        if (depth === 0) return null;
        depth -= 1;
      }
      words.push({
        value: raw,
        raw,
        start,
        end: start + raw.length,
        operator: true,
        nested: depth > 0,
      });
      if (char === "(") depth += 1;
      index += raw.length;
      continue;
    }

    const nested = depth > 0;
    let value = "";
    while (index < text.length && !/\s/.test(text[index])) {
      const current = text[index];
      if (current === "'") {
        const close = text.indexOf("'", index + 1);
        if (close < 0) return null;
        value += text.slice(index + 1, close);
        index = close + 1;
      } else if (current === '"') {
        index += 1;
        for (;;) {
          if (index >= text.length) return null;
          const quoted = text[index];
          if (quoted === '"') {
            index += 1;
            break;
          }
          if (quoted === "`" || (quoted === "$" && text[index + 1] === "("))
            return null;
          if (quoted === "\\" && '"\\$`'.includes(text[index + 1] ?? "")) {
            value += text[index + 1];
            index += 2;
            continue;
          }
          value += quoted;
          index += 1;
        }
      } else if (current === "\\") {
        value += text[index + 1] ?? "";
        index += 2;
      } else if (
        current === "`" ||
        (current === "$" && text[index + 1] === "(")
      ) {
        // Command substitution decides at run time what runs; never edit it.
        return null;
      } else if (
        OPERATOR_CHARACTERS.has(current) &&
        !(current === "&" && /[<>]$/.test(value))
      ) {
        break;
      } else {
        value += current;
        index += 1;
      }
    }
    words.push({
      value,
      raw: text.slice(start, index),
      start,
      end: index,
      operator: false,
      nested,
    });
  }
  return depth === 0 ? words : null;
}

function basename(path: string): string {
  return path.slice(path.lastIndexOf("/") + 1);
}

function isMakoWrapper(word: ShellWord): boolean {
  return (
    !word.operator &&
    !word.nested &&
    !word.value.includes("=") &&
    MAKO_WRAPPER_NAMES.includes(basename(word.value))
  );
}

function requestsExternalLayer(word: ShellWord): boolean {
  if (word.operator) return false;
  if (ASSIGNMENT.test(word.value))
    return /^(MANGOHUD|ENABLE_VKBASALT)=1$/.test(word.value);
  return basename(word.value) === "mangohud";
}

/**
 * Find the one %command% Steam replaces with the game. "none" means the options
 * are only game arguments, which Steam appends after the command. Null means
 * MAKO cannot tell how the game starts: %command% is quoted, repeated, glued to
 * other text, or inside a substitution or subshell.
 */
function locateCommand(options: string): CommandLayout | "none" | null {
  const words = splitShellWords(options);
  if (!words) return null;
  const occurrences = options.split(COMMAND_TOKEN).length - 1;
  if (occurrences === 0) return "none";
  const commandIndex = words.findIndex((word) => word.raw === COMMAND_TOKEN);
  if (occurrences !== 1 || commandIndex < 0 || words[commandIndex].nested)
    return null;
  let segmentStart = commandIndex;
  while (segmentStart > 0 && !words[segmentStart - 1].operator)
    segmentStart -= 1;
  return { words, commandIndex, segmentStart };
}

/** True when every word is a plain game argument (see PLAIN_ARGUMENT). */
function plainArguments(text: string): boolean {
  return text
    .split(/\s+/)
    .filter(Boolean)
    .every((word) => PLAIN_ARGUMENT.test(word));
}

function commandPrefix(layout: CommandLayout): ShellWord[] {
  return layout.words.slice(layout.segmentStart, layout.commandIndex);
}

export function makoWrapperCommand(launchOption: string): string {
  const trimmed = launchOption.trim();
  const index = trimmed.lastIndexOf(COMMAND_TOKEN);
  return (index >= 0 ? trimmed.slice(0, index) : trimmed).trim();
}

export function analyzeLaunchOptions(options: string): LaunchOptionAnalysis {
  const layout = locateCommand(options);
  if (layout === null)
    return {
      editable: false,
      enabled: options
        .split(/\s+/)
        .some((part) =>
          MAKO_WRAPPER_NAMES.includes(
            basename(part.replace(/^["']|["']$/g, "")),
          ),
        ),
      externalLayers: false,
    };
  if (layout === "none")
    return {
      editable: plainArguments(options),
      enabled: false,
      externalLayers: false,
    };
  const prefix = commandPrefix(layout);
  return {
    editable: true,
    enabled: prefix.some(isMakoWrapper),
    externalLayers: prefix.some(requestsExternalLayer),
  };
}

/**
 * Insert MAKO's wrapper as the command nearest the game, leaving every other
 * character unchanged. Environment assignments and other wrappers (MangoHud,
 * gamemoderun, Gamescope, DeckyFG) keep their place before it; a final
 * `env NAME=value ...` stays nearest the game so its values still win over the
 * ones MAKO sets. Options without %command% are game arguments, which Steam
 * appends to the game command; MAKO puts its command and %command% in front of
 * them only when they are plain words, because a shell would read quotes, $ or
 * operators differently. Returns null when the options are too complex to edit
 * safely.
 */
export function addMakoLaunchOption(
  options: string,
  launchOption: string,
): string | null {
  const wrapper = makoWrapperCommand(launchOption);
  const current = options.trim();
  const layout = locateCommand(current);
  if (!wrapper || layout === null) return null;
  if (layout === "none") {
    if (!plainArguments(current)) return null;
    return current
      ? `${wrapper} ${COMMAND_TOKEN} ${current}`
      : `${wrapper} ${COMMAND_TOKEN}`;
  }
  if (commandPrefix(layout).some(isMakoWrapper)) return current;

  const { words, commandIndex, segmentStart } = layout;
  let insertAt = words[commandIndex].start;
  let index = commandIndex - 1;
  while (index >= segmentStart && ASSIGNMENT.test(words[index].value))
    index -= 1;
  if (
    index >= segmentStart &&
    index < commandIndex - 1 &&
    basename(words[index].value) === "env"
  )
    insertAt = words[index].start;
  const before = current.slice(0, insertAt);
  const separator = before && !/\s$/.test(before) ? " " : "";
  return `${before}${separator}${wrapper} ${current.slice(insertAt)}`;
}

/**
 * Remove every MAKO wrapper that runs the game command, with the spaces after
 * it, leaving every other character unchanged. When only %command% and plain
 * game arguments remain, the arguments are returned on their own, the form
 * they had before MAKO was added. Returns null when the options are too
 * complex to edit safely.
 */
export function removeMakoLaunchOption(options: string): string | null {
  const current = options.trim();
  const layout = locateCommand(current);
  if (layout === null) return null;
  if (layout === "none") return current;
  const wrappers = commandPrefix(layout).filter(isMakoWrapper);
  if (wrappers.length === 0) return current;
  let result = current;
  for (const word of wrappers.reverse()) {
    let end = word.end;
    while (end < result.length && /\s/.test(result[end])) end += 1;
    result = result.slice(0, word.start) + result.slice(end);
  }
  result = result.trim();
  if (!result.startsWith(COMMAND_TOKEN)) return result;
  const argumentsAfter = result.slice(COMMAND_TOKEN.length);
  return argumentsAfter === "" ||
    (/^\s/.test(argumentsAfter) && plainArguments(argumentsAfter))
    ? argumentsAfter.trim()
    : result;
}

/**
 * The Flatpak app a shortcut starts: `flatpak run [options] <app-id>` in its
 * Target or launch options, or one of Flatpak's exported launchers. Returns ""
 * for a Flatpak launch that does not name its app, and null for other programs.
 */
function flatpakAppFor(
  program: ShellWord,
  targetArguments: ShellWord[],
  launchOptions: string,
): string | null {
  const exported = FLATPAK_EXPORTED_LAUNCHER.exec(program.value);
  if (exported) return exported[1];
  if (basename(program.value) !== "flatpak") return null;
  const values = [...targetArguments, ...(splitShellWords(launchOptions) ?? [])]
    .filter((word) => !word.operator)
    .map((word) => word.value);
  const run = values.indexOf("run");
  if (run < 0) return "";
  return (
    values.slice(run + 1).find((value) => FLATPAK_APP_ID.test(value)) ?? ""
  );
}

export function shortcutSetupFor(
  shortcutTarget: string | undefined,
  launchOptions = "",
): ShortcutSetup | undefined {
  const target = shortcutTarget ?? "";
  const words = splitShellWords(target) ?? [];
  if (words.some(isMakoWrapper)) return "target";
  const programIndex = words.findIndex(
    (word) => !word.operator && !ASSIGNMENT.test(word.value),
  );
  const program = programIndex < 0 ? undefined : words[programIndex];
  if (program) {
    const appId = flatpakAppFor(
      program,
      words.slice(programIndex + 1),
      launchOptions,
    );
    // MAKO's shared list names the Flatpak launchers that need a per-game
    // wrapper inside the launcher; every other Flatpak uses Flatpak Setup.
    if (appId !== null)
      return (PER_GAME_WRAPPER_FLATPAK_APP_IDS as readonly string[]).includes(
        appId,
      )
        ? "launcher"
        : "flatpak";
  }
  const programName = basename(program?.value ?? "").toLowerCase();
  if (
    NATIVE_LAUNCHER_PROGRAM.test(programName) ||
    LAUNCHER_URI.test(`${target} ${launchOptions}`.toLowerCase())
  )
    return "launcher";
  return undefined;
}

interface AppOverviewLike {
  appid?: number;
  display_name?: string;
  sort_as?: string;
  app_type?: number;
  BIsShortcut?: () => boolean;
}

interface AppDetailsLike {
  strLaunchOptions?: unknown;
  strShortcutLaunchOptions?: unknown;
  strShortcutExe?: unknown;
}

interface SteamAppsLike {
  RegisterForAppDetails?: (
    appId: number,
    callback: (details: AppDetailsLike | null | undefined) => void,
  ) => { unregister?: () => void } | undefined;
  SetAppLaunchOptions?: (appId: number, options: string) => void;
  SetShortcutLaunchOptions?: (appId: number, options: string) => void;
}

interface SteamWindowLike {
  collectionStore?: {
    localGamesCollection?: { allApps?: AppOverviewLike[] };
    deckDesktopApps?: { allApps?: AppOverviewLike[] };
  };
}

function steamApps(): SteamAppsLike | undefined {
  return (globalThis as { SteamClient?: { Apps?: SteamAppsLike } }).SteamClient
    ?.Apps;
}

function isShortcutApp(app: AppOverviewLike): boolean {
  return (
    app.app_type === APP_TYPE_SHORTCUT ||
    (typeof app.BIsShortcut === "function" && app.BIsShortcut())
  );
}

export function getInstalledGames(): InstalledGame[] {
  const store = (globalThis as SteamWindowLike).collectionStore;
  const apps = [
    ...(store?.localGamesCollection?.allApps ?? []),
    ...(store?.deckDesktopApps?.allApps ?? []),
  ];
  const games = new Map<number, InstalledGame & { sortKey: string }>();
  for (const app of apps) {
    const appId = Number(app?.appid);
    if (!Number.isInteger(appId) || appId <= 0 || games.has(appId)) continue;
    const isShortcut = isShortcutApp(app);
    if (
      !isShortcut &&
      app.app_type !== undefined &&
      app.app_type !== APP_TYPE_GAME
    )
      continue;
    const name = app.display_name?.trim() || String(appId);
    games.set(appId, {
      appId,
      name,
      isShortcut,
      sortKey: (app.sort_as || name).toLocaleLowerCase(),
    });
  }
  return [...games.values()]
    .sort((left, right) => left.sortKey.localeCompare(right.sortKey))
    .map(({ appId, name, isShortcut }) => ({ appId, name, isShortcut }));
}

export function filterGames(
  games: InstalledGame[],
  query: string,
): InstalledGame[] {
  const needle = query.trim().toLocaleLowerCase();
  if (!needle) return games;
  return games.filter((game) => game.name.toLocaleLowerCase().includes(needle));
}

export function isSteamLaunchOptionApiAvailable(): boolean {
  const apps = steamApps();
  return (
    typeof apps?.RegisterForAppDetails === "function" &&
    typeof apps?.SetAppLaunchOptions === "function" &&
    typeof apps?.SetShortcutLaunchOptions === "function"
  );
}

/**
 * Report a game's launch options now and after every change until stopped.
 * Steam repeats the callback when details load or change, including after our
 * own writes, so callers always edit Steam's latest value. Replies without the
 * launch-option string are ignored rather than read as empty options, which a
 * later write would otherwise erase.
 */
export function watchGameLaunchDetails(
  game: InstalledGame,
  onDetails: (details: GameLaunchDetails) => void,
): () => void {
  const apps = steamApps();
  if (typeof apps?.RegisterForAppDetails !== "function")
    throw new Error("Steam app details are unavailable");
  let active = true;
  const registration = apps.RegisterForAppDetails(game.appId, (details) => {
    if (!active) return;
    const launchOptions = game.isShortcut
      ? details?.strShortcutLaunchOptions
      : details?.strLaunchOptions;
    if (typeof launchOptions !== "string") return;
    if (!game.isShortcut) {
      onDetails({ launchOptions });
      return;
    }
    const target =
      typeof details?.strShortcutExe === "string"
        ? details.strShortcutExe
        : undefined;
    onDetails({
      launchOptions,
      shortcutSetup: shortcutSetupFor(target, launchOptions),
    });
  });
  return () => {
    active = false;
    registration?.unregister?.();
  };
}

export function writeGameLaunchOptions(
  game: InstalledGame,
  options: string,
): void {
  const apps = steamApps();
  const setter = game.isShortcut
    ? apps?.SetShortcutLaunchOptions
    : apps?.SetAppLaunchOptions;
  if (typeof setter !== "function")
    throw new Error("Steam launch options cannot be changed");
  setter.call(apps, game.appId, options);
}
