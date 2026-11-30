import {
  CSSProperties,
  FC,
  ReactNode,
  useEffect,
  useMemo,
  useRef,
  useState,
} from "react";
import {
  ButtonItem,
  DialogBody,
  DialogControlsSection,
  DialogHeader,
  ModalRoot,
  PanelSectionRow,
  Router,
  TextField,
  Toggle,
} from "@decky/ui";
import { FaGamepad } from "react-icons/fa";
import { DEFAULT_STEAM_LAUNCH_OPTION, getLaunchOption } from "../api/makoApi";
import {
  addMakoLaunchOption,
  analyzeLaunchOptions,
  filterGames,
  getInstalledGames,
  isSteamLaunchOptionApiAvailable,
  removeMakoLaunchOption,
  watchGameLaunchDetails,
  writeGameLaunchOptions,
  type GameLaunchDetails,
  type InstalledGame,
} from "../api/steamLaunchOptions";
import t from "../i18n/i18n";
import { showErrorToast } from "../utils/toastUtils";
import {
  MakoCompactSpinner,
  MakoFocusable,
  MakoInlineTip,
  makoAccentColor,
  makoModalListFocusCss,
  makoPanelItemStyle,
  makoPanelSectionHeaderStyle,
  makoPanelStyle,
} from "./MakoUi";

interface LaunchOptionGamesModalProps {
  closeModal?: () => void;
  rendererInstalled: boolean;
}

/** Games Steam has not described by then are shown as unreadable and stay read-only. */
const DETAILS_TIMEOUT_MS = 4000;
/** Steam reports a saved launch option within a second; longer means it was not saved. */
const WRITE_CONFIRM_TIMEOUT_MS = 4000;

// The Flatpak Setup palette: teal for ready, amber for attention, red for errors.
const TEXT_COLOR = "#edf8fb";
const MUTED_COLOR = "#b9cbd0";
const READY_COLOR = "#65b9c9";
const ATTENTION_COLOR = "#c89558";
const ERROR_COLOR = "#d96d79";

const SEARCH_CLASS = "Mako_LaunchOptionSearch";
// Drawn inside the input itself so it stays centred whatever Steam wraps around it.
const SEARCH_ICON = `url("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 512 512'%3E%3Cpath fill='%23b9cbd0' d='M505 442.7 405.3 343c-4.5-4.5-10.6-7-17-7H372c27.6-35.3 44-79.7 44-128C416 93.1 322.9 0 208 0S0 93.1 0 208s93.1 208 208 208c48.3 0 92.7-16.4 128-44v16.3c0 6.4 2.5 12.5 7 17l99.7 99.7c9.4 9.4 24.6 9.4 33.9 0l28.3-28.3c9.4-9.4 9.4-24.6.1-34zM208 336c-70.7 0-128-57.2-128-128 0-70.7 57.2-128 128-128 70.7 0 128 57.2 128 128 0 70.7-57.2 128-128 128z'/%3E%3C/svg%3E")`;
const SEARCH_STYLE = `
  .${SEARCH_CLASS} input {
    padding-left: 38px !important;
    background-image: ${SEARCH_ICON} !important;
    background-repeat: no-repeat !important;
    background-position: 14px 50% !important;
    background-size: 14px 14px !important;
  }
`;

const descriptionStyle: CSSProperties = {
  color: MUTED_COLOR,
  fontSize: "12px",
  lineHeight: 1.4,
};
const noteStyle: CSSProperties = {
  marginTop: "4px",
  color: MUTED_COLOR,
  fontSize: "12px",
  lineHeight: 1.35,
  overflowWrap: "anywhere",
};
const optionsStyle: CSSProperties = {
  display: "inline-block",
  boxSizing: "border-box",
  maxWidth: "100%",
  marginTop: "6px",
  padding: "3px 7px",
  borderRadius: "4px",
  background: "rgba(0, 0, 0, 0.3)",
  color: "#c8dce8",
  fontFamily: "monospace",
  fontSize: "11px",
  lineHeight: 1.4,
  overflowWrap: "anywhere",
};
const badgeStyle: CSSProperties = {
  display: "inline-block",
  marginLeft: "8px",
  padding: "1px 6px",
  border: "1px solid rgba(131, 191, 240, 0.4)",
  borderRadius: "999px",
  background: "rgba(24, 67, 94, 0.42)",
  color: makoAccentColor,
  fontSize: "10px",
  fontWeight: 600,
  lineHeight: 1.4,
  letterSpacing: "0.15px",
  textTransform: "uppercase",
  verticalAlign: "2px",
  whiteSpace: "nowrap",
};

