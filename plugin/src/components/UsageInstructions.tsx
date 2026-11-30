import { MakoInfo } from "./MakoInfo";
import { useEffect, useState } from "react";
import { ButtonItem, PanelSectionRow, showModal } from "@decky/ui";
import { DEFAULT_STEAM_LAUNCH_OPTION, getLaunchOption } from "../api/makoApi";
import t from "../i18n/i18n";
import { MakoSectionHeader } from "./MakoUi";
import { SmartClipboardButton } from "./SmartClipboardButton";
import { LaunchOptionGamesModal } from "./LaunchOptionGamesModal";
import { isSteamLaunchOptionApiAvailable } from "../api/steamLaunchOptions";
import { FaPlusCircle } from "react-icons/fa";

interface UsageInstructionsProps {
  rendererInstalled?: boolean;
}

export function UsageInstructions({
  rendererInstalled = false,
}: UsageInstructionsProps = {}) {
  const [launchOption, setLaunchOption] = useState(DEFAULT_STEAM_LAUNCH_OPTION);
  // Offered without an installed Renderer too, so games can still be turned off.
  const [canEditGames] = useState(isSteamLaunchOptionApiAvailable);

  useEffect(() => {
    getLaunchOption()
      .then((result) =>
        setLaunchOption(result.launch_option || DEFAULT_STEAM_LAUNCH_OPTION),
      )
      .catch(() => undefined);
  }, []);

  return (
    <>
      <MakoSectionHeader>
        {t("USAGE_TITLE", "Usage Instructions")}
      </MakoSectionHeader>

      <MakoInfo as={PanelSectionRow}>
        <div
          className="Mako_OptionDescription"
          data-mako-info="true"
          style={{
            fontSize: "12px",
            lineHeight: "1.4",
            opacity: "0.8",
            whiteSpace: "pre-wrap",
          }}
        >
          {canEditGames
            ? t(
                "USAGE_DESC_WITH_GAMES",
                'To enable MAKO, select "Add Launch Option to Games", or copy the command below into the game\'s Steam Properties > Launch Options.',
              )
            : t(
                "USAGE_DESC",
                "To enable MAKO, copy the command below into the game's Steam Properties > Launch Options.",
              )}
        </div>
      </MakoInfo>

      <MakoInfo as={PanelSectionRow}>
        <div
          className="Mako_OptionDescription"
          data-mako-info="true"
          style={{
            fontSize: "12px",
            lineHeight: "1.4",
            opacity: "0.8",
            backgroundColor: "rgba(255, 255, 255, 0.1)",
            padding: "8px",
            borderRadius: "4px",
            fontFamily: "monospace",
            marginTop: "8px",
            marginBottom: "8px",
            textAlign: "center",
          }}
        >
          <strong>{launchOption}</strong>
        </div>
      </MakoInfo>

      <MakoInfo as={PanelSectionRow}>
        <div
          className="Mako_OptionDescription"
          data-mako-info="true"
          style={{
            fontSize: "11px",
            lineHeight: "1.3",
            opacity: "0.6",
            marginTop: "8px",
          }}
        >
          {t(
            "USAGE_MAKO_CONFIG_NOTE",
            "This command applies MAKO only to the game you launch with it.",
          )}
        </div>
      </MakoInfo>

      <MakoInfo as={PanelSectionRow}>
        <div
          className="Mako_OptionDescription"
          data-mako-info="true"
          style={{
            fontSize: "11px",
            lineHeight: "1.3",
            opacity: "0.6",
            marginTop: "4px",
          }}
        >
          {t(
            "USAGE_ISOLATION_NOTE",
            "Do not combine MAKO with another frame-generation or scaling tool for the same game.",
          )}
        </div>
      </MakoInfo>

      {canEditGames && (
        <PanelSectionRow>
          <div
            className="Mako_BrandButton Mako_BrandButton--compact"
            style={{ marginTop: "16px" }}
          >
            <ButtonItem
              layout="below"
              bottomSeparator="none"
              onClick={() =>
                showModal(
                  <LaunchOptionGamesModal
                    rendererInstalled={rendererInstalled}
                  />,
                )
              }
            >
              <div
                style={{
                  display: "flex",
                  alignItems: "center",
                  gap: "8px",
                  textAlign: "left",
                }}
              >
                <FaPlusCircle aria-hidden="true" style={{ flexShrink: 0 }} />
                {t("LAUNCH_GAMES_OPEN", "Add Launch Option to Games")}
              </div>
            </ButtonItem>
          </div>
        </PanelSectionRow>
      )}

      {/* Follows the dialog button as DeckyFG follows it: no extra gap between them. */}
      <SmartClipboardButton marginTop={canEditGames ? "0" : "16px"} />
    </>
  );
}