function runningAppId(): number | null {
  const appId = Number(Router.MainRunningApp?.appid);
  return Number.isInteger(appId) && appId > 0 ? appId : null;
}

/** List the running game first, then Steam's library order. */
function loadGames(runningId: number | null): InstalledGame[] {
  if (!isSteamLaunchOptionApiAvailable()) return [];
  const games = getInstalledGames();
  return runningId === null
    ? games
    : [
        ...games.filter((game) => game.appId === runningId),
        ...games.filter((game) => game.appId !== runningId),
      ];
}

function setupHint(details: GameLaunchDetails): string | null {
  switch (details.shortcutSetup) {
    case "target":
      return t(
        "LAUNCH_GAMES_TARGET",
        "MAKO runs from this shortcut's Target; change it in Steam Properties > Shortcut",
      );
    case "flatpak":
      return t(
        "LAUNCH_GAMES_FLATPAK_SHORTCUT",
        "Flatpak shortcut: set it up with Flatpak Setup and the launcher setup guide",
      );
    case "launcher":
      return t(
        "LAUNCH_GAMES_LAUNCHER_SHORTCUT",
        "Launcher shortcut: add MAKO in Heroic or Lutris as shown in the launcher setup guide",
      );
    default:
      return null;
  }
}

function manualEditText() {
  return t(
    "LAUNCH_GAMES_MANUAL",
    "MAKO cannot place its command safely in these launch options; edit them in Steam Properties > Launch Options",
  );
}

function withoutKey<T>(value: Record<number, T>, key: number) {
  const next = { ...value };
  delete next[key];
  return next;
}

function Note({ color, children }: { color?: string; children: ReactNode }) {
  return (
    <div style={color ? { ...noteStyle, color } : noteStyle}>{children}</div>
  );
}

export const LaunchOptionGamesModal: FC<LaunchOptionGamesModalProps> = ({
  closeModal,
  rendererInstalled,
}) => {
  const runningId = useMemo(runningAppId, []);
  const games = useMemo(() => loadGames(runningId), [runningId]);
  const [launchOption, setLaunchOption] = useState<string | null>(null);
  const [details, setDetails] = useState<Record<number, GameLaunchDetails>>({});
  const [watchedIds, setWatchedIds] = useState<number[] | null>(null);
  const [detailsTimedOut, setDetailsTimedOut] = useState(false);
  const [pending, setPending] = useState<Record<number, string>>({});
  const [query, setQuery] = useState("");
  const pendingWrites = useRef(
    new Map<
      number,
      { expected: string; timer: ReturnType<typeof setTimeout> }
    >(),
  );

  useEffect(() => {
    let active = true;
    getLaunchOption()
      .then((result) => result.launch_option || DEFAULT_STEAM_LAUNCH_OPTION)
      .catch(() => DEFAULT_STEAM_LAUNCH_OPTION)
      .then((option) => {
        if (active) setLaunchOption(option);
      });
    return () => {
      active = false;
    };
  }, []);

  useEffect(() => {
    const writes = pendingWrites.current;
    const stops: Array<() => void> = [];
    const watched: number[] = [];
    for (const game of games) {
      try {
        stops.push(
          watchGameLaunchDetails(game, (next) => {
            setDetails((value) => ({ ...value, [game.appId]: next }));
            const write = writes.get(game.appId);
            if (write?.expected !== next.launchOptions.trim()) return;
            clearTimeout(write.timer);
            writes.delete(game.appId);
            setPending((value) => withoutKey(value, game.appId));
          }),
        );
        watched.push(game.appId);
      } catch {
        // The game stays unreadable and read-only.
      }
    }
    setWatchedIds(watched);
    const timer = setTimeout(
      () => setDetailsTimedOut(true),
      DETAILS_TIMEOUT_MS,
    );
    return () => {
      clearTimeout(timer);
      stops.forEach((stop) => stop());
      writes.forEach((write) => clearTimeout(write.timer));
      writes.clear();
    };
  }, [games]);

  const reportFailure = (message: string) =>
    showErrorToast(
      t("LAUNCH_GAMES_FAILED", "Could not update launch options"),
      message,
    );

  const handleToggle = (game: InstalledGame, enable: boolean) => {
    const current = details[game.appId];
    if (!current || launchOption === null || game.appId in pending) return;
    const next = enable
      ? addMakoLaunchOption(current.launchOptions, launchOption)
      : removeMakoLaunchOption(current.launchOptions);
    if (next === null) {
      reportFailure(manualEditText());
      return;
    }
    if (next === current.launchOptions.trim()) return;

    // Record the write first: Steam may confirm it before the setter returns.
    const timer = setTimeout(() => {
      if (!pendingWrites.current.delete(game.appId)) return;
      setPending((value) => withoutKey(value, game.appId));
      reportFailure(
        t("LAUNCH_GAMES_UNCONFIRMED", "Steam did not confirm the change"),
      );
    }, WRITE_CONFIRM_TIMEOUT_MS);
    pendingWrites.current.set(game.appId, { expected: next, timer });
    setPending((value) => ({ ...value, [game.appId]: next }));
    try {
      writeGameLaunchOptions(game, next);
    } catch (error) {
      clearTimeout(timer);
      pendingWrites.current.delete(game.appId);
      setPending((value) => withoutKey(value, game.appId));
      reportFailure(error instanceof Error ? error.message : String(error));
    }
  };

  const shownGames = useMemo(() => filterGames(games, query), [games, query]);
  const searchHint = t("LAUNCH_GAMES_SEARCH", "Search for a game");
  const searchHintProps: Record<string, string> = { placeholder: searchHint };
  const loading =
    launchOption === null ||
    watchedIds === null ||
    (!detailsTimedOut && watchedIds.some((appId) => !(appId in details)));

  const header = (
    <DialogHeader>
      {t("LAUNCH_GAMES_TITLE", "Apply Launch Option to Games")}
    </DialogHeader>
  );

  if (loading) {
    return (
      <ModalRoot closeModal={closeModal}>
        {header}
        <DialogBody>
          <div
            style={{
              display: "flex",
              justifyContent: "center",
              padding: "20px",
            }}
          >
            <MakoCompactSpinner size={28} />
          </div>
        </DialogBody>
      </ModalRoot>
    );
  }

  const renderGame = (game: InstalledGame) => {
    const current = details[game.appId];
    const pendingOptions = pending[game.appId];
    const isPending = pendingOptions !== undefined;
    const options = pendingOptions ?? current?.launchOptions ?? "";
    const analysis = analyzeLaunchOptions(options);
    const runsFromTarget = current?.shortcutSetup === "target";
    const enabled = !!current && (runsFromTarget || analysis.enabled);
    const setup = current ? setupHint(current) : null;
    const canChange =
      !!current &&
      !isPending &&
      !runsFromTarget &&
      analysis.editable &&
      (enabled || (rendererInstalled && !current.shortcutSetup));
    const needsAttention =
      !!current &&
      !enabled &&
      (!analysis.editable || (!!current.shortcutSetup && !runsFromTarget));
    const iconColor = !current
      ? ERROR_COLOR
      : enabled
        ? READY_COLOR
        : needsAttention
          ? ATTENTION_COLOR
          : MUTED_COLOR;

    return (
      <div
        key={game.appId}
        className="Mako_ModalListRow"
        style={{
          ...makoPanelItemStyle,
          display: "flex",
          alignItems: "center",
          gap: "12px",
        }}
      >
        <FaGamepad
          aria-hidden="true"
          style={{ color: iconColor, flex: "0 0 16px" }}
        />
        <div style={{ flex: 1, minWidth: 0 }}>
          <div
            style={{
              color: TEXT_COLOR,
              fontWeight: 600,
              lineHeight: 1.35,
              overflowWrap: "anywhere",
            }}
          >
            {game.name}
            {game.isShortcut && (
              <span style={badgeStyle}>
                {t("LAUNCH_GAMES_NON_STEAM", "Non-Steam")}
              </span>
            )}
          </div>
          {game.appId === runningId && (
            <Note color={makoAccentColor}>
              {t(
                "LAUNCH_GAMES_RUNNING",
                "Running now: restart the game to apply changes",
              )}
            </Note>
          )}
          {!current ? (
            <Note color={ERROR_COLOR}>
              {t("LAUNCH_GAMES_UNREADABLE", "Launch options could not be read")}
            </Note>
          ) : options ? (
            <div style={optionsStyle}>{options}</div>
          ) : (
            <Note>{t("LAUNCH_GAMES_EMPTY", "No launch options")}</Note>
          )}
          {setup && (
            <Note color={runsFromTarget ? undefined : ATTENTION_COLOR}>
              {setup}
            </Note>
          )}
          {current && !analysis.editable && !setup && (
            <Note color={ATTENTION_COLOR}>{manualEditText()}</Note>
          )}
          {analysis.externalLayers && (
            <Note color={ATTENTION_COLOR}>
              {t(
                "LAUNCH_GAMES_LAYERS",
                "With MAKO, MangoHud and vkBasalt from these launch options stay off. Use Enable MangoHud or Shaders in this game's MAKO profile.",
              )}
            </Note>
          )}
        </div>
        <div aria-busy={isPending} style={{ flex: "0 0 auto" }}>
          <Toggle
            value={enabled}
            disabled={!canChange}
            onChange={(value) => handleToggle(game, value)}
          />
        </div>
      </div>
    );
  };

  return (
    <ModalRoot closeModal={closeModal}>
      {header}
      <DialogBody>
        <style>{SEARCH_STYLE + makoModalListFocusCss}</style>
        <MakoFocusable flow-children="column">
          <div
            style={{
              ...descriptionStyle,
              // MakoInlineTip brings its own 7px top margin.
              marginBottom: rendererInstalled ? "12px" : "5px",
            }}
          >
            {t(
              "LAUNCH_GAMES_DESC",
              "Turn a game on to add the MAKO launch option to its Steam launch options. Turning it off removes only the MAKO command and keeps the game's other options. Changes apply the next time the game starts.",
            )}
          </div>

          {!rendererInstalled && (
            <div style={{ marginBottom: "12px" }}>
              <MakoInlineTip tone="warning" alwaysVisible>
                {t(
                  "LAUNCH_GAMES_RENDERER_MISSING",
                  "Install MAKO Renderer before adding MAKO to a game. Games that already use it can still be turned off.",
                )}
              </MakoInlineTip>
            </div>
          )}

          {games.length > 0 && (
            <div className={SEARCH_CLASS} style={{ marginBottom: "12px" }}>
              <TextField
                aria-label={searchHint}
                {...searchHintProps}
                value={query}
                bShowClearAction
                onChange={(event) => setQuery(event.target.value)}
              />
            </div>
          )}

          <div style={{ ...makoPanelStyle, margin: "0 0 18px" }}>
            <div style={makoPanelSectionHeaderStyle}>
              {t("LAUNCH_GAMES_INSTALLED", "Installed Games ({count})", {
                count: String(shownGames.length),
              })}
            </div>
            {games.length === 0 ? (
              <div style={makoPanelItemStyle}>
                <div style={{ color: TEXT_COLOR, fontWeight: 600 }}>
                  {t("LAUNCH_GAMES_NONE", "No installed games found")}
                </div>
                <Note>
                  {t(
                    "LAUNCH_GAMES_NONE_DESC",
                    "Copy the launch option and add it under Steam Properties > Launch Options instead.",
                  )}
                </Note>
              </div>
            ) : shownGames.length === 0 ? (
              <div style={makoPanelItemStyle}>
                <Note>
                  {t("LAUNCH_GAMES_NO_MATCH", 'No games match "{query}"', {
                    query: query.trim(),
                  })}
                </Note>
              </div>
            ) : (
              shownGames.map(renderGame)
            )}
          </div>

          <DialogControlsSection>
            <PanelSectionRow>
              <div className="Mako_BrandButton">
                <ButtonItem layout="below" onClick={closeModal}>
                  {t("LAUNCH_GAMES_CLOSE", "Close")}
                </ButtonItem>
              </div>
            </PanelSectionRow>
          </DialogControlsSection>
        </MakoFocusable>
      </DialogBody>
    </ModalRoot>
  );
};
